#include "game/game_state.hpp"

#include "game/pause_gate.hpp"

#include "core/platform.hpp"

#include <atomic>

namespace game_state {
namespace {

std::atomic<std::uint64_t> g_step_time{}; // 0: no step yet
std::atomic<std::uint32_t> g_ticks{}, g_ticks_at_step{};

} // namespace

void physics_stepped() noexcept {
    // Every vehicle comes by here, on several threads. Most change nothing, and then nothing is written.
    const auto ticks = g_ticks.load(std::memory_order_relaxed);
    if (g_ticks_at_step.load(std::memory_order_relaxed) != ticks) g_ticks_at_step.store(ticks, std::memory_order_relaxed);
    const auto now = platform::now_ms();
    if (g_step_time.load(std::memory_order_relaxed) != now) g_step_time.store(now, std::memory_order_release);
}

void ticked() noexcept { g_ticks.fetch_add(1, std::memory_order_relaxed); }

bool paused() noexcept {
    const auto step = g_step_time.load(std::memory_order_acquire);
    const auto now = platform::now_ms();
    return is_paused({step != 0, now > step ? now - step : 0,
        g_ticks.load(std::memory_order_relaxed) - g_ticks_at_step.load(std::memory_order_relaxed)});
}

} // namespace game_state
