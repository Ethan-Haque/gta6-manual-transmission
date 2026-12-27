#include "game/trigger_effects.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
#include "core/platform.hpp"
#include "platform/pengvin/host.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <thread>

// The game hands its controller effects to a function that it reaches through a pointer. PengVIn has put its own function there,
// which sends the trigger effects to the controller and then calls the game's. Ours goes in front of both and, when
// the game wants something of the trigger that the mod has taken, adds the mod's effect to the end of the list: the last one counts. The game's function skips effects for the triggers.
namespace trigger_effects {
namespace {

constexpr std::uint32_t kRightTrigger = 3;
constexpr std::int32_t kOff = 2, kVibration = 5;
constexpr std::uint64_t kStaleMs = 500;
constexpr std::size_t kMostEffects = 64;

struct EffectList {
    const void* const* items;
    std::uint32_t count;
};
using Handler = void (MT_GAMECALL*)(void* pad, const EffectList*);
using KindFn = std::int32_t (MT_GAMECALL*)(const void* effect);

// An effect as the game makes them. Of its table only the second entry is called, which tells the kind.
struct Effect {
    const KindFn* table;
    std::uint32_t target;
    std::uint32_t unknown;
    std::uint8_t values[16]; // of a vibration: start position, amplitude, frequency
    std::int32_t kind;       // ours
};
static_assert(offsetof(Effect, target) == 8 && offsetof(Effect, values) == 16 && offsetof(Effect, kind) == 32);
constexpr std::size_t kFields = offsetof(Effect, kind) - offsetof(Effect, target);

MT_GAMECALL std::int32_t kind_of(const void* effect) { return static_cast<const Effect*>(effect)->kind; }
constexpr std::array<KindFn, 8> kTable{&kind_of, &kind_of, &kind_of, &kind_of, &kind_of, &kind_of, &kind_of, &kind_of};

std::atomic<Handler> g_next{};

// Held while an effect is sent, too: a call of the game's and one of the tick's must not overtake each other.
std::mutex g_mutex;
Effect g_game{kTable.data(), kRightTrigger, 0, {}, kOff}; // what the game wanted of the trigger last
Effect g_own{kTable.data(), kRightTrigger, 0, {}, kOff};  // what the mod wants
bool g_taken{};
std::uint64_t g_set_at{};

// True if the game wants something of the gas trigger, which is noted.
bool remember(const EffectList& list) {
    bool found = false;
    for (std::uint32_t i = 0; i < list.count; ++i) {
        const auto* const effect = static_cast<const std::uint8_t*>(list.items[i]);
        if (!effect) continue;
        std::uint32_t target{};
        std::memcpy(&target, effect + offsetof(Effect, target), sizeof(target));
        if (target != kRightTrigger) continue;
        const KindFn* table{};
        std::memcpy(&table, effect, sizeof(table));
        g_game.kind = table[1](effect);
        std::memcpy(&g_game.target, effect + offsetof(Effect, target), kFields);
        found = true;
    }
    return found;
}

MT_GAMECALL void handle(void* pad, const EffectList* list) {
    const auto next = g_next.load(std::memory_order_acquire);
    if (!list || list->count >= kMostEffects || (list->count && !list->items)) return next(pad, list);
    const std::lock_guard lock(g_mutex);
    if (!remember(*list) || !g_taken) return next(pad, list);
    std::array<const void*, kMostEffects> items;
    std::copy_n(list->items, list->count, items.begin());
    items[list->count] = &g_own;
    const EffectList longer{items.data(), list->count + 1};
    next(pad, &longer);
}

// The game calls only when it has an effect itself, which can be once a second: ours are sent at once, without a pad. PengVIn takes that,
// and the game's function needs the pad only for the motors. With the lock held.
void send(const Effect& effect) {
    const void* const item = &effect;
    const EffectList list{&item, 1};
    if (const auto next = g_next.load(std::memory_order_acquire)) next(nullptr, &list);
}

void give_back() {
    if (!g_taken) return;
    g_taken = false;
    send(g_game);
}

// While loading the tick stands still, and the trigger must not go on.
void watch() {
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const std::lock_guard lock(g_mutex);
        if (platform::now_ms() - g_set_at > kStaleMs) give_back();
    }
}

} // namespace

bool install(std::uintptr_t image_base, std::uint32_t slot_rva, std::uint32_t handler_rva) {
    if (g_next.load(std::memory_order_acquire)) return true;
    const auto slot = image_base + slot_rva;
    std::uintptr_t current{};
    if (!memory::read(slot, current) || !memory::executable(current)) {
        mtlog::write("Trigger effects: the game's code is not as expected; the triggers stay the game's.");
        return false;
    }
    if (current == image_base + handler_rva) { // nobody would send them
        mtlog::write("Trigger effects: this PengVIn does not bring them to the controller.");
        return false;
    }
    const auto& ext = pengvin::host().memory_ext;
    const auto ours = reinterpret_cast<std::uintptr_t>(&handle);
    g_next.store(reinterpret_cast<Handler>(current), std::memory_order_release);
    if (!ext.patch_live || !ext.patch_live(ext.ctx, slot, reinterpret_cast<const std::uint8_t*>(&current),
            reinterpret_cast<const std::uint8_t*>(&ours), sizeof(ours))) {
        g_next.store(nullptr, std::memory_order_release);
        mtlog::write("Trigger effects: refused by PengVIn; the triggers stay the game's.");
        return false;
    }
    mtlog::write("Trigger effects: installed.");
    return true;
}

void set(const trans::TriggerEffect& effect) noexcept {
    if (!g_next.load(std::memory_order_acquire)) return;
    [[maybe_unused]] static const bool watching = [] { std::thread(watch).detach(); return true; }();
    const std::lock_guard lock(g_mutex);
    g_set_at = platform::now_ms();
    const std::int32_t kind = effect.amplitude ? kVibration : kOff;
    if (g_taken && g_own.kind == kind && g_own.values[1] == effect.amplitude && g_own.values[2] == effect.frequency) return;
    g_own = {kTable.data(), kRightTrigger, 0, {0, effect.amplitude, effect.frequency}, kind};
    g_taken = true;
    send(g_own);
}

void release() noexcept {
    const std::lock_guard lock(g_mutex);
    give_back();
}

GameEffect game_effect() noexcept {
    if (!g_next.load(std::memory_order_acquire)) return {};
    const std::lock_guard lock(g_mutex);
    return {g_game.kind, {g_game.values[0], g_game.values[1], g_game.values[2]}};
}

} // namespace trigger_effects
