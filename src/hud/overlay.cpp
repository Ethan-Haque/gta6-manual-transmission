#include "hud/overlay.hpp"

#include "config.hpp"
#include "core/log.hpp"
#include "hud/gauge.hpp"
#include "hud/panel.hpp"
#include "hud/theme.hpp"
#include "mod.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <dwmapi.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <atomic>
#include <thread>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace overlay {
namespace {

constexpr wchar_t kClassName[] = L"gta6_mt_overlay";
constexpr LONG kClickThrough = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
// Interactive without focus: clicks reach the panel while the game keeps the keyboard and keeps running.
constexpr LONG kInteractiveNoFocus = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
constexpr LONG kInteractiveFocus = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW;

std::thread g_thread;
std::atomic<bool> g_running{};
std::atomic<bool> g_panel{};
std::atomic<bool> g_started_ok{};
HWND g_window{};
HWND g_game_window{};

ID3D11Device* g_device{};
ID3D11DeviceContext* g_context{};
IDXGISwapChain* g_swap_chain{};
ID3D11RenderTargetView* g_target{};

// ---------- window / device ----------

struct FindGame {
    DWORD pid;
    HWND best;
    LONG best_area;
};

BOOL CALLBACK find_game_window(HWND window, LPARAM parameter) {
    auto* find = reinterpret_cast<FindGame*>(parameter);
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    if (pid != find->pid || window == g_window || !IsWindowVisible(window)) return TRUE;
    RECT rect{};
    GetClientRect(window, &rect);
    const LONG area = (rect.right - rect.left) * (rect.bottom - rect.top);
    if (area > find->best_area) { find->best = window; find->best_area = area; }
    return TRUE;
}

void create_target() {
    ID3D11Texture2D* back{};
    if (SUCCEEDED(g_swap_chain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}

void release_target() {
    if (g_target) { g_target->Release(); g_target = nullptr; }
}

bool create_device(HWND window) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, &desc, &g_swap_chain, &g_device, &level, &g_context))) return false;
    create_target();
    return true;
}

void destroy_device() {
    release_target();
    if (g_swap_chain) { g_swap_chain->Release(); g_swap_chain = nullptr; }
    if (g_context) { g_context->Release(); g_context = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (g_panel.load() && ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) return TRUE;
    switch (message) {
    case WM_SIZE:
        if (g_device && wparam != SIZE_MINIMIZED) {
            release_target();
            g_swap_chain->ResizeBuffers(0, LOWORD(lparam), HIWORD(lparam), DXGI_FORMAT_UNKNOWN, 0);
            create_target();
        }
        return 0;
    case WM_CLOSE:
        return 0; // only stop() closes it
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

void apply_interactivity(bool interactive, bool take_focus) {
    SetWindowLongW(g_window, GWL_EXSTYLE,
        !interactive ? kClickThrough : take_focus ? kInteractiveFocus : kInteractiveNoFocus);
    SetLayeredWindowAttributes(g_window, 0, 255, LWA_ALPHA);
    if (interactive && take_focus) {
        SetForegroundWindow(g_window);
    } else if (!interactive && take_focus && g_game_window) {
        SetForegroundWindow(g_game_window);
    }
}

// The panel key is read here, not in the game tick, so it works even if the game stops
// ticking while it is not focused.
bool panel_key_pressed(const Config& config) {
    static bool previous = false;
    bool held = false;
    for (const auto& b : config.bindings.toggle_panel)
        if (b.kind == keys::Kind::Key && (GetAsyncKeyState(b.code) & 0x8000)) held = true;
    const bool pressed = held && !previous;
    previous = held;
    DWORD pid{};
    const HWND foreground = GetForegroundWindow();
    return pressed && foreground && GetWindowThreadProcessId(foreground, &pid) && pid == GetCurrentProcessId();
}

// Keeps the overlay on top of the game's client area; hidden when the game is not in front.
void track_game_window() {
    if (!g_game_window || !IsWindow(g_game_window)) {
        FindGame find{GetCurrentProcessId(), nullptr, 0};
        EnumWindows(find_game_window, reinterpret_cast<LPARAM>(&find));
        g_game_window = find.best;
    }
    const HWND foreground = GetForegroundWindow();
    const bool show = g_game_window && (foreground == g_game_window || foreground == g_window);
    if (!show) {
        if (IsWindowVisible(g_window)) ShowWindow(g_window, SW_HIDE);
        return;
    }
    RECT client{};
    GetClientRect(g_game_window, &client);
    POINT origin{0, 0};
    ClientToScreen(g_game_window, &origin);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    RECT current{};
    GetWindowRect(g_window, &current);
    if (current.left != origin.x || current.top != origin.y || current.right - current.left != width ||
        current.bottom - current.top != height || !IsWindowVisible(g_window)) {
        SetWindowPos(g_window, HWND_TOPMOST, origin.x, origin.y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

// ---------- thread ----------

void run() {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);
    g_window = CreateWindowExW(kClickThrough, kClassName, L"GTA6 MT overlay", WS_POPUP,
        0, 0, 640, 480, nullptr, nullptr, instance, nullptr);
    if (!g_window) {
        mtlog::write("Overlay window could not be created.");
        g_running = false;
        return;
    }
    SetLayeredWindowAttributes(g_window, 0, 255, LWA_ALPHA);
    const MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(g_window, &margins);
    if (!create_device(g_window)) {
        mtlog::write("Overlay D3D11 device could not be created.");
        DestroyWindow(g_window);
        UnregisterClassW(kClassName, instance);
        g_window = nullptr;
        g_running = false;
        return;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX11_Init(g_device, g_context);
    g_started_ok = true;
    mtlog::write("Overlay started.");

    bool interactive = false;
    gauge::Animation animation;
    while (g_running.load()) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        track_game_window();
        const auto config = mod::config_copy();
        if (panel_key_pressed(config)) g_panel = !g_panel.load();
        const bool want_panel = g_panel.load();
        if (want_panel != interactive) {
            interactive = want_panel;
            apply_interactivity(interactive, config.panel_takes_focus);
        }
        if (!IsWindowVisible(g_window)) {
            Sleep(50);
            continue;
        }

        RECT client{};
        GetClientRect(g_window, &client);
        if (client.bottom > 0 && theme::update(static_cast<float>(client.bottom), config.hud.scale))
            ImGui_ImplDX11_InvalidateDeviceObjects(); // NewFrame uploads the new font texture
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        gauge::draw(mod::hud_state(), config, animation);
        const auto debug = mod::debug_state();
        if (interactive) panel::draw(debug);
        else panel::draw_status_card(debug);
        ImGui::Render();

        const float clear[4] = {0, 0, 0, 0};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swap_chain->Present(1, 0);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroy_device();
    DestroyWindow(g_window);
    UnregisterClassW(kClassName, instance);
    g_window = nullptr;
    mtlog::write("Overlay stopped.");
}

} // namespace

bool start() {
    if (g_running.load()) return true;
    g_running = true;
    g_started_ok = false;
    g_thread = std::thread(run);
    for (int i = 0; i < 100 && g_running.load() && !g_started_ok.load(); ++i) Sleep(20);
    return g_started_ok.load();
}

void stop() {
    g_running = false;
    if (g_thread.joinable()) g_thread.join();
}

bool panel_open() noexcept { return g_panel.load(); }
void set_panel_open(bool open) noexcept { g_panel.store(open); }

} // namespace overlay
