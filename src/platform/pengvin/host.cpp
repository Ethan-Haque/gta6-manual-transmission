#include "platform/pengvin/host.hpp"

#include "core/log.hpp"

#include <atomic>
#include <cstddef>

namespace pengvin {
namespace {
const pengvin_host_api_t* g_host{};
std::atomic<int> g_stage{kLook};
} // namespace

void set_host(const pengvin_host_api_t* host) noexcept { g_host = host; }
const pengvin_host_api_t& host() noexcept { return *g_host; }

std::uint32_t pad_extras(std::uint32_t slot) noexcept {
    constexpr auto needed = offsetof(pengvin_host_api_t, input_more) + sizeof(pengvin_input_more_api_t);
    if (host().size < needed || !host().input_more.pad_extras) return 0;
    return host().input_more.pad_extras(host().input_more.ctx, slot);
}

std::string text(pengvin_utf8_t value) {
    return value.data ? std::string(reinterpret_cast<const char*>(value.data), value.len) : std::string{};
}

void say(pengvin_log_level_t level, const std::string& message) {
    mtlog::write(message);
    host().log(host().ctx, level, {reinterpret_cast<const std::uint8_t*>(message.data()), message.size()});
}

void set_stage(int stage) noexcept { g_stage.store(stage, std::memory_order_relaxed); }
int stage() noexcept { return g_stage.load(std::memory_order_relaxed); }

} // namespace pengvin
