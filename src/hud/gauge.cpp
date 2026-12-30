#include "hud/gauge.hpp"

#include "hud/corner.hpp"
#include "hud/look.hpp"
#include "hud/theme.hpp"
#include "trans/downshift.hpp"
#include "trans/gearbox.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gauge {
namespace {

constexpr float kMatchRise = 0.08f, kMatchHold = 0.3f, kMatchFade = 0.6f; // seconds the gauge stays lit
constexpr float kRipple = 0.5f;
constexpr float kGearTurn = 0.15f, kLookTurn = 0.25f, kStatusTurn = 0.15f;
constexpr float kNoticeSeconds = 2.0f, kNoticeRise = 0.1f;
constexpr float kIdle = 0.45f;       // how bright the gauge of a dead engine is
constexpr float kWarmUp = 0.05f;     // of the engine's range before the shift point
constexpr float kPulse = 3.0f;       // per second, at the shift point
constexpr float kBlink = 1.6f;       // flashes of an indicator per second, about as many as a real one
constexpr float kBlinkTurn = 0.06f;  // a bulb needs a moment
constexpr float kUnknown = 1.0f;     // seconds to wait for a new vehicle's engine

// The game's D-pad menus and the phone's buttons, measured from the bottom right corner, for a screen 1080 high.
struct Corner { float width, height; };
constexpr float kCornerGap = 14.0f; // between the menu and the dial
// Texts and calls come up there as well, and only a call that was taken or made is known. So the usual place is above them.
constexpr float kMessageWidth = 473.0f, kMessageHeight = 109.0f;

Corner corner_of(mod::CornerMenu menu) {
    switch (menu) {
    case mod::CornerMenu::Car: return {463.0f, 390.0f}; // for the weapon wheel too, whose size was not measured
    case mod::CornerMenu::People: return {168.0f, 175.0f};
    case mod::CornerMenu::Couple: return {260.0f, 225.0f}; // with "Remove Destination"
    case mod::CornerMenu::View: return {230.0f, 165.0f};
    case mod::CornerMenu::Phone: return {190.0f, 165.0f};
    case mod::CornerMenu::Call: return {kMessageWidth, kMessageHeight};
    case mod::CornerMenu::None: break;
    }
    return {};
}

void draw_notice(ImDrawList* draw, const mod::HudState& hud, ImVec2 c, float s, float top) {
    if (hud.message.empty() || hud.message_age >= kNoticeSeconds) return;
    const float rise = motion::smooth(hud.message_age / kNoticeRise);
    const float alpha = rise * std::min(1.0f, (kNoticeSeconds - hud.message_age) / 0.5f); // hold, then fade
    ImFont* font = theme::fonts().notice;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const ImVec2 text = font->CalcTextSizeA(font->FontSize, 10000.0f, 0.0f, hud.message.c_str());
    const ImVec2 half{text.x * 0.5f + 16.0f * s, text.y * 0.5f + 7.0f * s};
    const float x = std::max(half.x + 8.0f * s, std::min(c.x, screen.x - half.x - 8.0f * s));
    float y = c.y - (top + 14.0f) * s - half.y;
    if (y - half.y < 0.0f) y = c.y + (top + 14.0f) * s + half.y; // gauge at the top of the screen
    y += 6.0f * s * (1.0f - rise);
    draw->AddRectFilled({x - half.x, y - half.y}, {x + half.x, y + half.y}, fade(IM_COL32(12, 13, 15, 215), alpha), half.y);
    draw->AddText(font, font->FontSize, {std::round(x - text.x * 0.5f), std::round(y - text.y * 0.5f)},
        fade(theme::kWhite, alpha), hud.message.c_str());
}

// The menu's "Bottom right". Any other place is the player's own choice and stays as it is.
bool usual_place(const HudConfig& hud) {
    const HudConfig usual;
    return std::fabs(hud.x - usual.x) < 0.005f && std::fabs(hud.y - usual.y) < 0.005f;
}

// How far the gauge has to move left for the menu, negative for right, 0 if it is not in its way.
float room_for(mod::CornerMenu menu, const Config& config, const Animation& a) {
    if (menu == mod::CornerMenu::None) return 0.0f;
    const auto size = corner_of(menu);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const auto at = place(config);
    const float unit = screen.y / 1080.0f, gap = kCornerGap * unit, edge = screen.x - a.side;
    if (at.y + at.radius + gap <= screen.y - size.height * unit) return 0.0f;
    return corner::dodge({at.x - at.radius - a.beside, at.x + at.radius}, {edge - size.width * unit, edge}, gap, screen.x) / unit;
}

// The engine's data can be missing for a moment, or while the car sleeps: what is known of a vehicle stays.
void update_look(const mod::HudState& hud, const Config& config, Animation& a, float dt) {
    if (hud.vehicle != a.vehicle) {
        a.vehicle = hud.vehicle;
        a.max_rpm = -1.0f;
        a.unknown = 0.0f;
    }
    if (hud.max_rpm > 0.0f) {
        a.max_rpm = hud.max_rpm;
        a.auto_look = auto_look(hud.vehicle_class, hud.max_rpm, hud.no_reverse, hud.forward_gears);
    } else if (a.max_rpm < 0.0f && (a.unknown += dt) > kUnknown) {
        a.auto_look = auto_look(hud.vehicle_class, -1.0f, false);
    }
    const auto wanted = config.hud.look == GaugeLook::Auto ? a.auto_look : config.hud.look;
    if (a.shown <= 0.0f) { // not on the screen yet
        a.look = a.look_before = wanted;
        a.look_turn = 1.0f;
    } else if (wanted != a.look && a.look_turn >= 1.0f) {
        a.look_before = a.look;
        a.look = wanted;
        a.look_turn = 0.0f;
    }
    a.look_turn = motion::ramp(a.look_turn, true, kLookTurn, dt);
}

void update_match(const mod::HudState& hud, Animation& a, float dt) {
    const bool lit = hud.match != mod::Match::None;
    const ImU32 color = hud.match == mod::Match::RevsLow ? theme::kRevsLow
        : hud.match == mod::Match::RevsHigh ? theme::kRevsHigh : theme::kMatched;
    const float light = !lit ? 0.0f : std::clamp((kMatchHold + kMatchFade - hud.match_age) / kMatchFade, 0.0f, 1.0f)
        * (hud.match == mod::Match::Good ? 0.55f : 1.0f); // a perfect one shines brighter
    // The colour of the last shift may still be there.
    a.match_color = a.light <= 0.0f ? color : mix(a.match_color, color, motion::approach(0.0f, 1.0f, 30.0f, dt));
    a.light = std::min(light, a.light + dt / kMatchRise);
}

void update_indicators(const mod::HudState& hud, Animation& a, bool fresh, float dt) {
    // Starts lit, so that a press shows at once.
    a.blink = !fresh && (hud.indicator_left || hud.indicator_right) ? std::fmod(a.blink + dt * kBlink, 1.0f) : 0.0f;
    const bool lit = a.blink < 0.5f;
    a.left = motion::ramp(fresh ? 0.0f : a.left, lit && hud.indicator_left, kBlinkTurn, dt);
    a.right = motion::ramp(fresh ? 0.0f : a.right, lit && hud.indicator_right, kBlinkTurn, dt);
}

} // namespace

Place place(const Config& config, float aside) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float radius = kRadius * theme::hud_scale(screen.y, config.hud.scale), size = radius * 2.0f;
    const float x = std::min(screen.x * config.hud.x, screen.x - size) - aside * screen.y / 1080.0f;
    const float below = usual_place(config.hud) ? (kMessageHeight + kCornerGap) * screen.y / 1080.0f : 0.0f;
    return {std::max(0.0f, x) + radius,
        std::max(0.0f, std::min(screen.y * config.hud.y, screen.y - below - size)) + radius, radius};
}

void update(const mod::HudState& current, const Config& config, Animation& a, float dt) {
    const float aside = room_for(current.corner, config, a);
    a.aside = motion::approach(a.aside, aside, 20.0f, dt);
    if (std::fabs(aside - a.aside) < 0.25f) a.aside = aside;
    if (current.visible) {
        const bool fresh = a.shown <= 0.0f;
        update_look(current, config, a, dt);
        const float rpm = std::clamp(current.rpm, 0.0f, 1.0f);
        const bool idle = current.stalled || !current.drivetrain_mapped;
        const bool braked = current.handbrake == mod::HandbrakeLamp::On;
        if (fresh) { // as it is, without moving there
            a.rpm = rpm;
            a.needle.put(rpm);
            a.marker = {};
            a.light = a.warmth = a.pulse = a.shifting = 0.0f;
            a.power = idle ? kIdle : 1.0f;
            a.stalled = current.stalled ? 1.0f : 0.0f;
            a.handbrake = braked ? 1.0f : 0.0f;
            a.gear_before = current.gear;
            a.gear_turn = 1.0f;
        } else if (current.gear != a.last.gear) {
            a.gear_before = a.last.gear;
            a.gear_turn = 0.0f;
        }
        a.rpm = motion::approach(a.rpm, rpm, 28.0f, dt);
        a.needle.update(rpm, 34.0f, 0.62f, dt);
        // Whether they match is judged by the real revs.
        a.marker.update(current.match_rpm, std::fabs(current.rpm - current.match_rpm) < trans::kCleanMatch, dt);
        a.gear_turn = motion::ramp(a.gear_turn, true, kGearTurn, dt);
        a.power = motion::approach(a.power, idle ? kIdle : 1.0f, 14.0f, dt);
        a.stalled = motion::ramp(a.stalled, current.stalled, kStatusTurn, dt);
        a.handbrake = motion::ramp(a.handbrake, braked, kStatusTurn, dt);
        const float shift_at = std::clamp(current.redline, 0.0f, 1.0f);
        const float near_shift = current.gear > 0 ? std::clamp((rpm - shift_at + kWarmUp) / kWarmUp, 0.0f, 1.0f) * 0.6f : 0.0f;
        a.warmth = motion::approach(a.warmth, current.shift_light ? 1.0f : idle ? 0.0f : near_shift, 22.0f, dt);
        a.shifting = motion::ramp(a.shifting, current.shift_light, 0.08f, dt);
        // Starts at its brightest, and ends there too: a beat is always finished.
        if (current.shift_light || a.pulse > 0.0f) a.pulse += dt * kPulse;
        if (a.pulse >= 1.0f) a.pulse = current.shift_light ? std::fmod(a.pulse, 1.0f) : 0.0f;
        update_match(current, a, dt);
        update_indicators(current, a, fresh, dt);
        a.last = current;
    }
    // Gone at once when a menu opens, back a little slower.
    a.shown = motion::ramp(a.shown, current.visible, current.visible ? 0.25f : 0.1f, dt);
}

bool paint(const Config& config, const Animation& a) {
    if (a.shown <= 0.0f) return false;
    const auto& hud = a.last;
    const auto where = place(config, a.aside);
    auto* draw = ImGui::GetForegroundDrawList();

    Frame f;
    f.draw = draw;
    f.c = {where.x, where.y};
    f.s = where.radius / kRadius;
    f.rpm = a.rpm;
    f.needle = a.needle.at;
    f.redline = std::clamp(hud.redline, 0.0f, 1.0f);
    f.max_rpm = a.max_rpm;
    f.power = a.power;
    f.shift = a.shifting;
    f.warmth = a.warmth * (0.72f + 0.28f * std::cos(a.pulse * 6.2831853f));
    f.live = mix(theme::kWhite, theme::kRed, f.warmth);
    f.engagement = hud.engagement;
    f.marker = {std::clamp(a.marker.place.at, 0.0f, 1.0f), a.marker.shown, a.marker.filled};
    f.match = {a.match_color, a.light, hud.match == mod::Match::Perfect && hud.match_age < kRipple ? hud.match_age / kRipple : -1.0f};
    f.gear = trans::gear_label(hud.gear);
    f.gear_before = trans::gear_label(a.gear_before);
    f.gear_turn = a.gear_turn;
    f.gear_way = hud.gear >= a.gear_before ? 1.0f : -1.0f;
    char speed[32];
    std::snprintf(speed, sizeof(speed), "%.0f", hud.speed * (config.hud.mph ? 2.236936f : 3.6f));
    f.speed = speed;
    f.unit = config.hud.mph ? "mph" : "km/h";
    f.mapped = hud.drivetrain_mapped;
    f.stalled = a.stalled;
    f.lamp = hud.handbrake != mod::HandbrakeLamp::None;
    f.handbrake = a.handbrake;
    f.left = a.left;
    f.right = a.right;

    const auto part = [&](float alpha, const auto& draw_it) {
        const int first = draw->VtxBuffer.Size;
        draw_it();
        if (alpha < 1.0f)
            for (int i = first; i < draw->VtxBuffer.Size; ++i) draw->VtxBuffer[i].col = fade(draw->VtxBuffer[i].col, alpha);
    };
    const float turn = motion::smooth(a.look_turn);
    if (turn < 1.0f) part(a.shown * (1.0f - turn), [&] { draw_look(a.look_before, f); });
    part(a.shown * turn, [&] { draw_look(a.look, f); });
    const float top = top_of(a.look_before) + (top_of(a.look) - top_of(a.look_before)) * turn;
    part(a.shown, [&] { draw_notice(draw, hud, f.c, f.s, top); });
    return true;
}

bool draw(const mod::HudState& hud, const Config& config, Animation& animation) {
    update(hud, config, animation, ImGui::GetIO().DeltaTime);
    return paint(config, animation);
}

} // namespace gauge
