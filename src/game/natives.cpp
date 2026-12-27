#include "game/natives.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "game/hooked_entry.hpp"
#include "game/hooks.hpp"

#include <Windows.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <shared_mutex>
#include <unordered_map>

namespace natives {
namespace {

// The game's per-frame script update ("UpdateAll"), Scarlett 1.0.2.1; from GTA6Master.
constexpr const char* kUpdateAllPattern = "41 57 41 56 56 57 55 53 48 83 EC 28 48 8D B1 10 07 00 00";
// The same where somebody hooked it before: Darner does, for its own features.
constexpr std::uint32_t kUpdateAllRva = 0x04F677A0;
constexpr std::uint8_t kUpdateAllCode[]{0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28,
    0x48, 0x8D, 0xB1, 0x10, 0x07, 0x00, 0x00};

using UpdateAll = void (*)(void*);

std::unordered_map<std::uint64_t, Handler> g_handlers;
std::shared_mutex g_handlers_mutex;
std::atomic<bool> g_ready{};
std::atomic<std::uint32_t> g_in_hook{};
std::uintptr_t g_update_all{};
UpdateAll g_original{};
TickCallback g_tick{}, g_give_up{};
int g_faults{}; // ticks in a row; only touched by the game thread
constexpr int kMaxFaults = 10;
bool g_registered_unwind{};

// Each native is a stub that does `cmp dword ptr [rcx+10h], 0` and branches out of line to
// code that loads the native's hash with `mov r64, imm64`. Reading that immediate maps
// hash -> handler without any table address.
bool stub_hash(const std::uint8_t* function, std::uint32_t size, const std::uint8_t* text_start,
               const std::uint8_t* text_end, std::uint64_t& hash) {
    const std::uint32_t scan = (std::min)(size, 64u);
    for (std::uint32_t i = 0; i + 10 < scan; ++i) {
        if (function[i] != 0x83 || function[i + 1] != 0x79 || function[i + 2] != 0x10 || function[i + 3] != 0x00) continue;
        const std::uint8_t* target{};
        const std::uint32_t branch_end = (std::min)(scan, i + 16);
        for (std::uint32_t j = i + 4; j + 2 <= branch_end; ++j) {
            if (function[j] == 0x78) {
                target = function + j + 2 + static_cast<std::int8_t>(function[j + 1]);
                break;
            }
            if (j + 6 <= scan && function[j] == 0x0F && function[j + 1] == 0x88) {
                std::int32_t relative{};
                std::memcpy(&relative, function + j + 2, sizeof(relative));
                target = function + j + 6 + relative;
                break;
            }
        }
        if (!target || target < text_start || target + 16 > text_end) return false;
        for (std::uint32_t j = 0; j < 16 && target + j + 10 <= text_end; ++j) {
            if (target[j] == 0x48 && target[j + 1] >= 0xB8 && target[j + 1] <= 0xBF) {
                std::memcpy(&hash, target + j + 2, sizeof(hash));
                return hash != 0;
            }
        }
        return false;
    }
    return false;
}

std::size_t resolve_handlers(const memory::Image& image) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image.base + dos->e_lfanew);
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!directory.VirtualAddress || directory.Size < sizeof(RUNTIME_FUNCTION)) return 0;
    const auto* functions = reinterpret_cast<const RUNTIME_FUNCTION*>(image.base + directory.VirtualAddress);
    const auto count = directory.Size / sizeof(RUNTIME_FUNCTION);
    const auto* text_start = reinterpret_cast<const std::uint8_t*>(image.text_start);
    const auto* text_end = reinterpret_cast<const std::uint8_t*>(image.text_end);

    std::unordered_map<std::uint64_t, Handler> handlers;
    handlers.reserve(8192);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& f = functions[i];
        if (f.EndAddress <= f.BeginAddress) continue;
        const auto address = image.base + f.BeginAddress;
        const auto length = f.EndAddress - f.BeginAddress;
        if (address < image.text_start || address + length > image.text_end) continue;
        std::uint64_t hash{};
        fault_guard::guarded([&] {
            if (stub_hash(reinterpret_cast<const std::uint8_t*>(address), length, text_start, text_end, hash))
                handlers.emplace(hash, reinterpret_cast<Handler>(address));
        });
    }
    std::unique_lock lock(g_handlers_mutex);
    g_handlers.swap(handlers);
    return g_handlers.size();
}

// A fault in our tick must never take the game down with it.
void run_tick() {
    if (g_faults >= kMaxFaults) return;
    if (fault_guard::guarded([] { g_tick(); })) {
        g_faults = 0;
        return;
    }
    mtlog::write("Tick faulted; skipped this frame.");
    if (++g_faults < kMaxFaults) return;
    mtlog::write("The tick keeps faulting: the mod is off until the game restarts.");
    if (g_give_up) fault_guard::guarded([] { g_give_up(); });
}

void hooked_update_all(void* collection) {
    g_in_hook.fetch_add(1, std::memory_order_acq_rel);
    if (g_original) g_original(collection);
    if (g_ready.load(std::memory_order_acquire) && g_tick) run_tick();
    g_in_hook.fetch_sub(1, std::memory_order_acq_rel);
}

Handler find(std::uint64_t hash) noexcept {
    std::shared_lock lock(g_handlers_mutex);
    const auto it = g_handlers.find(hash);
    return it == g_handlers.end() ? nullptr : it->second;
}

// Last resort only. Each native takes the game's global native lock (+0xAAD44E0 in 1.0.2.1) and frees it
// at its end, so one that faults keeps it: other threads can then wait forever, seen as a black screen
// while loading. A native that can fault must not be called at all.
bool call_guarded(Handler handler, CallContext* context) noexcept {
    std::uint32_t code{};
    if (fault_guard::guarded([&] { handler(context); }, &code)) return true;
    mtlog::writef("Native handler faulted (0x%08X); call skipped. The game may hang: its native lock is still held.", code);
    return false;
}

} // namespace

bool initialize(const memory::Image& image, TickCallback tick, TickCallback give_up) {
    if (g_ready.load()) return true;
    const auto handlers = resolve_handlers(image);
    mtlog::writef("Resolved %zu native handlers.", handlers);
    if (handlers < 1000) {
        mtlog::write("Too few native handlers; is this the supported game build?");
        return false;
    }
    g_update_all = memory::find_unique(image, kUpdateAllPattern);
    if (!g_update_all) {
        std::uint8_t code[std::size(kUpdateAllCode)]{};
        if (memory::read(image.base + kUpdateAllRva, code, sizeof(code)) && hooks::is_hooked_entry(code, kUpdateAllCode)) {
            g_update_all = image.base + kUpdateAllRva;
            mtlog::write("The script update is hooked already, by the runner or another mod; ours goes in front.");
        }
    }
    if (!g_update_all) {
        mtlog::write("Script update function not found.");
        return false;
    }
    g_registered_unwind = fault_guard::register_unwind_data(image.base);
    if (g_registered_unwind) mtlog::write("Registered the game image's unwind data.");

    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        mtlog::write("MinHook failed to initialize.");
        return false;
    }
    void* original{};
    if (MH_CreateHook(reinterpret_cast<void*>(g_update_all), reinterpret_cast<void*>(&hooked_update_all), &original) != MH_OK) {
        mtlog::write("Could not create the script update hook.");
        return false;
    }
    g_original = reinterpret_cast<UpdateAll>(original);
    g_tick = tick;
    g_give_up = give_up;
    g_ready.store(true, std::memory_order_release);
    mtlog::write("Script update hook: ready.");
    return hooks::queue(reinterpret_cast<void*>(g_update_all), true);
}

bool shutdown() {
    if (!g_update_all) return true;
    g_ready.store(false, std::memory_order_release);
    if (!hooks::disable(reinterpret_cast<void*>(g_update_all))) {
        mtlog::write("Could not disable the script update hook; staying loaded.");
        return false;
    }
    // The trampoline may still be running on the game thread: wait until it has been idle a while.
    for (int idle = 0; idle < 10;) {
        idle = g_in_hook.load(std::memory_order_acquire) == 0 ? idle + 1 : 0;
        Sleep(10);
    }
    MH_RemoveHook(reinterpret_cast<void*>(g_update_all));
    MH_Uninitialize();
    if (g_registered_unwind) fault_guard::unregister_unwind_data();
    g_update_all = 0;
    g_original = nullptr;
    std::unique_lock lock(g_handlers_mutex);
    g_handlers.clear();
    mtlog::write("Script update hook removed.");
    return true;
}

bool ready() noexcept { return g_ready.load(std::memory_order_acquire); }

std::size_t handler_count() noexcept {
    std::shared_lock lock(g_handlers_mutex);
    return g_handlers.size();
}

bool available(std::uint64_t hash) noexcept { return find(hash) != nullptr; }

bool call(std::uint64_t hash, CallContext& context) noexcept {
    const auto handler = find(hash);
    return handler && call_guarded(handler, &context);
}

} // namespace natives
