#include "platform/pengvin/host.hpp"

#include "core/log.hpp"

#include <atomic>

namespace pengvin {
namespace {
const pengvin_host_api_t* g_host{};
std::atomic<int> g_stage{kLook};
} // namespace

void set_host(const pengvin_host_api_t* host) noexcept { g_host = host; }
const pengvin_host_api_t& host() noexcept { return *g_host; }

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
