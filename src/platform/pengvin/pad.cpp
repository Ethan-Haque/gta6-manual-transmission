#include "game/pad_hook.hpp"

#include "core/fault_guard.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "core/platform.hpp"
#include "game/game_state.hpp"
#include "input/input.hpp"
#include "platform/pengvin/host.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

// The same as src/game/pad_hook.cpp, with PengVIn's pad callback in place of a hook, and with the keyboard: PengVIn
// hands the game its keys, so W and S never pass through a pad. They are routed here in the tick, and physics_hook
// puts the result in the place of what the game made of them.
namespace pad_hook {
namespace {

input::PadRouter g_router;
std::atomic<bool> g_installed{}, g_keyboard{};
std::uintptr_t g_game_input_address{}; // where the game keeps its IGameInput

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

constexpr int kThrottleKey = 'W', kBrakeKey = 'S';

float clean(float v) { return v == v ? v : 0.0f; }

// --- rumble, through the GameInput device that PengVIn gives the game ---
// It is not in the SDK. The game's own rumble uses the same call: whichever comes last counts.
constexpr std::uint32_t kGameInputKindGamepad = 0x40000;
constexpr std::size_t kReleaseSlot = 2, kGetCurrentReadingSlot = 4, kGetDeviceSlot = 6, kSetRumbleStateSlot = 10;
constexpr std::uint64_t kRumbleStaleMs = 500;

struct RumbleParams { float low, high, left_trigger, right_trigger; };
using GetCurrentReadingFn = std::int32_t (MT_GAMECALL*)(void*, std::uint32_t, void*, void**);
using ReleaseFn = std::uint32_t (MT_GAMECALL*)(void*);
using GetDeviceFn = void (MT_GAMECALL*)(void*, void**);
using SetRumbleStateFn = void (MT_GAMECALL*)(void*, const RumbleParams*);

std::atomic<bool> g_rumbling{};
std::atomic<std::uint64_t> g_rumble_at{};

template<typename F>
F method(void* object, std::size_t slot) {
    std::uintptr_t table{};
    F function{};
    if (!object || !memory::read(reinterpret_cast<std::uintptr_t>(object), table) ||
        !memory::read(table + slot * sizeof(void*), function) ||
        !memory::executable(reinterpret_cast<std::uintptr_t>(function))) return nullptr;
    return function;
}

bool send_rumble(float low, float high) noexcept {
    std::uintptr_t address{};
    if (!memory::read(g_game_input_address, address) || !address) return false;
    auto* const game_input = reinterpret_cast<void*>(address);
    const auto get_reading = method<GetCurrentReadingFn>(game_input, kGetCurrentReadingSlot);
    if (!get_reading) return false;
    bool sent = false;
    const bool ran = fault_guard::guarded([&] {
        void* reading{};
        if (get_reading(game_input, kGameInputKindGamepad, nullptr, &reading) < 0 || !reading) return;
        void* device{};
        if (const auto get_device = method<GetDeviceFn>(reading, kGetDeviceSlot)) get_device(reading, &device);
        if (const auto release = method<ReleaseFn>(reading, kReleaseSlot)) release(reading);
        if (!device) return;
        if (const auto set = method<SetRumbleStateFn>(device, kSetRumbleStateSlot)) {
            const RumbleParams params{low, high, 0.0f, 0.0f};
            set(device, &params);
            sent = true;
        }
        if (const auto release = method<ReleaseFn>(device, kReleaseSlot)) release(device);
    });
    return ran && sent;
}

// While loading the tick stands still, and the motors must not go on. on_gamepad cannot stop them: PengVIn holds the
// lock that the rumble call wants while it runs the callback.
void watch_rumble() {
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (g_rumbling.load(std::memory_order_acquire) &&
            platform::now_ms() - g_rumble_at.load(std::memory_order_relaxed) > kRumbleStaleMs &&
            g_rumbling.exchange(false)) send_rumble(0.0f, 0.0f);
    }
}

} // namespace

bool installed() noexcept { return g_installed.load(std::memory_order_acquire); }

bool install(std::uintptr_t image_base, std::uint32_t, std::uint32_t global_rva) {
    if (installed()) return true;
    g_game_input_address = image_base + global_rva;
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
    low = std::clamp(clean(low), 0.0f, 1.0f);
    high = std::clamp(clean(high), 0.0f, 1.0f);
    const bool on = low > 0.0f || high > 0.0f;
    g_rumble_at.store(platform::now_ms(), std::memory_order_relaxed);
    // Silent before and still: leave the motors to the game. Otherwise once more, so that they stop.
    if (!g_rumbling.exchange(on, std::memory_order_acq_rel) && !on) return true;
    if (on) {
        [[maybe_unused]] static const bool watching = [] { std::thread(watch_rumble).detach(); return true; }();
    }
    return send_rumble(low, high);
}

// The game's own calls are not seen here.
Motors game_rumble() noexcept { return {}; }
void watch_game_rumble() noexcept {}

void set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept {
    g_router.set_routing(active, context, hidden);
    pengvin::claim_driving_keys(active ? hidden.own_keys : pengvin::KeySet{});
    if (!active || !key_pedals()) return;
    const bool focus = input::game_has_focus(); // without it both count as let go
    g_router.route({focus && input::key_down(kThrottleKey) ? 1.0f : 0.0f, focus && input::key_down(kBrakeKey) ? 1.0f : 0.0f},
        platform::now_ms());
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
