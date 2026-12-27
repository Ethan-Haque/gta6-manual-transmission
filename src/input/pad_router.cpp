#include "input/pad_router.hpp"

#include <algorithm>

namespace input {
namespace {

// GameInputGamepadButtons and the XINPUT_GAMEPAD_* masks, repeated here so this file needs no Windows headers.
struct ButtonPair { std::uint32_t gameinput; std::uint16_t xinput; };
constexpr ButtonPair kButtonMap[]{
    {0x0001, 0x0010}, {0x0002, 0x0020},                     // Start, Back
    {0x0004, 0x1000}, {0x0008, 0x2000},                     // A, B
    {0x0010, 0x4000}, {0x0020, 0x8000},                     // X, Y
    {0x0040, 0x0001}, {0x0080, 0x0002}, {0x0100, 0x0004}, {0x0200, 0x0008}, // D-pad up, down, left, right
    {0x0400, 0x0100}, {0x0800, 0x0200},                     // LB, RB
    {0x1000, 0x0040}, {0x2000, 0x0080},                     // LS, RS
};

constexpr float kKeyThrottleRise = 0.35f, kKeyThrottleFall = 0.15f; // seconds for full travel

float clean(float v) { return v == v ? v : 0.0f; }

} // namespace

std::uint16_t to_xinput(std::uint32_t buttons) noexcept {
    std::uint16_t out{};
    for (const auto& [from, to] : kButtonMap) if (buttons & from) out |= to;
    return out;
}

std::uint32_t to_gameinput(std::uint16_t buttons) noexcept {
    std::uint32_t out{};
    for (const auto& [to, from] : kButtonMap) if (buttons & from) out |= to;
    return out;
}

// Key throttle, eased. A trigger passes through untouched.
float PadRouter::ease_throttle(float pressed, std::uint64_t now) noexcept {
    const float dt = static_cast<float>(std::min<std::uint64_t>(now - eased_at_.exchange(now), 100)) / 1000.0f;
    if (key_throttle_.load(std::memory_order_relaxed)) easing_.store(true, std::memory_order_relaxed);
    if (!easing_.load(std::memory_order_relaxed)) {
        eased_.store(0.0f, std::memory_order_relaxed);
        return pressed;
    }
    float value = eased_.load(std::memory_order_relaxed);
    value = pressed > value ? std::min(pressed, value + dt / kKeyThrottleRise)
                            : std::max(pressed, value - dt / kKeyThrottleFall);
    eased_.store(value, std::memory_order_relaxed);
    if (value == pressed && !key_throttle_.load(std::memory_order_relaxed)) easing_.store(false, std::memory_order_relaxed);
    return value;
}

trans::Pedals PadRouter::route(trans::Pedals player, std::uint64_t now) noexcept {
    player.throttle = ease_throttle(player.throttle, now);
    player_brake_.store(player.brake, std::memory_order_relaxed);
    player_throttle_.store(player.throttle, std::memory_order_relaxed);
    trans::PedalContext context;
    context.gear = gear_.load(std::memory_order_relaxed);
    context.engagement = engagement_.load(std::memory_order_relaxed);
    context.stalled = stalled_.load(std::memory_order_relaxed);
    context.speed = speed_.load(std::memory_order_relaxed);
    context.forward = forward_.load(std::memory_order_relaxed);
    context.allow_burnout = burnout_.load(std::memory_order_relaxed);
    context.free_engine = free_engine_.load(std::memory_order_relaxed);
    context.free_revs = free_revs_.load(std::memory_order_relaxed);
    context.at_rest = at_rest_.load(std::memory_order_relaxed);
    context.free_roll = free_roll_.load(std::memory_order_relaxed);
    const auto routed = trans::route_pedals(player, context);
    handbrake_.store(routed.handbrake, std::memory_order_relaxed);
    held_brake_.store(routed.handbrake ? player.brake : 0.0f, std::memory_order_relaxed);
    return routed.game;
}

// Returns the buttons that are the game's now, whatever the mod does with them otherwise.
std::uint16_t PadRouter::apply_layer(Pad& pad, const Moment& moment) noexcept {
    const auto raw = to_xinput(pad.buttons);
    const auto by_keys = moment.held_keys ? runner_keys::buttons(moment.held_keys()) : std::uint16_t{};
    const auto out = layer_.update(raw, by_keys, {!moment.paused && layer_active_.load(std::memory_order_acquire),
        layer_button_.load(std::memory_order_relaxed), layer_chords_.load(std::memory_order_relaxed)}, moment.now);
    pad.buttons = (pad.buttons & ~to_gameinput(raw)) | to_gameinput(out.buttons);
    return out.owned;
}

void PadRouter::hide_buttons(Pad& pad, const Moment& moment, std::uint16_t owned) noexcept {
    // The keys are read here, not in the tick: a press must not slip through between two frames.
    const auto held = moment.held_keys ? keys_.update(moment.held_keys(), moment.now) : 0u;
    const auto hidden = runner_keys::hidden(hidden_.load(std::memory_order_relaxed),
        own_keys_.load(std::memory_order_relaxed), held);
    pad.buttons &= ~to_gameinput(static_cast<std::uint16_t>(((hidden | blocked_.load(std::memory_order_relaxed)) & ~owned) |
        (moment.echo_buttons ? moment.echo_buttons() : 0)));
}

PadRouter::Result PadRouter::apply_buttons(Pad& pad, const Moment& moment) noexcept {
    const auto result = filter_buttons(pad, moment);
    passed_.store(to_xinput(pad.buttons), std::memory_order_relaxed);
    return result;
}

PadRouter::Result PadRouter::filter_buttons(Pad& pad, const Moment& moment) noexcept {
    const auto owned = apply_layer(pad, moment);
    if (moment.paused) return Result::Paused;
    pad.buttons &= ~captured_.load(std::memory_order_relaxed);
    if (override_.load(std::memory_order_acquire) || !routing()) return Result::Unrouted;
    hide_buttons(pad, moment, owned);
    return Result::Routed;
}

PadRouter::Result PadRouter::apply(Pad& pad, const Moment& moment) noexcept {
    const auto result = apply_buttons(pad, moment);
    if (result == Result::Paused) return result;
    if (override_.load(std::memory_order_acquire)) {
        pad.right = override_throttle_.load(std::memory_order_relaxed);
        pad.left = 0.0f;
    } else if (result == Result::Routed) {
        const auto game = route({hide_right_.load(std::memory_order_relaxed) ? 0.0f : clean(pad.right),
                                 hide_left_.load(std::memory_order_relaxed) ? 0.0f : clean(pad.left)}, moment.now);
        pad.right = game.throttle;
        pad.left = game.brake;
    }
    return result;
}

void PadRouter::set_routing(bool active, const trans::PedalContext& context, const Hidden& hidden) noexcept {
    gear_.store(context.gear, std::memory_order_relaxed);
    engagement_.store(context.engagement, std::memory_order_relaxed);
    stalled_.store(context.stalled, std::memory_order_relaxed);
    speed_.store(context.speed, std::memory_order_relaxed);
    forward_.store(context.forward, std::memory_order_relaxed);
    burnout_.store(context.allow_burnout, std::memory_order_relaxed);
    free_roll_.store(context.free_roll, std::memory_order_relaxed);
    free_engine_.store(context.free_engine, std::memory_order_relaxed);
    free_revs_.store(context.free_revs, std::memory_order_relaxed);
    at_rest_.store(context.at_rest, std::memory_order_relaxed);
    hidden_.store(hidden.buttons, std::memory_order_relaxed);
    blocked_.store(hidden.blocked, std::memory_order_relaxed);
    own_keys_.store(hidden.keys, std::memory_order_relaxed);
    hide_left_.store(hidden.left_trigger, std::memory_order_relaxed);
    hide_right_.store(hidden.right_trigger, std::memory_order_relaxed);
    routing_.store(active, std::memory_order_release);
    if (!active) {
        handbrake_.store(false, std::memory_order_relaxed);
        held_brake_.store(0.0f, std::memory_order_relaxed);
    }
}

void PadRouter::set_captured(std::uint16_t xinput_buttons) noexcept {
    captured_.store(to_gameinput(xinput_buttons), std::memory_order_relaxed);
}

void PadRouter::set_layer(const ViewLayer::Setup& setup) noexcept {
    layer_button_.store(setup.button, std::memory_order_relaxed);
    layer_chords_.store(setup.chords, std::memory_order_relaxed);
    layer_active_.store(setup.active, std::memory_order_release);
}

void PadRouter::set_override(bool active, float throttle) noexcept {
    override_throttle_.store(throttle, std::memory_order_relaxed);
    override_.store(active, std::memory_order_release);
}

} // namespace input
