#pragma once

#include <cstdint>

// Runs code under SEH so a hardware fault in game code (a stale entity, an unmapped page)
// fails the call instead of crashing the game. Adapted from GTA6Master (MIT).
namespace fault_guard {

bool run(void (*fn)(void*), void* argument, std::uint32_t* code) noexcept;

template<typename F>
bool guarded(F f, std::uint32_t* code = nullptr) noexcept {
    return run([](void* function) { (*static_cast<F*>(function))(); }, &f, code);
}

// The runners map the game image themselves, so Windows may not know its unwind data, and SEH could
// not unwind through game frames. Registers it when missing; true only if this call added it.
bool register_unwind_data(std::uintptr_t image_base);
void unregister_unwind_data();

} // namespace fault_guard
