#include "game/pad_hook.hpp"

#include "core/log.hpp"
#include "core/platform.hpp"
#include "game/game_state.hpp"
#include "input/input.hpp"
#include "platform/pengvin/host.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

// The same as src/game/pad_hook.cpp, with PengVIn's pad callback in place of a hook, and with the keyboard: PengVIn
// hands the game its keys, so W and S never pass through a pad. They are routed here in the tick, and physics_hook
// puts the result in the place of what the game made of them.
namespace pad_hook {
namespace {

input::PadRouter g_router;
std::atomic<bool> g_installed{}, g_keyboard{};

std::atomic<std::uint16_t> g_buttons{};
std::atomic<float> g_left{}, g_right{};
std::atomic<std::uint64_t> g_read_at{};
std::atomic<int> g_slot{-1}; // of the pad in use; only the input thread changes it

// Create of a DualSense; only the input thread uses it.
struct Create { bool down{}, taken{}, let_go{}, tapped{}; };
Create g_create;
constexpr std::uint8_t kCameraKey = 'V'; // PengVIn's default
constexpr std::uint64_t kCameraKeyMs = 60;  // a tap to PengVIn is under 250
std::uint64_t g_camera_key_until{};         // 0: not held
constexpr std::uint16_t kXinputView = 0x0020;
constexpr std::uint32_t kWholePad = UINT32_MAX;

float clean(float v) { return v == v ? v : 0.0f; }

constexpr std::uint32_t kRumbleMs = 500; // renewed every tick; while loading the tick stands still, and the motors must not go on
std::atomic<bool> g_rumbling{};

// As PengVIn takes it. The end of a fading rumble comes out as 0.
std::uint16_t strength(float v) noexcept { return static_cast<std::uint16_t>(std::lround(std::clamp(clean(v), 0.0f, 1.0f) * 65535.0f)); }

// PengVIn runs each motor at the most that the game or a mod asks for.
bool send_rumble(std::uint16_t low, std::uint16_t high, std::uint32_t duration) noexcept {
    const auto& more = pengvin::host().input_more;
    const int slot = g_slot.load(std::memory_order_relaxed);
    if (!more.rumble || slot < 0) return false;
    return more.rumble(more.ctx, static_cast<std::uint32_t>(slot), low, high, duration);
}

} // namespace

bool installed() noexcept { return g_installed.load(std::memory_order_acquire); }

bool install(std::uintptr_t, std::uint32_t, std::uint32_t) {
    if (installed()) return true;
    g_installed.store(true, std::memory_order_release);
    mtlog::write("Pads are routed through the manual gearbox.");
    return true;
}

bool uninstall() {
    set_routing(false, {}, {});
    set_override(false, 0.0f);
    set_captured(0);
    set_layer({});
    set_rumble(0.0f, 0.0f);
    return true;
}

RawPad latest() noexcept {
    RawPad pad;
    const bool read = platform::now_ms() - g_read_at.load(std::memory_order_acquire) < 1000;
    pad.present = installed() && (read || key_pedals()); // the keys are pedals as good as any
    if (!installed() || !read) return pad;
    pad.buttons = g_buttons.load(std::memory_order_acquire);
    pad.layered = g_router.layered();
    pad.passed = g_router.passed();
    pad.left_trigger = g_left.load(std::memory_order_relaxed);
    pad.right_trigger = g_right.load(std::memory_order_relaxed);
    return pad;
}

bool set_rumble(float low, float high) noexcept {
    if (pengvin::stage() < pengvin::kKeyboard || !installed()) return false;
    const auto deep = strength(low), sharp = strength(high);
    const bool on = deep || sharp;
    // Silent before and still: leave the motors to the game. Otherwise once more, so that they stop.
    if (!g_rumbling.exchange(on, std::memory_order_acq_rel) && !on) return true;
    return send_rumble(deep, sharp, on ? kRumbleMs : 0);
}

// The game's own calls are not seen here.
Motors game_rumble() noexcept { return {}; }
void watch_game_rumble() noexcept {}

void set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept {
    g_router.set_routing(active, context, hidden);
    pengvin::claim_driving_keys(active ? hidden.own_keys : pengvin::KeySet{});
    if (!active || !key_pedals()) return;
    const auto keys = input::held_pedals();
    g_router.route({keys.throttle, keys.brake}, platform::now_ms());
}

void log_buttons() noexcept {}

void set_captured(std::uint16_t xinput_buttons) noexcept {
    g_router.set_captured(xinput_buttons);
    pengvin::claim_menu_keys(xinput_buttons != 0);
}

void set_layer(const input::ViewLayer::Setup& setup) noexcept { g_router.set_layer(setup); }
void set_override(bool active, float throttle) noexcept { g_router.set_override(active, throttle); }
// The test driver is made for the Windows runners.
bool virtual_supported() noexcept { return false; }
void set_virtual(const dev::PadValues&) noexcept {}
void release_virtual() noexcept {}
bool virtual_touched() noexcept { return false; }
void set_key_throttle(bool held) noexcept { g_router.set_key_throttle(held); }
bool keys_become_buttons() noexcept { return false; }
void set_keyboard(bool active) noexcept { g_keyboard.store(active, std::memory_order_relaxed); }
bool key_pedals() noexcept { return g_keyboard.load(std::memory_order_relaxed) && pengvin::stage() >= pengvin::kKeyboard; }
float player_throttle() noexcept { return g_router.player_throttle(); }
float player_brake() noexcept { return g_router.player_brake(); }
float held_brake() noexcept { return g_router.held_brake(); }
bool wants_handbrake() noexcept { return g_router.wants_handbrake(); }

} // namespace pad_hook

namespace pengvin {

int pad_slot() noexcept { return pad_hook::g_slot.load(std::memory_order_relaxed); }

namespace {

// PengVIn makes the touchpad's click View if it can read it, and Create a change of the camera. In a car Create is
// View here, as on Windows: it gives the game its buttons and starts the menu's combos. Whose a press is does not
// change until it is let go. A tap still changes the camera, see tap_camera.
// Returns what PengVIn is to take away: only a wholly blocked reading keeps its camera change from coming too.
std::uint32_t take_create(std::uint32_t extras, bool paused, std::uint32_t& buttons) noexcept {
    using namespace pad_hook;
    const bool down = extras & PENGVIN_PAD_EXTRA_CREATE;
    const bool pressed = down && !g_create.down;
    g_create.down = down;
    // Other pads, and a DualSense whose touchpad cannot be read, have it as View already.
    const bool split = !(buttons & PENGVIN_PAD_VIEW) || (extras & PENGVIN_PAD_EXTRA_TOUCHPAD);
    if (pressed) g_create.taken = split && !paused && g_router.layer_button() == kXinputView;
    if (pressed) g_create.let_go = false;
    if (!down && g_create.taken) g_create = {false, false, true, false};
    if (!g_create.taken) return 0;
    buttons |= PENGVIN_PAD_VIEW;
    return pressed ? kWholePad : 0;
}

// The layer answers a tap with View, which opens the map. That is the touchpad's; for Create PengVIn's camera key is
// tapped instead.
void tap_camera(std::uint32_t pressed, std::uint32_t& routed, std::uint64_t now) noexcept {
    using namespace pad_hook;
    if (!g_create.let_go) return;
    if ((pressed & PENGVIN_PAD_VIEW) || !(routed & PENGVIN_PAD_VIEW)) {
        g_create.let_go = false;
        return;
    }
    routed &= ~PENGVIN_PAD_VIEW;
    if (g_create.tapped) return; // View comes for longer than one reading
    g_create.tapped = true;
    const auto& keys = host().input_ext;
    if (!g_camera_key_until && keys.inject_key && keys.inject_key(keys.ctx, kCameraKey, true)) g_camera_key_until = now + kCameraKeyMs;
}

} // namespace

void release_camera_key() noexcept {
    using namespace pad_hook;
    if (!g_camera_key_until || platform::now_ms() < g_camera_key_until) return;
    const auto& keys = host().input_ext;
    if (keys.inject_key(keys.ctx, kCameraKey, false)) g_camera_key_until = 0;
}

// Every poll and for every slot, also the empty ones. On PengVIn's input thread.
std::uint32_t on_gamepad(std::uint32_t slot, bool connected, pengvin_pad_t* pad) noexcept {
    using namespace pad_hook;
    const int number = static_cast<int>(slot);
    if (!connected || !pad) {
        if (g_slot == number) g_slot = -1;
        return 0;
    }
    // Two pads: the one that was used last. A second one lying around must not let go of the first one's pedals.
    const auto extras = pad_extras(slot);
    const bool used = pad->buttons != 0 || (extras & PENGVIN_PAD_EXTRA_CREATE) || pad->left_trigger > 0.1f || pad->right_trigger > 0.1f;
    if ((g_slot < 0 || used) && g_slot.exchange(number) != number) g_create = {};
    if (g_slot != number) return 0;
    const bool paused = game_state::paused();
    const auto take_away = take_create(extras, paused, pad->buttons);

    g_left.store(clean(pad->left_trigger), std::memory_order_relaxed);
    g_right.store(clean(pad->right_trigger), std::memory_order_relaxed);
    const auto now = platform::now_ms();

    input::Pad routed{pad->buttons, pad->left_trigger, pad->right_trigger};
    const input::PadRouter::Moment moment{now, paused, nullptr, nullptr};
    // While the player drives with the keys, the tick routes those; the resting pad must not overwrite them.
    if (key_pedals()) g_router.apply_buttons(routed, moment);
    else g_router.apply(routed, moment);
    tap_camera(pad->buttons, routed.buttons, now);
    // After the router: the tick must not see a press before it is known whose it is.
    g_buttons.store(input::to_xinput(pad->buttons), std::memory_order_release);
    g_read_at.store(now, std::memory_order_release);
    pad->buttons = routed.buttons;
    pad->left_trigger = routed.left;
    pad->right_trigger = routed.right;
    return take_away;
}

} // namespace pengvin
