#include "game/natives.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "game/pad_hook.hpp"
#include "input/wheel.hpp"
#include "platform/pengvin/host.hpp"

#include <atomic>

namespace natives {
namespace {
TickCallback g_tick{};
std::atomic<bool> g_faulted{};
} // namespace

// PengVIn knows the handlers and runs the tick.
bool initialize(const memory::Image&, TickCallback tick, TickCallback) {
    g_tick = tick;
    return true;
}

bool shutdown() {
    g_tick = nullptr;
    return true;
}

bool ready() noexcept { return g_tick != nullptr; }

std::size_t handler_count() noexcept {
    const auto& ext = pengvin::host().natives_ext;
    return ext.count(ext.ctx);
}

bool available(std::uint64_t hash) noexcept { return pengvin::host().natives.exists(hash); }

bool call(std::uint64_t hash, CallContext& context) noexcept {
    if (pengvin::host().natives.invoke(hash, context.arguments(), context.argument_count(), context.results(),
            CallContext::kResultSlots)) return true;
    static std::atomic<int> reported{};
    if (reported.fetch_add(1, std::memory_order_relaxed) < 20)
        mtlog::writef("Native %016llX: %s.", static_cast<unsigned long long>(hash),
            available(hash) ? "the call failed" : "not known to PengVIn");
    return false;
}

} // namespace natives

namespace pengvin {

bool healthy() noexcept { return !natives::g_faulted.load(std::memory_order_acquire); }

void run_tick() {
    if (!natives::g_tick || !healthy()) return;
    if (fault_guard::guarded([] { natives::g_tick(); })) return;
    // The car goes back to the game by itself: physics_hook takes no orders older than half a second.
    natives::g_faulted.store(true, std::memory_order_release);
    host().log(host().ctx, PENGVIN_LOG_ERROR, PENGVIN_UTF8_LIT("Manual Transmission crashed and is off until the game restarts."));
}

} // namespace pengvin
