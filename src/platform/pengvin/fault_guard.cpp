#include "core/fault_guard.hpp"

#include "platform/pengvin/host.hpp"

namespace fault_guard {

// Unlike on Windows, the destructors of what was running do not run after a fault: see natives.cpp for the tick.
bool run(void (*fn)(void*), void* argument, std::uint32_t* code) noexcept {
    if (!fn) return false;
    struct Call { void (*fn)(void*); void* argument; } call{fn, argument};
    const auto& ext = pengvin::host().memory_ext;
    std::uint32_t signal{};
    std::uintptr_t address{};
    const bool ok = ext.run_guarded(ext.ctx, [](std::uintptr_t arg) {
        const auto& c = *reinterpret_cast<const Call*>(arg);
        c.fn(c.argument);
    }, reinterpret_cast<std::uintptr_t>(&call), &signal, &address);
    if (!ok && code) *code = signal;
    return ok;
}

} // namespace fault_guard
