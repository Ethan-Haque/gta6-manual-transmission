#pragma once

// Game native calls by hash, and the per-frame game-thread tick.
// The call context, the stub-hash scan and the script-update hook are adapted from
// GTA6Master (github.com/oakboat/gta6master, MIT): see THIRD_PARTY_NOTICES.md.

#include "core/memory.hpp"
#include "core/platform.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>

namespace natives {

struct alignas(16) Guid {
    std::uint64_t low{};
    std::uint64_t high{};
    [[nodiscard]] bool valid() const noexcept { return low != 0 || high != 0; }
    bool operator==(const Guid&) const = default;
};
static_assert(sizeof(Guid) == 16);

struct alignas(16) Vec3 { // the game's vectors take a full 16-byte slot
    float x{}, y{}, z{}, w{};
};
static_assert(sizeof(Vec3) == 16);

#pragma warning(push)
#pragma warning(disable : 4324) // padding from alignas is intended: the game expects 16-byte slots
class CallContext {
public:
    static constexpr std::size_t kMaxSlots = 32;
    CallContext() noexcept { reset(); }

    void reset() noexcept {
        arguments_ = slots_;
        return_value_ = returns_;
        count_ = 0;
        reserved_ = 0;
        valid_ = true;
        std::memset(slots_, 0, sizeof(slots_));
        std::memset(returns_, 0, sizeof(returns_));
    }

    template<typename T>
    void push(T value) noexcept {
        using V = std::decay_t<T>;
        static_assert(sizeof(V) <= 16);
        constexpr std::size_t n = (sizeof(V) + 7) / 8;
        if (!valid_ || static_cast<std::size_t>(count_) + n > kMaxSlots) { valid_ = false; return; }
        if constexpr (std::is_same_v<V, bool>) {
            slots_[count_++] = value ? 1 : 0;
        } else {
            std::memset(&slots_[count_], 0, n * 8);
            std::memcpy(&slots_[count_], &value, sizeof(value));
            count_ += static_cast<std::int32_t>(n);
        }
    }

    template<typename T>
    [[nodiscard]] T result() const noexcept {
        if constexpr (std::is_same_v<T, bool>) {
            return *static_cast<const std::uint8_t*>(return_value_) != 0;
        } else {
            T value{};
            std::memcpy(&value, return_value_, sizeof(value));
            return value;
        }
    }
    [[nodiscard]] bool valid() const noexcept { return valid_; }

    // For hosts that make the call themselves.
    [[nodiscard]] const std::uint64_t* arguments() const noexcept { return slots_; }
    [[nodiscard]] std::size_t argument_count() const noexcept { return static_cast<std::size_t>(count_); }
    [[nodiscard]] std::uint64_t* results() noexcept { return returns_; }
    static constexpr std::size_t kResultSlots = 4;

private:
    // Layout read by the game's native handlers: do not reorder.
    std::uint64_t* arguments_{};
    void* return_value_{};
    std::int32_t count_{};
    std::uint32_t reserved_{};
    bool valid_{true};
    alignas(16) std::uint64_t slots_[kMaxSlots]{};
    alignas(16) std::uint64_t returns_[kResultSlots]{};
};
#pragma warning(pop)

using Handler = void (MT_GAMECALL*)(CallContext*);
using TickCallback = void (*)();

// Gets ready to call natives and hooks the game's script update; `tick` then runs once per frame on
// the game thread, after the game's own scripts.
// `give_up` runs once if the tick keeps faulting, which is then not called again. It must not call natives. Only on Windows:
// PengVIn stops at the first fault, see pengvin::run_tick.
bool initialize(const memory::Image& image, TickCallback tick, TickCallback give_up = nullptr);
// Unhooks and waits for an in-flight tick to finish. False means the DLL must stay loaded.
bool shutdown();
[[nodiscard]] bool ready() noexcept;
[[nodiscard]] std::size_t handler_count() noexcept;
[[nodiscard]] bool available(std::uint64_t hash) noexcept;
bool call(std::uint64_t hash, CallContext& context) noexcept; // false if there is no such native or it failed

// Call only from the tick callback (game thread). Returns Return{} if the call failed.
template<typename Return, typename... Arguments>
Return invoke(std::uint64_t hash, Arguments&&... arguments) noexcept {
    thread_local CallContext context;
    context.reset();
    (context.push(std::forward<Arguments>(arguments)), ...);
    const bool ok = context.valid() && call(hash, context);
    if constexpr (!std::is_void_v<Return>) return ok ? context.result<Return>() : Return{};
}

} // namespace natives
