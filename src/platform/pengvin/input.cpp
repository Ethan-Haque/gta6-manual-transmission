#include "input/input.hpp"

#include "core/log.hpp"
#include "core/platform.hpp"
#include "game/game_state.hpp"
#include "input/wheel.hpp"
#include "platform/pengvin/host.hpp"

#include <array>
#include <atomic>
#include <cstdlib>
#include <mutex>

namespace {

std::array<std::atomic<std::uint64_t>, 4> g_driving_keys{}; // bits of virtual-key codes
std::atomic<bool> g_menu_keys{};
std::atomic<std::uint8_t> g_mouse_buttons{};

// The keys for walking that are kept from the game, and those given back to it while they are held.
std::mutex g_walk_mutex;
input::KeySet g_walk_taken, g_walk_returned;

constexpr int kTab = 0x09;

// The order of the bits in on_mouse is not documented; the usual one is taken.
constexpr int kMouseKeys[]{0x01, 0x02, 0x04, 0x05, 0x06}; // left, right, middle, side buttons

} // namespace

namespace input {

bool game_has_focus() noexcept { return pengvin::host().input.window_focused(); }

bool key_down(int virtual_key) noexcept {
    if (pengvin::stage() < pengvin::kKeyboard || virtual_key <= 0 || virtual_key > 0xFF) return false;
    for (std::size_t i = 0; i < std::size(kMouseKeys); ++i)
        if (virtual_key == kMouseKeys[i] && (g_mouse_buttons.load(std::memory_order_relaxed) & (1u << i))) return true;
    return pengvin::host().input.is_key_down(static_cast<std::uint8_t>(virtual_key));
}

bool read_system_pad(SystemPad&) { return false; } // on_gamepad sees them all

bool playstation_pad() noexcept {
    const auto vendor = pengvin::host().input.pad_vendor;
    const int slot = pengvin::pad_slot();
    return vendor && slot >= 0 && vendor(static_cast<std::uint32_t>(slot)) == PENGVIN_PAD_VENDOR_PLAYSTATION;
}

} // namespace input

namespace pengvin {

void claim_driving_keys(const KeySet& keys) noexcept {
    std::array<std::uint64_t, 4> words{};
    for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i]) words[i / 64] |= std::uint64_t{1} << (i % 64);
    for (std::size_t i = 0; i < words.size(); ++i) g_driving_keys[i].store(words[i], std::memory_order_relaxed);
    // PengVIn keeps a key that was taken until it is let go. The player may hold it while getting out, so it is pressed for them.
    const auto& more = host().input_ext;
    std::lock_guard lock(g_walk_mutex);
    for (const auto key : input::kWalkKeys) {
        if (!g_walk_taken[key] || keys[key] || !more.inject_key || !more.inject_key(more.ctx, key, true)) continue;
        g_walk_taken.reset(key);
        g_walk_returned.set(key);
    }
}

void release_walk_key(std::uint8_t vk) noexcept {
    std::lock_guard lock(g_walk_mutex);
    g_walk_taken.reset(vk);
    if (!g_walk_returned[vk]) return;
    g_walk_returned.reset(vk);
    const auto& more = host().input_ext;
    more.inject_key(more.ctx, vk, false);
}

void claim_menu_keys(bool on) noexcept { g_menu_keys.store(on, std::memory_order_relaxed); }

// True keeps the key from the game until it is let go, also for a repeat of a press that was the game's. The mod itself asks
// is_key_down, which still tells.
bool on_key(std::uint8_t vk, bool down, bool repeat) noexcept {
    if (!down || repeat || game_state::paused()) return false; // also when the tick stands still, with the claims of before
    if (g_driving_keys[vk / 64u].load(std::memory_order_relaxed) & (std::uint64_t{1} << (vk % 64u))) {
        std::lock_guard lock(g_walk_mutex);
        for (const auto key : input::kWalkKeys) if (vk == key) g_walk_taken.set(key);
        return true;
    }
    if (g_menu_keys.load(std::memory_order_relaxed))
        for (const auto key : input::kMenuKeys) if (vk == key) return true;
    return false;
}

} // namespace pengvin

namespace wheel {
namespace {
std::atomic<std::uint16_t> g_claimed{}, g_flicked{};
Flicks g_flicks; // only touched by the thread that reads the mouse
} // namespace

bool install() { return true; }
bool uninstall() { return true; }
bool set_enabled(bool) { return true; }

void claim(std::uint16_t directions) noexcept {
    g_claimed.store(directions, std::memory_order_relaxed);
    if (!directions) g_flicked.store(0, std::memory_order_relaxed);
}

std::uint16_t take() noexcept { return g_flicked.exchange(0, std::memory_order_relaxed); }

// PengVIn makes no buttons of the wheel in a car.
std::uint16_t echo_buttons() noexcept { return 0; }
std::uint16_t claimed_echo_buttons() noexcept { return 0; }

} // namespace wheel

namespace pengvin {

// True takes the whole poll from the game, movement and buttons too, so only for one in which the wheel turned.
bool on_mouse(std::uint8_t buttons, std::int32_t turned) noexcept {
    g_mouse_buttons.store(buttons, std::memory_order_relaxed);
    if (!turned) return false;
    static bool logged = false;
    if (!logged) mtlog::writef("Mouse wheel seen: %d.", turned);
    logged = true;
    const auto claimed = wheel::g_claimed.load(std::memory_order_relaxed);
    if (!(claimed & (turned > 0 ? wheel::kUp : wheel::kDown)) || game_state::paused()) return false;
    if (input::key_down(kTab)) return false; // in the weapon wheel it picks an item
    // Whole notches or the 120ths of Windows: the SDK does not say.
    const int delta = std::abs(turned) < 15 ? turned * wheel::kNotch : turned;
    if (const int flick = wheel::g_flicks.add(delta, platform::now_ms()))
        wheel::g_flicked.store(flick > 0 ? wheel::kUp : wheel::kDown, std::memory_order_relaxed);
    return true;
}

} // namespace pengvin
