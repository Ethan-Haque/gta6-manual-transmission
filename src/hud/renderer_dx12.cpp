#include "hud/renderer_dx12.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "hud/hdr.hpp"
#include "hud/stretch.hpp"

#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <MinHook.h>

#include <imgui.h>
#include <imgui_impl_dx12.h>

#include <algorithm>
#include <atomic>
#include <unordered_map>

using Microsoft::WRL::ComPtr;

namespace renderer {
namespace {

constexpr int kFrames = 8; // more than the presents in flight, also with frame generation
constexpr std::size_t kPresentSlot = 8, kPresent1Slot = 22;

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

Callbacks g_callbacks{};
void* g_present_target{};
void* g_present1_target{};
PresentFn g_present{};
Present1Fn g_present1{};
std::atomic<int> g_in_flight{};
std::atomic<bool> g_enabled{};
std::atomic<bool> g_busy{};        // one presenting thread draws at a time
std::size_t g_queue_offset{};      // where a DXGI swap chain keeps its command queue
void* g_chain_vtable{};
bool g_installed{};

struct Frame {
    ComPtr<ID3D12CommandAllocator> allocator;
    UINT64 fence{};
};

// Only touched while g_busy is held, or after the hooks are gone.
struct Resources {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue; // of the swap chain drawn to last
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12DescriptorHeap> targets, textures;
    ComPtr<ID3D12Fence> fence;
    HANDLE event{};
    Frame frames[kFrames];
    UINT64 last_fence{};
    int next{};
    DXGI_FORMAT format{};
    bool ready{};
};
Resources g_r;
LARGE_INTEGER g_last_time{};
std::unordered_map<ImU32, ImU32> g_hdr_colors;

bool wait_for_gpu() {
    if (!g_r.fence || g_r.fence->GetCompletedValue() >= g_r.last_fence) return true;
    if (FAILED(g_r.fence->SetEventOnCompletion(g_r.last_fence, g_r.event))) return false;
    return WaitForSingleObject(g_r.event, 1000) == WAIT_OBJECT_0;
}

void release_resources() {
    wait_for_gpu();
    if (g_r.ready) ImGui_ImplDX12_Shutdown();
    if (g_r.event) CloseHandle(g_r.event);
    g_r = {};
}

bool create_resources(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format) {
    release_resources();
    g_r.device = device;
    g_r.queue = queue;
    g_r.format = format;
    g_r.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kFrames, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    if (!g_r.event || FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g_r.targets)))) return false;
    heap = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g_r.textures))) ||
        FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_r.fence)))) return false;
    for (auto& frame : g_r.frames)
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frame.allocator)))) return false;
    if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_r.frames[0].allocator.Get(), nullptr,
            IID_PPV_ARGS(&g_r.list))) || FAILED(g_r.list->Close())) return false;

    if (!ImGui::GetCurrentContext()) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
    }
    ImGui_ImplDX12_InitInfo info;
    info.Device = device;
    info.CommandQueue = queue;
    info.NumFramesInFlight = kFrames;
    info.RTVFormat = format;
    info.SrvDescriptorHeap = g_r.textures.Get();
    info.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* i, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
        *cpu = i->SrvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
        *gpu = i->SrvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
    };
    info.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE) {};
    if (!ImGui_ImplDX12_Init(&info)) return false;
    g_r.ready = true;
    mtlog::writef("Drawing in the game's frame (format %d%s).", static_cast<int>(format),
        format == DXGI_FORMAT_R10G10B10A2_UNORM ? ", HDR" : "");
    return true;
}

// The queue the chain was created with, read from the chain itself.
ComPtr<ID3D12CommandQueue> queue_of(IDXGISwapChain* chain) {
    ComPtr<ID3D12CommandQueue> queue;
    IUnknown* candidate{};
    if (memory::read(reinterpret_cast<std::uintptr_t>(chain) + g_queue_offset, candidate) && candidate)
        candidate->QueryInterface(IID_PPV_ARGS(&queue));
    if (queue && queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) queue.Reset();
    return queue;
}

void to_hdr(ImDrawData* data) {
    const float nits = g_callbacks.hdr_nits();
    static float cached_nits{};
    if (cached_nits != nits || g_hdr_colors.size() > 4096) { g_hdr_colors.clear(); cached_nits = nits; }
    for (auto* list : data->CmdLists)
        for (auto& vertex : list->VtxBuffer) {
            const auto [it, added] = g_hdr_colors.try_emplace(vertex.col, 0);
            if (added) it->second = hdr::convert(vertex.col, nits);
            vertex.col = it->second;
        }
}

// How much DXGI stretches this frame sideways to fill the window.
float stretch_of(IDXGISwapChain1* chain, HWND window, float width, float height) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    RECT client{};
    if (FAILED(chain->GetDesc1(&desc)) || !GetClientRect(window, &client)) return 1.0f;
    const float factor = desc.Scaling == DXGI_SCALING_STRETCH ? stretch::factor(width, height,
        static_cast<float>(client.right), static_cast<float>(client.bottom)) : 1.0f;
    static float logged_width{}, logged_height{}, logged_factor{};
    if (width != logged_width || height != logged_height || factor != logged_factor) {
        logged_width = width; logged_height = height; logged_factor = factor;
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
        mtlog::writef("Frame %.0fx%.0f in a window of %ldx%ld on a screen of %ldx%ld (scaling %d): stretched x%.2f.", width, height,
            client.right, client.bottom, monitor.rcMonitor.right - monitor.rcMonitor.left,
            monitor.rcMonitor.bottom - monitor.rcMonitor.top, static_cast<int>(desc.Scaling), factor);
    }
    return factor;
}

// Laid out as wide as the window shows it, squeezed into the frame.
void squeeze(ImDrawData* data, float factor) {
    for (auto* list : data->CmdLists)
        for (auto& vertex : list->VtxBuffer) vertex.pos.x /= factor;
    data->ScaleClipRects({1.0f / factor, 1.0f});
    data->DisplaySize.x /= factor;
}

// False: something is wrong for good, stop drawing.
bool draw_frame(IDXGISwapChain* chain) {
    if (*reinterpret_cast<void**>(chain) != g_chain_vtable) return true; // not DXGI's own class
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(chain->GetDesc(&desc)) || !desc.OutputWindow || !IsWindowVisible(desc.OutputWindow)) return true;
    ComPtr<IDXGISwapChain3> chain3;
    ComPtr<ID3D12Device> device;
    if (FAILED(chain->QueryInterface(IID_PPV_ARGS(&chain3))) || FAILED(chain->GetDevice(IID_PPV_ARGS(&device)))) return true;
    const auto queue = queue_of(chain);
    if (!queue) { mtlog::write("The swap chain's command queue was not found."); return false; }

    if (!g_r.ready || g_r.device != device || g_r.format != desc.BufferDesc.Format)
        if (!create_resources(device.Get(), queue.Get(), desc.BufferDesc.Format)) {
            mtlog::write("The drawing resources could not be created.");
            return false;
        }
    if (g_r.queue != queue) { // another chain on the same device: fence values must stay in order
        if (!wait_for_gpu()) return true;
        g_r.queue = queue;
    }

    auto& frame = g_r.frames[g_r.next];
    if (g_r.fence->GetCompletedValue() < frame.fence) return true; // never hold the game up
    ComPtr<ID3D12Resource> buffer;
    if (FAILED(chain3->GetBuffer(chain3->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&buffer)))) return true;
    const auto size = buffer->GetDesc();

    auto& io = ImGui::GetIO();
    const float width = static_cast<float>(size.Width), height = static_cast<float>(size.Height);
    const float factor = stretch_of(chain3.Get(), desc.OutputWindow, width, height);
    io.DisplaySize = {width * factor, height};
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    const float dt = static_cast<float>(now.QuadPart - g_last_time.QuadPart) / static_cast<float>(frequency.QuadPart);
    io.DeltaTime = g_last_time.QuadPart ? std::clamp(dt, 0.0001f, 0.1f) : 1.0f / 60.0f;
    g_last_time = now;
    if (g_callbacks.prepare(io.DisplaySize)) {
        if (!wait_for_gpu()) return true;
        ImGui_ImplDX12_InvalidateDeviceObjects(); // NewFrame uploads the new font texture
    }
    ImGui_ImplDX12_NewFrame();
    ImGui::NewFrame();
    g_callbacks.draw();
    ImGui::Render();
    auto* data = ImGui::GetDrawData();
    if (data->TotalVtxCount == 0) return true;
    if (factor != 1.0f) squeeze(data, factor);
    if (g_r.format == DXGI_FORMAT_R10G10B10A2_UNORM) to_hdr(data);

    if (FAILED(frame.allocator->Reset()) || FAILED(g_r.list->Reset(frame.allocator.Get(), nullptr))) return false;
    auto target = g_r.targets->GetCPUDescriptorHandleForHeapStart();
    target.ptr += static_cast<SIZE_T>(g_r.next) * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    device->CreateRenderTargetView(buffer.Get(), nullptr, target);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {buffer.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PRESENT,
                          D3D12_RESOURCE_STATE_RENDER_TARGET};
    g_r.list->ResourceBarrier(1, &barrier);
    g_r.list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    ID3D12DescriptorHeap* const heaps[]{g_r.textures.Get()};
    g_r.list->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(data, g_r.list.Get());
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    g_r.list->ResourceBarrier(1, &barrier);
    if (FAILED(g_r.list->Close())) return false;
    ID3D12CommandList* const lists[]{g_r.list.Get()};
    queue->ExecuteCommandLists(1, lists);
    if (FAILED(queue->Signal(g_r.fence.Get(), g_r.last_fence + 1))) return false;
    frame.fence = ++g_r.last_fence;
    g_r.next = (g_r.next + 1) % kFrames;
    return true;
}

void before_present(IDXGISwapChain* chain, UINT flags) {
    if (!g_enabled.load(std::memory_order_acquire) || (flags & DXGI_PRESENT_TEST) || !g_callbacks.wanted()) return;
    if (g_busy.exchange(true, std::memory_order_acquire)) return;
    bool ok = false;
    std::uint32_t code{};
    if (!fault_guard::guarded([&] { ok = draw_frame(chain); }, &code)) mtlog::writef("Drawing faulted (0x%08X).", code);
    if (!ok) {
        g_enabled.store(false, std::memory_order_release);
        mtlog::write("Drawing is off until the mod is loaded again; the gearbox keeps working.");
    }
    g_busy.store(false, std::memory_order_release);
}

thread_local int t_depth{}; // one Present may call the other

struct Scope {
    Scope() { g_in_flight.fetch_add(1, std::memory_order_acq_rel); ++t_depth; }
    ~Scope() { --t_depth; g_in_flight.fetch_sub(1, std::memory_order_acq_rel); }
};

HRESULT STDMETHODCALLTYPE present_hook(IDXGISwapChain* chain, UINT interval, UINT flags) {
    Scope scope;
    if (t_depth == 1) before_present(chain, flags);
    return g_present(chain, interval, flags);
}

HRESULT STDMETHODCALLTYPE present1_hook(IDXGISwapChain1* chain, UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS* parameters) {
    Scope scope;
    if (t_depth == 1) before_present(chain, flags);
    return g_present1(chain, interval, flags, parameters);
}

// Learns DXGI's functions, and where a chain keeps its queue, from a tiny chain of our own.
bool inspect_dxgi() {
    const auto dxgi = GetModuleHandleW(L"dxgi.dll"), d3d12 = GetModuleHandleW(L"d3d12.dll");
    if (!dxgi || !d3d12) return false;
    const auto create_factory = reinterpret_cast<HRESULT(WINAPI*)(REFIID, void**)>(GetProcAddress(dxgi, "CreateDXGIFactory1"));
    const auto create_device = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(d3d12, "D3D12CreateDevice"));
    const HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, nullptr, nullptr);
    if (!create_factory || !create_device || !window) return false;
    bool found = false;
    {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<ID3D12Device> device;
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<IDXGISwapChain1> chain;
        const D3D12_COMMAND_QUEUE_DESC queue_desc{};
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = desc.Height = 16;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (SUCCEEDED(create_factory(IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(create_device(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))) &&
            SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))) &&
            SUCCEEDED(factory->CreateSwapChainForHwnd(queue.Get(), window, &desc, nullptr, nullptr, &chain))) {
            const auto address = reinterpret_cast<std::uintptr_t>(chain.Get());
            for (std::size_t offset = 8; offset < 0x1000 && !found; offset += 8) {
                void* value{};
                if (!memory::read(address + offset, value)) break;
                if (value == queue.Get()) { g_queue_offset = offset; found = true; }
            }
            auto** const table = *reinterpret_cast<void***>(chain.Get());
            g_chain_vtable = table;
            g_present_target = table[kPresentSlot];
            g_present1_target = table[kPresent1Slot];
        }
    }
    DestroyWindow(window);
    return found;
}

bool hook(void* target, void* detour, void** original) {
    return MH_CreateHook(target, detour, original) == MH_OK;
}

} // namespace

bool install(const Callbacks& callbacks) {
    if (g_installed) return true;
    g_callbacks = callbacks;
    bool inspected = false;
    if (!fault_guard::guarded([&] { inspected = inspect_dxgi(); }) || !inspected) {
        mtlog::write("DXGI is not as expected: no gauge or menu.");
        return false;
    }
    if (!hook(g_present_target, reinterpret_cast<void*>(&present_hook), reinterpret_cast<void**>(&g_present))) {
        mtlog::write("Present could not be hooked: no gauge or menu.");
        return false;
    }
    if (!hook(g_present1_target, reinterpret_cast<void*>(&present1_hook), reinterpret_cast<void**>(&g_present1))) {
        MH_RemoveHook(g_present_target);
        mtlog::write("Present1 could not be hooked: no gauge or menu.");
        return false;
    }
    g_installed = true;
    g_enabled = true;
    if (MH_EnableHook(g_present_target) != MH_OK || MH_EnableHook(g_present1_target) != MH_OK) {
        mtlog::write("The Present hooks could not be enabled: no gauge or menu.");
        uninstall();
        return false;
    }
    mtlog::writef("Present hooks installed (queue at +0x%zX).", g_queue_offset);
    return true;
}

bool uninstall() {
    if (!g_installed) return true;
    g_enabled = false;
    const auto off = [](void* target) {
        const auto status = MH_DisableHook(target);
        return status == MH_OK || status == MH_ERROR_DISABLED;
    };
    if (!off(g_present_target) || !off(g_present1_target)) {
        mtlog::write("The Present hooks could not be disabled; staying loaded.");
        return false;
    }
    int idle = 0;
    for (int i = 0; i < 500 && idle < 10; ++i) {
        idle = g_in_flight.load(std::memory_order_acquire) == 0 ? idle + 1 : 0;
        Sleep(10);
    }
    if (idle < 10) {
        mtlog::write("Present is still in use; staying loaded.");
        return false;
    }
    MH_RemoveHook(g_present_target);
    MH_RemoveHook(g_present1_target);
    release_resources();
    if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
    g_installed = false;
    mtlog::write("Present hooks removed.");
    return true;
}

} // namespace renderer
