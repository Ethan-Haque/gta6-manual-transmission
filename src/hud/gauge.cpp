#include "hud/gauge.hpp"

#include "hud/theme.hpp"
#include "trans/downshift.hpp"
#include "trans/gearbox.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gauge {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kStart = 150.0f * kPi / 180.0f; // lower left, clockwise
constexpr float kSweep = 240.0f * kPi / 180.0f;
constexpr float kRadius = 112.0f;
constexpr float kRim = 101.0f;       // centre line of the RPM arc
constexpr float kRimWidth = 8.0f;
constexpr float kClutchRadius = 57.0f;
constexpr float kMatchHold = 0.3f, kMatchFade = 0.6f; // seconds the dial stays lit
constexpr float kGlow = 26.0f;                      // how far the light reaches past the dial
constexpr float kNoticeSeconds = 2.0f;

// The game's D-pad menus and the phone's buttons, measured from the bottom right corner, for a screen 1080 high.
struct Corner { float width, height; };
constexpr float kCornerGap = 14.0f; // between the menu and the dial

Corner corner_of(mod::CornerMenu menu) {
    switch (menu) {
    case mod::CornerMenu::Car: return {463.0f, 390.0f};
    case mod::CornerMenu::People: return {168.0f, 175.0f};
    case mod::CornerMenu::Couple: return {212.0f, 225.0f};
    case mod::CornerMenu::View: return {230.0f, 165.0f};
    case mod::CornerMenu::Phone: return {190.0f, 165.0f};
    case mod::CornerMenu::None: break;
    }
    return {};
}

float angle(float fraction) { return kStart + kSweep * std::clamp(fraction, 0.0f, 1.0f); }

ImVec2 polar(ImVec2 c, float radius, float a) { return {c.x + std::cos(a) * radius, c.y + std::sin(a) * radius}; }

ImU32 fade(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(static_cast<float>(color >> IM_COL32_A_SHIFT) * std::clamp(alpha, 0.0f, 1.0f));
    return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

void arc(ImDrawList* draw, ImVec2 c, float radius, float from, float to, ImU32 color, float width) {
    if (to - from < 0.002f) return;
    draw->PathArcTo(c, radius, angle(from), angle(to), 64);
    draw->PathStroke(color, 0, width);
}

// Centres on the visible digits, not the line box, so numbers sit exactly in the middle.
void text_centred(ImDrawList* draw, ImFont* font, ImVec2 c, ImU32 color, const char* text) {
    const float size = font->FontSize;
    const float width = font->CalcTextSizeA(size, 10000.0f, 0.0f, text).x;
    float top = 0.0f, bottom = size;
    if (const auto* glyph = font->FindGlyph('0')) { top = glyph->Y0; bottom = glyph->Y1; }
    draw->AddText(font, size, {std::round(c.x - width * 0.5f), std::round(c.y - (top + bottom) * 0.5f)}, color, text);
}

void draw_scale(ImDrawList* draw, ImVec2 c, float s, float max_rpm, float redline, float alpha) {
    const bool numbered = max_rpm >= 1000.0f;
    // Without the engine's real maximum the dial is split in tenths and carries no numbers.
    const float step = !numbered ? 0.1f : (max_rpm > 10000.0f ? 2000.0f : 1000.0f) / max_rpm;
    for (int i = 0; static_cast<float>(i) * step * 0.5f <= 1.001f; ++i) {
        const float at = static_cast<float>(i) * step * 0.5f;
        const bool major = i % 2 == 0;
        const ImU32 color = fade(at >= redline - 0.001f ? theme::kRed : theme::kWhite, alpha * (major ? 0.95f : 0.45f));
        const float a = angle(at);
        draw->AddLine(polar(c, 93.0f * s, a), polar(c, (major ? 84.0f : 88.0f) * s, a), color, (major ? 2.0f : 1.3f) * s);
        if (major && numbered) {
            char text[8];
            std::snprintf(text, sizeof(text), "%d", static_cast<int>(std::lround(at * max_rpm / 1000.0f)));
            text_centred(draw, theme::fonts().label, polar(c, 73.0f * s, a), color, text);
        }
    }
}

void draw_notice(ImDrawList* draw, const mod::HudState& hud, ImVec2 c, float s, ImVec2 screen) {
    if (hud.message.empty() || hud.message_age >= kNoticeSeconds) return;
    const float alpha = std::min(1.0f, (kNoticeSeconds - hud.message_age) / 0.5f); // hold, then fade
    ImFont* font = theme::fonts().notice;
    const ImVec2 text = font->CalcTextSizeA(font->FontSize, 10000.0f, 0.0f, hud.message.c_str());
    const ImVec2 half{text.x * 0.5f + 16.0f * s, text.y * 0.5f + 7.0f * s};
    const float x = std::max(half.x + 8.0f * s, std::min(c.x, screen.x - half.x - 8.0f * s));
    float y = c.y - (kRadius + 14.0f) * s - half.y;
    if (y - half.y < 0.0f) y = c.y + (kRadius + 14.0f) * s + half.y; // dial at the top of the screen
    draw->AddRectFilled({x - half.x, y - half.y}, {x + half.x, y + half.y}, fade(IM_COL32(12, 13, 15, 215), alpha), half.y);
    draw->AddText(font, font->FontSize, {std::round(x - text.x * 0.5f), std::round(y - text.y * 0.5f)},
        fade(theme::kWhite, alpha), hud.message.c_str());
}

// As the lamp in a real car, in the gap of the scale.
void draw_handbrake(ImDrawList* draw, mod::HandbrakeLamp lamp, ImVec2 c, float s) {
    if (lamp == mod::HandbrakeLamp::None) return;
    const bool on = lamp == mod::HandbrakeLamp::On;
    if (on) draw->AddCircleFilled(c, 11.0f * s, theme::kRed, 32);
    else draw->AddCircle(c, 10.0f * s, fade(theme::kGrey, 0.45f), 32, 1.5f * s);
    text_centred(draw, theme::fonts().label, c, on ? theme::kWhite : fade(theme::kGrey, 0.45f), "P");
}

// Lights up the whole dial after a shift, so that it is noticed with the eyes on the road.
void draw_match(ImDrawList* draw, const mod::HudState& hud, ImVec2 c, float s) {
    const float light = std::clamp((kMatchHold + kMatchFade - hud.match_age) / kMatchFade, 0.0f, 1.0f);
    if (hud.match == mod::Match::None || light <= 0.0f) return;
    const ImU32 color = hud.match == mod::Match::RevsLow ? theme::kRevsLow
        : hud.match == mod::Match::RevsHigh ? theme::kRevsHigh : theme::kMatched;
    const float strength = light * (hud.match == mod::Match::Good ? 0.55f : 1.0f); // a perfect one shines brighter
    constexpr int kRings = 23;
    for (int i = 0; i < kRings; ++i) {
        const float out = (static_cast<float>(i) + 0.5f) / kRings;
        draw->AddCircle(c, (kRadius + kGlow * out) * s, fade(color, strength * 0.32f * (1.0f - out) * (1.0f - out)), 96,
            kGlow / kRings * s + 1.0f);
    }
    draw->AddCircleFilled(c, kRadius * s, fade(color, strength * 0.14f), 96);
    draw->AddCircle(c, kRadius * s, fade(color, strength * 0.75f), 96, 3.0f * s);
}

// How far the gauge has to move left for the menu, 0 if it is not in its way.
float room_for(mod::CornerMenu menu, const Config& config) {
    if (menu == mod::CornerMenu::None) return 0.0f;
    const auto corner = corner_of(menu);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const auto at = place(config);
    const float unit = screen.y / 1080.0f, reach = at.radius + kCornerGap * unit;
    if (at.y + reach <= screen.y - corner.height * unit) return 0.0f;
    return std::max(0.0f, at.x + reach - (screen.x - corner.width * unit)) / unit;
}

} // namespace

Place place(const Config& config, float aside) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float radius = kRadius * theme::hud_scale(screen.y, config.hud.scale), size = radius * 2.0f;
    const float x = std::min(screen.x * config.hud.x, screen.x - size) - aside * screen.y / 1080.0f;
    return {std::max(0.0f, x) + radius,
        std::max(0.0f, std::min(screen.y * config.hud.y, screen.y - size)) + radius, radius};
}

bool draw(const mod::HudState& current, const Config& config, Animation& animation) {
    const auto& io = ImGui::GetIO();
    const float aside = room_for(current.corner, config);
    animation.aside += (aside - animation.aside) * (1.0f - std::exp(-io.DeltaTime * 20.0f));
    if (std::fabs(aside - animation.aside) < 0.25f) animation.aside = aside;
    // Gone at once when a menu opens, back a little slower.
    animation.shown = std::clamp(animation.shown + (current.visible ? io.DeltaTime / 0.25f : -io.DeltaTime / 0.1f), 0.0f, 1.0f);
    if (current.visible) animation.last = current;
    else if (animation.shown <= 0.0f) { animation.rpm = -1.0f; return false; }
    const auto& hud = animation.last;
    const ImVec2 screen = io.DisplaySize;
    const float s = theme::hud_scale(screen.y, config.hud.scale);
    const auto at_screen = place(config, animation.aside);
    const ImVec2 c{at_screen.x, at_screen.y};
    auto* draw = ImGui::GetForegroundDrawList();
    const int first_vertex = draw->VtxBuffer.Size;
    const auto& fonts = theme::fonts();

    const float target = std::clamp(hud.rpm, 0.0f, 1.0f);
    if (animation.rpm < 0.0f) animation.rpm = target;
    animation.rpm += (target - animation.rpm) * (1.0f - std::exp(-io.DeltaTime * 28.0f));

    const bool idle = hud.stalled || !hud.drivetrain_mapped;
    const float alpha = idle ? 0.45f : 1.0f;
    const float redline = std::clamp(config.gearbox.shift_light_rpm, 0.0f, 1.0f);
    const bool flash = hud.shift_light && std::fmod(ImGui::GetTime(), 0.2) < 0.1;
    const ImU32 live = flash ? theme::kRed : theme::kWhite;

    // Glass, with a soft edge.
    for (int i = 1; i <= 5; ++i) draw->AddCircleFilled(c, (kRadius + static_cast<float>(i)) * s, IM_COL32(0, 0, 0, 12), 96);
    draw->AddCircleFilled(c, kRadius * s, theme::kGlass, 96);
    draw_match(draw, hud, c, s);

    // RPM.
    arc(draw, c, kRim * s, 0.0f, redline, fade(theme::kWhite, 0.16f), kRimWidth * s);
    arc(draw, c, kRim * s, redline, 1.0f, fade(theme::kRed, 0.55f * alpha), kRimWidth * s);
    arc(draw, c, kRim * s, 0.0f, animation.rpm, fade(live, alpha), kRimWidth * s);
    draw_scale(draw, c, s, hud.max_rpm, redline, alpha);

    // Clutch: a full arc is engaged, none is fully pressed.
    arc(draw, c, kClutchRadius * s, 0.0f, 1.0f, fade(theme::kWhite, 0.10f), 2.5f * s);
    arc(draw, c, kClutchRadius * s, 0.0f, hud.engagement, fade(theme::kGrey, 0.8f * alpha), 2.5f * s);

    // Rev-match target: bring the arc to this mark, then release the clutch.
    if (hud.match_rpm >= 0.0f) {
        const ImVec2 at = polar(c, kRim * s, angle(hud.match_rpm));
        const bool matched = std::fabs(hud.rpm - hud.match_rpm) < trans::kCleanMatch;
        draw->AddCircleFilled(at, 10.0f * s, IM_COL32(12, 13, 15, 255), 32);
        if (matched) draw->AddCircleFilled(at, 7.5f * s, theme::kWhite, 32);
        else draw->AddCircle(at, 6.5f * s, theme::kWhite, 32, 2.2f * s);
    }

    text_centred(draw, fonts.gear, {c.x, c.y - 8.0f * s}, fade(live, alpha), trans::gear_label(hud.gear));

    char text[32];
    std::snprintf(text, sizeof(text), "%.0f", hud.speed * (config.hud.mph ? 2.236936f : 3.6f));
    text_centred(draw, fonts.speed, {c.x, c.y + 51.0f * s}, theme::kWhite, text);
    const ImVec2 status{c.x, c.y + 75.0f * s};
    if (!hud.drivetrain_mapped) text_centred(draw, fonts.label, status, theme::kWhite, "NOT SET UP");
    else if (hud.stalled) text_centred(draw, fonts.label, status, theme::kRed, "STALLED");
    else text_centred(draw, fonts.label, status, theme::kGrey, config.hud.mph ? "mph" : "km/h");

    draw_handbrake(draw, hud.handbrake, {c.x, c.y + 97.0f * s}, s);
    draw_notice(draw, hud, c, s, screen);

    if (animation.shown < 1.0f)
        for (int i = first_vertex; i < draw->VtxBuffer.Size; ++i) draw->VtxBuffer[i].col = fade(draw->VtxBuffer[i].col, animation.shown);
    return true;
}

} // namespace gauge
