#include "hud/gauge_looks.hpp"

#include "hud/motion.hpp"
#include "hud/theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace gauge {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kStart = 150.0f * kPi / 180.0f; // lower left, clockwise
constexpr float kSweep = 240.0f * kPi / 180.0f;
constexpr float kGlow = 26.0f; // how far the light reaches past the gauge
constexpr ImU32 kInk = IM_COL32(12, 13, 15, 255);

float angle(float fraction) { return kStart + kSweep * std::clamp(fraction, 0.0f, 1.0f); }

ImVec2 polar(ImVec2 c, float radius, float a) { return {c.x + std::cos(a) * radius, c.y + std::sin(a) * radius}; }

ImVec2 at(const Frame& f, float x, float y) { return {f.c.x + x * f.s, f.c.y + y * f.s}; }

void arc(const Frame& f, float radius, float from, float to, ImU32 color, float width) {
    if (to - from < 0.002f) return;
    f.draw->PathArcTo(f.c, radius * f.s, angle(from), angle(to), 64);
    f.draw->PathStroke(color, 0, width * f.s);
}

// Centres on the visible digits, not the line box, so numbers sit exactly in the middle.
void text_centred(const Frame& f, ImFont* font, ImVec2 c, ImU32 color, const char* text, float size = 0.0f, bool shadow = false) {
    if (size <= 0.0f) size = font->FontSize;
    const float width = font->CalcTextSizeA(size, 10000.0f, 0.0f, text).x;
    float top = 0.0f, bottom = size;
    if (const auto* glyph = font->FindGlyph('0')) {
        top = glyph->Y0 * size / font->FontSize;
        bottom = glyph->Y1 * size / font->FontSize;
    }
    const ImVec2 from{std::round(c.x - width * 0.5f), std::round(c.y - (top + bottom) * 0.5f)};
    if (shadow) {
        const float alpha = static_cast<float>(color >> IM_COL32_A_SHIFT) / 255.0f;
        for (const float out : {1.2f, 2.4f, 3.8f})
            for (int i = 0; i < 8; ++i) {
                const auto p = polar(from, out * f.s, static_cast<float>(i) * kPi / 4.0f);
                f.draw->AddText(font, size, p, fade(IM_COL32(0, 0, 0, 46), alpha), text);
            }
    }
    f.draw->AddText(font, size, from, color, text);
}

// The old gear leaves in the direction of the shift, and the new one follows it.
void draw_gear(const Frame& f, ImVec2 c, ImU32 color, float size = 1.0f, bool shadow = false) {
    ImFont* font = theme::fonts().gear;
    const float pixels = size == 1.0f ? 0.0f : font->FontSize * size;
    const float t = motion::smooth(f.gear_turn), way = f.gear_way * 13.0f * size * f.s;
    if (t < 1.0f) text_centred(f, font, {c.x, c.y - way * t}, fade(color, 1.0f - t), f.gear_before, pixels, shadow);
    text_centred(f, font, {c.x, c.y + way * (1.0f - t)}, fade(color, t), f.gear, pixels, shadow);
}

void draw_status(const Frame& f, ImVec2 c, ImU32 color, bool plate = false, ImU32 strong = theme::kWhite) {
    ImFont* font = theme::fonts().label;
    if (plate) {
        const char* text = !f.mapped ? "NOT SET UP" : f.stalled < 0.5f ? f.unit : "STALLED";
        const float half = font->CalcTextSizeA(font->FontSize, 10000.0f, 0.0f, text).x * 0.5f + 7.0f * f.s;
        f.draw->AddRectFilled({c.x - half, c.y - 9.0f * f.s}, {c.x + half, c.y + 9.0f * f.s}, IM_COL32(12, 13, 15, 165), 9.0f * f.s);
    }
    if (!f.mapped) {
        text_centred(f, font, c, strong, "NOT SET UP");
        return;
    }
    if (f.stalled < 0.5f) text_centred(f, font, c, fade(color, 1.0f - 2.0f * f.stalled), f.unit);
    else text_centred(f, font, c, fade(theme::kRed, 2.0f * f.stalled - 1.0f), "STALLED");
}

// As the lamp in a real car.
void draw_handbrake(const Frame& f, ImVec2 c, ImU32 unlit = theme::kGrey) {
    if (!f.lamp) return;
    const ImU32 off = fade(unlit, 0.45f);
    f.draw->AddCircle(c, 10.0f * f.s, fade(off, 1.0f - f.handbrake), 32, 1.5f * f.s);
    f.draw->AddCircleFilled(c, 11.0f * f.s, fade(theme::kRed, f.handbrake), 32);
    text_centred(f, theme::fonts().label, c, mix(off, theme::kWhite, f.handbrake), "P");
}

// Green arrows, as far from the middle on both sides.
void draw_indicators(const Frame& f, float x, float y, ImU32 unlit = theme::kGrey) {
    constexpr ImU32 kGreen = IM_COL32(48, 208, 88, 255);
    for (const float way : {-1.0f, 1.0f}) {
        const float lit = way < 0.0f ? f.left : f.right;
        const auto point = [&](float along, float up) { return at(f, way * (x + along), y + up); };
        ImVec2 outline[]{point(8.0f, 0.0f), point(0.0f, -7.5f), point(0.0f, -3.2f), point(-7.0f, -3.2f),
            point(-7.0f, 3.2f), point(0.0f, 3.2f), point(0.0f, 7.5f)};
        if (way > 0.0f) std::reverse(outline, outline + 7); // mirrored they would run the other way round, which ImGui cannot fill
        f.draw->AddPolyline(outline, 7, fade(unlit, 0.45f * (1.0f - lit)), ImDrawFlags_Closed, 1.3f * f.s);
        if (lit <= 0.0f) continue;
        const ImVec2 middle = point(0.0f, 0.0f);
        f.draw->AddCircleFilled(middle, 11.5f * f.s, fade(kGreen, 0.16f * lit), 32);
        f.draw->AddConcavePolyFilled(outline, 7, fade(kGreen, lit));
    }
}

float number_step(float max_rpm) { return (max_rpm > 10000.0f ? 2000.0f : 1000.0f) / max_rpm; }

struct Scale {
    ImU32 color;
    ImFont* font;
    float outside, major, minor; // where the ticks start, and their lengths
    float numbers;               // radius
    float width{2.0f};           // of the long ticks
    float step{};                // rpm between numbers, 0 for the usual
    float unit{1000.0f};         // rpm for each 1 on the dial
    int parts{2};                // ticks to the next number
};

void draw_scale(const Frame& f, const Scale& scale) {
    const bool numbered = f.max_rpm >= 1000.0f;
    // Without the engine's real maximum the dial is split in tenths and carries no numbers.
    const float step = !numbered ? 0.1f : scale.step > 0.0f ? scale.step / f.max_rpm : number_step(f.max_rpm);
    const int parts = numbered ? scale.parts : 2;
    for (int i = 0; static_cast<float>(i) * step <= 1.001f * static_cast<float>(parts); ++i) {
        const float revs = static_cast<float>(i) * step / static_cast<float>(parts);
        const bool major = i % parts == 0;
        const ImU32 tick = fade(revs >= f.redline - 0.001f ? theme::kRed : scale.color, f.power * (major ? 0.95f : 0.45f));
        const float a = angle(revs);
        f.draw->AddLine(polar(f.c, scale.outside * f.s, a), polar(f.c, (scale.outside - (major ? scale.major : scale.minor)) * f.s, a), tick,
            (major ? scale.width : scale.width * 0.65f) * f.s);
        if (major && numbered) {
            char text[8];
            std::snprintf(text, sizeof(text), "%d", static_cast<int>(std::lround(revs * f.max_rpm / scale.unit)));
            text_centred(f, scale.font, polar(f.c, scale.numbers * f.s, a), tick, text);
        }
    }
}

void draw_face(const Frame& f, ImU32 face) {
    for (int i = 1; i <= 5; ++i) f.draw->AddCircleFilled(f.c, (kRadius + static_cast<float>(i)) * f.s, IM_COL32(0, 0, 0, 14), 96);
    f.draw->AddCircleFilled(f.c, kRadius * f.s, face, 96);
}

void draw_bezel(const Frame& f, ImU32 color, float width) {
    f.draw->AddCircle(f.c, (kRadius - width * 0.5f) * f.s, color, 96, width * f.s);
    f.draw->AddCircle(f.c, (kRadius - width - 0.7f) * f.s, IM_COL32(0, 0, 0, 120), 96, 1.4f * f.s);
}

struct Needle {
    ImU32 color;
    float from, to;     // radius of both ends; the first is negative behind the hub
    float base, tip;    // half the width there
};

void draw_needle(const Frame& f, const Needle& n) {
    // A little past both ends of the scale it is stopped.
    const float a = kStart + kSweep * std::clamp(f.needle, -0.01f, 1.02f);
    const ImVec2 along{std::cos(a), std::sin(a)};
    const auto shape = [&](ImVec2 c, ImU32 color, float wider) {
        const auto point = [&](float out, float side) {
            return ImVec2{c.x + (along.x * out - along.y * side) * f.s, c.y + (along.y * out + along.x * side) * f.s};
        };
        const float base = n.base + wider, tip = n.tip + wider;
        const ImVec2 points[]{point(n.from, -base), point(n.to, -tip), point(n.to, tip), point(n.from, base)};
        f.draw->AddConvexPolyFilled(points, 4, color);
    };
    shape(at(f, 1.5f, 2.5f), IM_COL32(0, 0, 0, 90), 0.4f);
    shape(f.c, fade(n.color, 0.55f + 0.45f * f.power), 0.0f);
}

void draw_hub(const Frame& f, float radius, ImU32 color, ImU32 rim) {
    f.draw->AddCircleFilled(f.c, radius * f.s, color, 48);
    f.draw->AddCircle(f.c, radius * f.s, rim, 48, 1.3f * f.s);
}

// A full arc is engaged, none is fully pressed.
void draw_clutch(const Frame& f, float radius, ImU32 color, float width = 2.5f) {
    arc(f, radius, 0.0f, 1.0f, fade(color, 0.12f), width);
    arc(f, radius, 0.0f, f.engagement, fade(color, 0.7f * f.power), width);
}

// Gear and speed, under the hub of a needle.
void draw_below_hub(const Frame& f, ImU32 ink, ImU32 label) {
    draw_gear(f, at(f, 0.0f, 41.0f), fade(mix(ink, theme::kRed, f.warmth), f.power), 0.52f);
    text_centred(f, theme::fonts().speed, at(f, 0.0f, 75.0f), ink, f.speed);
    draw_status(f, at(f, 0.0f, 96.0f), label, false, ink);
}

// Lights up the whole gauge after a shift, so that it is noticed with the eyes on the road.
template <typename Outline> // (how far outside the gauge, colour, line width)
void draw_light(const Frame& f, Outline outline) {
    if (f.match.light > 0.0f) {
        constexpr int kRings = 23;
        for (int i = 0; i < kRings; ++i) {
            const float out = (static_cast<float>(i) + 0.5f) / kRings;
            outline(kGlow * out, fade(f.match.color, f.match.light * 0.32f * (1.0f - out) * (1.0f - out)), kGlow / kRings * f.s + 1.0f);
        }
        outline(0.0f, fade(f.match.color, f.match.light * 0.75f), 3.0f * f.s);
    }
    if (f.match.ripple >= 0.0f) {
        const float t = f.match.ripple;
        outline(kGlow * 1.3f * (1.0f - (1.0f - t) * (1.0f - t)), fade(f.match.color, 0.8f * (1.0f - t)), (2.5f - 1.5f * t) * f.s);
    }
}

void draw_round_light(const Frame& f, float radius, bool face) {
    if (face) f.draw->AddCircleFilled(f.c, radius * f.s, fade(f.match.color, f.match.light * 0.14f), 96);
    draw_light(f, [&](float out, ImU32 color, float width) { f.draw->AddCircle(f.c, (radius + out) * f.s, color, 96, width); });
}

// Bring the revs to this ring, then release the clutch.
void draw_ring(const Frame& f, ImVec2 c, float size) {
    const float grow = (0.6f + 0.4f * motion::smooth(f.marker.shown)) * size * f.s, alpha = f.marker.shown;
    if (alpha <= 0.0f) return;
    f.draw->AddCircleFilled(c, 10.0f * grow, fade(kInk, alpha), 32);
    f.draw->AddCircleFilled(c, 7.5f * grow, fade(theme::kWhite, alpha * f.marker.filled), 32);
    f.draw->AddCircle(c, 6.5f * grow, fade(theme::kWhite, alpha), 32, 2.2f * grow);
}

// Joins the revs to the ring: how far there is to go.
void draw_way(const Frame& f, float radius, float width, ImU32 color = theme::kWhite) {
    const float from = std::min(f.rpm, f.marker.at), to = std::max(f.rpm, f.marker.at);
    arc(f, radius, from, to, fade(color, 0.28f * f.marker.shown), width);
}

void modern(const Frame& f) {
    constexpr float kRim = 101.0f, kRimWidth = 8.0f, kClutch = 57.0f;
    const auto& fonts = theme::fonts();
    // Glass, with a soft edge.
    draw_face(f, theme::kGlass);
    draw_round_light(f, kRadius, true);

    arc(f, kRim, 0.0f, f.redline, fade(theme::kWhite, 0.16f), kRimWidth);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.55f * f.power), kRimWidth);
    arc(f, kRim, 0.0f, f.rpm, fade(f.live, f.power), kRimWidth);
    draw_way(f, kRim, kRimWidth);
    draw_scale(f, {theme::kWhite, fonts.label, 93.0f, 9.0f, 5.0f, 73.0f});

    draw_clutch(f, kClutch, theme::kGrey);
    draw_ring(f, polar(f.c, kRim * f.s, angle(f.marker.at)), 1.0f);

    draw_gear(f, at(f, 0.0f, -8.0f), fade(f.live, f.power));
    text_centred(f, fonts.speed, at(f, 0.0f, 51.0f), theme::kWhite, f.speed);
    draw_status(f, at(f, 0.0f, 75.0f), theme::kGrey);
    draw_handbrake(f, at(f, 0.0f, 97.0f));
    draw_indicators(f, 46.0f, 80.0f);
}

// Sports cars: a big tachometer around the gear, which the needle circles.
void sport(const Frame& f) {
    constexpr float kRim = 104.0f, kCentre = 43.0f;
    const auto& fonts = theme::fonts();
    draw_face(f, IM_COL32(10, 10, 12, 226));
    draw_bezel(f, IM_COL32(70, 73, 80, 235), 3.0f);
    draw_round_light(f, kRadius, true);
    arc(f, 100.0f, f.redline, 1.0f, fade(theme::kRed, 0.55f * f.power), 15.0f);
    draw_scale(f, {theme::kWhite, fonts.notice, 107.0f, 13.0f, 7.0f, 80.0f, 2.6f, 0.0f, 1000.0f, 4});
    draw_way(f, kRim, 4.0f);
    draw_needle(f, {theme::kRed, kCentre, 101.0f, 2.6f, 1.2f});
    draw_ring(f, polar(f.c, (kRim - 3.0f) * f.s, angle(f.marker.at)), 1.0f);

    draw_hub(f, kCentre, IM_COL32(20, 21, 24, 255), IM_COL32(92, 96, 104, 255));
    draw_clutch(f, kCentre - 4.5f, theme::kWhite);
    draw_gear(f, at(f, 0.0f, 0.0f), fade(f.live, f.power), 0.68f);
    text_centred(f, fonts.speed, at(f, 0.0f, 60.0f), theme::kWhite, f.speed);
    draw_status(f, at(f, 0.0f, 79.5f), theme::kGrey);
    draw_handbrake(f, at(f, 0.0f, 98.5f));
    draw_indicators(f, 46.0f, 80.0f);
}

// Muscle cars: dark figures on a light face, a chrome ring and a thick needle.
void muscle(const Frame& f) {
    constexpr float kRim = 101.0f;
    constexpr ImU32 kFigures = IM_COL32(26, 24, 22, 255), kLabel = IM_COL32(92, 86, 78, 255);
    draw_face(f, IM_COL32(233, 228, 214, 240));
    draw_round_light(f, kRadius, true);
    draw_bezel(f, IM_COL32(150, 154, 160, 255), 5.0f);
    f.draw->AddCircle(f.c, (kRadius - 1.6f) * f.s, IM_COL32(236, 238, 242, 255), 96, 1.4f * f.s);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.9f * f.power), 7.0f);
    draw_scale(f, {kFigures, theme::fonts().speed, 104.0f, 14.0f, 9.0f, 74.0f, 3.6f});
    draw_way(f, kRim, 4.0f, kFigures);
    draw_ring(f, polar(f.c, (kRim - 2.0f) * f.s, angle(f.marker.at)), 1.0f);
    draw_below_hub(f, kFigures, kLabel);
    draw_handbrake(f, at(f, 0.0f, -40.0f), kFigures);
    draw_indicators(f, 46.0f, 78.0f, kFigures);
    draw_clutch(f, 21.0f, kFigures);
    draw_needle(f, {IM_COL32(214, 40, 32, 255), -22.0f, 92.0f, 4.2f, 1.8f});
    draw_hub(f, 13.0f, IM_COL32(40, 40, 42, 255), IM_COL32(196, 198, 202, 255));
}

// Old sports cars.
void classic(const Frame& f) {
    constexpr float kRim = 103.0f;
    draw_face(f, IM_COL32(20, 18, 16, 226));
    draw_bezel(f, IM_COL32(176, 170, 158, 170), 2.0f);
    draw_round_light(f, kRadius, true);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.8f * f.power), 5.0f);
    draw_scale(f, {theme::kCream, theme::fonts().notice, 105.0f, 14.0f, 8.0f, 77.0f});
    draw_way(f, kRim, 3.0f);
    draw_ring(f, polar(f.c, (kRim - 3.0f) * f.s, angle(f.marker.at)), 1.0f);
    draw_handbrake(f, at(f, 0.0f, -42.0f));
    draw_indicators(f, 46.0f, 78.0f);
    draw_below_hub(f, theme::kCream, theme::kGrey);
    draw_clutch(f, 21.0f, theme::kCream);
    draw_needle(f, {theme::kNeedle, -20.0f, 93.0f, 3.2f, 0.9f});
    draw_hub(f, 12.0f, IM_COL32(34, 31, 28, 255), IM_COL32(120, 114, 104, 255));
}

constexpr float kHousing = 105.0f; // half of its sides

// Box sedans of the eighties: a square housing, an orange needle, and the speed on the drums of an odometer.
void eighties(const Frame& f) {
    constexpr float kRim = 95.0f, kDrum = 17.0f;
    constexpr ImU32 kFigures = IM_COL32(236, 234, 226, 255);
    const auto& fonts = theme::fonts();
    const auto box = [&](float out, ImU32 color, float line) { // 0: filled
        const ImVec2 from = at(f, -kHousing - out, -kHousing - out), to = at(f, kHousing + out, kHousing + out);
        const float round = (13.0f + out) * f.s;
        if (line > 0.0f) f.draw->AddRect(from, to, color, round, 0, line);
        else f.draw->AddRectFilled(from, to, color, round);
    };
    for (int i = 1; i <= 5; ++i) box(static_cast<float>(i), IM_COL32(0, 0, 0, 14), 0.0f);
    box(0.0f, IM_COL32(17, 17, 18, 236), 0.0f);
    box(-1.2f, IM_COL32(150, 152, 155, 255), 2.2f * f.s);
    box(0.0f, fade(f.match.color, f.match.light * 0.14f), 0.0f);
    draw_light(f, box);

    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.9f * f.power), 6.0f);
    draw_scale(f, {kFigures, fonts.notice, 98.0f, 14.0f, 8.0f, 71.0f, 3.0f});
    draw_way(f, kRim, 4.0f);
    draw_ring(f, polar(f.c, (kRim - 2.0f) * f.s, angle(f.marker.at)), 1.0f);

    draw_gear(f, at(f, 0.0f, 36.0f), fade(mix(kFigures, theme::kRed, f.warmth), f.power), 0.5f);
    const int digits = static_cast<int>(std::strlen(f.speed)), drums = std::max(3, digits);
    for (int i = 0; i < drums; ++i) {
        const float x = (static_cast<float>(i) - static_cast<float>(drums - 1) * 0.5f) * (kDrum + 1.5f);
        const ImVec2 from = at(f, x - kDrum * 0.5f, 55.0f), to = at(f, x + kDrum * 0.5f, 80.0f), middle = at(f, x, 67.5f);
        // Darker at the top and bottom, where the drum turns away.
        constexpr ImU32 kEdge = IM_COL32(8, 8, 9, 255), kFront = IM_COL32(52, 52, 55, 255);
        f.draw->AddRectFilledMultiColor(from, {to.x, middle.y}, kEdge, kEdge, kFront, kFront);
        f.draw->AddRectFilledMultiColor({from.x, middle.y}, to, kFront, kFront, kEdge, kEdge);
        const int at_digit = i - (drums - digits);
        const char text[2]{at_digit < 0 ? '0' : f.speed[at_digit], 0};
        text_centred(f, fonts.speed, middle, fade(kFigures, at_digit < 0 ? 0.22f : 1.0f), text, fonts.speed->FontSize * 0.84f);
    }
    draw_status(f, at(f, 0.0f, 90.0f), theme::kGrey);
    draw_handbrake(f, at(f, 83.0f, 83.0f));
    draw_indicators(f, 85.0f, -86.0f);
    draw_clutch(f, 20.0f, kFigures);
    draw_needle(f, {IM_COL32(255, 112, 32, 255), -15.0f, 88.0f, 3.0f, 1.8f});
    draw_hub(f, 12.0f, IM_COL32(30, 30, 32, 255), IM_COL32(92, 93, 96, 255));
}

// Everyday cars of the nineties and after: plain and round, with the teal digits of that time's displays.
void nineties(const Frame& f) {
    constexpr float kRim = 86.0f;
    constexpr ImU32 kFigures = IM_COL32(232, 238, 236, 255), kTeal = IM_COL32(104, 236, 214, 255);
    const auto& fonts = theme::fonts();
    draw_face(f, IM_COL32(24, 26, 29, 234));
    draw_bezel(f, IM_COL32(12, 12, 13, 255), 5.0f);
    draw_round_light(f, kRadius, true);
    // The figures are outside the ticks.
    arc(f, kRim - 4.0f, 0.0f, 1.0f, fade(kFigures, 0.55f * f.power), 1.4f);
    arc(f, kRim - 4.0f, f.redline, 1.0f, fade(theme::kRed, 0.95f * f.power), 6.0f);
    draw_scale(f, {kFigures, fonts.notice, kRim - 4.0f, 10.0f, 6.0f, 95.0f, 2.4f});
    draw_way(f, kRim - 4.0f, 4.0f);
    draw_ring(f, polar(f.c, (kRim - 4.0f) * f.s, angle(f.marker.at)), 1.0f);

    f.draw->AddRectFilled(at(f, -47.0f, 34.0f), at(f, 47.0f, 72.0f), IM_COL32(5, 9, 10, 255), 4.0f * f.s);
    f.draw->AddRect(at(f, -47.0f, 34.0f), at(f, 47.0f, 72.0f), IM_COL32(64, 68, 72, 255), 4.0f * f.s, 0, 1.2f * f.s);
    draw_gear(f, at(f, -28.0f, 53.0f), fade(mix(kTeal, theme::kRed, f.warmth), f.power), 0.44f);
    f.draw->AddLine(at(f, -11.0f, 40.0f), at(f, -11.0f, 66.0f), fade(kTeal, 0.25f), 1.0f * f.s);
    text_centred(f, fonts.speed, at(f, 18.0f, 53.0f), fade(kTeal, 0.5f + 0.5f * f.power), f.speed);
    draw_status(f, at(f, 0.0f, 81.0f), theme::kGrey);
    draw_handbrake(f, at(f, 0.0f, 98.0f));
    draw_indicators(f, 47.0f, 86.0f);
    draw_needle(f, {IM_COL32(255, 84, 44, 255), 8.0f, 78.0f, 3.0f, 1.3f});
    draw_hub(f, 16.0f, IM_COL32(12, 12, 13, 255), IM_COL32(58, 60, 64, 255));
    draw_clutch(f, 21.0f, kFigures);
}

// SUVs and off-road cars: graphite and silver, with thick ticks and a short blade that runs along them.
void offroad(const Frame& f) {
    constexpr float kRim = 98.0f;
    constexpr ImU32 kSilver = IM_COL32(168, 173, 180, 255);
    const auto& fonts = theme::fonts();
    draw_face(f, IM_COL32(27, 29, 33, 232));
    f.draw->AddCircleFilled(f.c, 60.0f * f.s, IM_COL32(15, 16, 19, 235), 96); // a deeper middle for the gear
    draw_bezel(f, kSilver, 3.5f);
    draw_round_light(f, kRadius, true);
    arc(f, kRim, 0.0f, f.redline, fade(theme::kWhite, 0.10f), 12.0f);
    arc(f, kRim, 0.0f, f.rpm, fade(mix(theme::kWhite, theme::kRed, f.warmth), 0.30f * f.power), 12.0f);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.70f * f.power), 12.0f);
    draw_scale(f, {theme::kWhite, fonts.speed, 104.0f, 12.0f, 6.0f, 76.0f, 5.0f});
    draw_way(f, kRim, 4.0f);
    draw_needle(f, {f.live, 62.0f, 104.0f, 3.4f, 2.2f});
    draw_ring(f, polar(f.c, kRim * f.s, angle(f.marker.at)), 1.0f);
    draw_clutch(f, 59.0f, kSilver, 2.5f);
    draw_gear(f, at(f, 0.0f, -11.0f), fade(f.live, f.power), 0.85f);
    text_centred(f, fonts.speed, at(f, 0.0f, 37.0f), theme::kWhite, f.speed);
    draw_status(f, at(f, 0.0f, 70.0f), theme::kGrey);
    draw_handbrake(f, at(f, 0.0f, 92.0f));
    draw_indicators(f, 46.0f, 80.0f);
}

// Trucks and tractors: hundreds of revs, with the range a diesel likes in green.
void truck(const Frame& f) {
    constexpr float kRim = 103.0f;
    constexpr ImU32 kFigures = IM_COL32(222, 230, 238, 255);
    const auto& fonts = theme::fonts();
    draw_face(f, IM_COL32(20, 27, 36, 230));
    draw_bezel(f, IM_COL32(96, 106, 118, 255), 4.0f);
    draw_round_light(f, kRadius, true);
    arc(f, kRim, 0.5f, 0.74f, fade(theme::kMatched, 0.75f * f.power), 6.0f);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.85f * f.power), 6.0f);
    const bool slow = f.max_rpm <= 4000.0f;
    draw_scale(f, {kFigures, fonts.notice, 99.0f, 13.0f, 7.0f, 72.0f, 2.8f, slow ? 500.0f : 0.0f, 100.0f, slow ? 5 : 2});
    draw_way(f, kRim, 4.0f);
    draw_ring(f, polar(f.c, (kRim - 2.0f) * f.s, angle(f.marker.at)), 1.0f);
    if (f.max_rpm >= 1000.0f) text_centred(f, fonts.label, at(f, 0.0f, -36.0f), fade(kFigures, 0.6f * f.power), "x100");
    draw_below_hub(f, kFigures, theme::kGrey);
    draw_handbrake(f, at(f, -44.0f, 79.0f));
    draw_indicators(f, 66.0f, 66.0f);
    draw_clutch(f, 21.0f, kFigures);
    draw_needle(f, {theme::kWhite, -20.0f, 90.0f, 3.6f, 1.4f});
    draw_hub(f, 13.0f, IM_COL32(48, 56, 66, 255), IM_COL32(128, 138, 150, 255));
}

// Motorcycles: a bare dial with a small display in it.
void bike(const Frame& f) {
    constexpr float kRim = 104.0f;
    constexpr ImU32 kInkOnDisplay = IM_COL32(22, 30, 26, 255);
    const auto& fonts = theme::fonts();
    draw_face(f, IM_COL32(12, 12, 13, 232));
    draw_bezel(f, IM_COL32(44, 45, 48, 255), 3.0f);
    draw_round_light(f, kRadius, true);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.9f * f.power), 7.0f);
    draw_scale(f, {theme::kWhite, fonts.speed, 107.0f, 11.0f, 6.0f, 80.0f, 2.2f, 0.0f, 1000.0f, 5});
    draw_way(f, kRim, 4.0f);
    draw_ring(f, polar(f.c, (kRim - 3.0f) * f.s, angle(f.marker.at)), 1.0f);

    f.draw->AddRectFilled(at(f, -49.0f, 24.0f), at(f, 49.0f, 78.0f), IM_COL32(60, 62, 64, 255), 7.0f * f.s);
    f.draw->AddRectFilled(at(f, -47.0f, 26.0f), at(f, 47.0f, 76.0f), mix(IM_COL32(112, 124, 116, 255), IM_COL32(178, 196, 180, 255), f.power), 5.0f * f.s);
    draw_gear(f, at(f, -29.0f, 51.0f), fade(mix(kInkOnDisplay, IM_COL32(190, 20, 16, 255), f.warmth), 0.4f + 0.6f * f.power), 0.5f);
    f.draw->AddLine(at(f, -12.0f, 32.0f), at(f, -12.0f, 70.0f), fade(kInkOnDisplay, 0.35f), 1.2f * f.s);
    text_centred(f, fonts.speed, at(f, 17.0f, 43.0f), kInkOnDisplay, f.speed);
    if (!f.mapped || f.stalled > 0.0f) { // too long for the display
        f.draw->AddRectFilled(at(f, -40.0f, -44.0f), at(f, 40.0f, -26.0f), fade(IM_COL32(12, 12, 13, 230), f.mapped ? f.stalled : 1.0f), 4.0f * f.s);
        text_centred(f, fonts.label, at(f, 0.0f, -35.0f), f.mapped ? fade(theme::kRed, f.stalled) : theme::kWhite, f.mapped ? "STALLED" : "NOT SET UP");
    }
    text_centred(f, fonts.label, at(f, 17.0f, 65.0f), kInkOnDisplay, f.unit);
    draw_handbrake(f, at(f, 0.0f, 93.0f));
    draw_indicators(f, 34.0f, 91.0f);
    draw_clutch(f, 17.0f, theme::kWhite);
    draw_needle(f, {IM_COL32(255, 74, 40, 255), -14.0f, 96.0f, 2.4f, 0.9f});
    draw_hub(f, 10.0f, IM_COL32(28, 28, 30, 255), IM_COL32(96, 98, 102, 255));
}

constexpr float kRaceHeight = 78.0f; // half of it

void race(const Frame& f) {
    constexpr float kSide = 98.0f, kBarBottom = -20.0f;
    constexpr int kSegments = 32, kLights = 9;
    const auto& fonts = theme::fonts();
    const auto box = [&](float out, ImVec2& from, ImVec2& to) {
        from = at(f, -kRadius - out, -kRaceHeight - out);
        to = at(f, kRadius + out, kRaceHeight + out);
        return (16.0f + out) * f.s;
    };
    ImVec2 from, to;
    for (int i = 1; i <= 5; ++i) { const float r = box(static_cast<float>(i), from, to); f.draw->AddRectFilled(from, to, IM_COL32(0, 0, 0, 12), r); }
    const float round = box(0.0f, from, to);
    f.draw->AddRectFilled(from, to, IM_COL32(9, 10, 12, 205), round);
    f.draw->AddRectFilled(from, to, fade(f.match.color, f.match.light * 0.14f), round);
    draw_light(f, [&](float out, ImU32 color, float width) {
        ImVec2 a, b;
        const float r = box(out, a, b);
        f.draw->AddRect(a, b, color, r, 0, width);
    });

    // Shift lights: from both ends to the middle, all red when it is time.
    const float near_shift = std::clamp((f.rpm - (f.redline - 0.28f)) / 0.28f, 0.0f, 1.0f) * f.power;
    for (int i = 0; i < kLights; ++i) {
        const int from_end = std::min(i, kLights - 1 - i), rows = kLights / 2 + 1;
        const float lit = std::clamp(near_shift * static_cast<float>(rows) - static_cast<float>(from_end), 0.0f, 1.0f);
        const ImU32 own = from_end < 2 ? theme::kMatched : from_end < 4 ? theme::kRevsHigh : theme::kRed;
        const ImVec2 c = at(f, (static_cast<float>(i) - (kLights - 1) * 0.5f) * 17.0f, -63.0f);
        f.draw->AddCircleFilled(c, 4.0f * f.s, fade(theme::kWhite, 0.12f), 20);
        if (lit > 0.0f) {
            const ImU32 color = mix(own, f.live, f.shift);
            f.draw->AddCircleFilled(c, 7.0f * f.s, fade(color, 0.25f * lit), 24);
            f.draw->AddCircleFilled(c, 4.2f * f.s, fade(color, lit), 20);
        }
    }

    // Rev bar. The segment at its end lights up gradually.
    const auto x_of = [&](float revs) { return -kSide + 2.0f * kSide * std::clamp(revs, 0.0f, 1.0f); };
    const float pitch = 2.0f * kSide / kSegments;
    for (int i = 0; i < kSegments; ++i) {
        const float revs = static_cast<float>(i) / kSegments, height = 13.0f + 15.0f * revs;
        const ImU32 own = revs >= f.redline - 0.5f / kSegments ? theme::kRed : revs >= f.redline - 0.14f ? theme::kRevsHigh : theme::kWhite;
        const float lit = std::clamp(f.rpm * kSegments - static_cast<float>(i), 0.0f, 1.0f);
        const float x = -kSide + pitch * static_cast<float>(i);
        const ImVec2 a = at(f, x, kBarBottom - height), b = at(f, x + pitch - 1.6f, kBarBottom);
        f.draw->AddRectFilled(a, b, fade(own, own == theme::kWhite ? 0.13f : 0.26f), 1.2f * f.s);
        f.draw->AddRectFilled(a, b, fade(mix(own, f.live, f.shift), lit * f.power), 1.2f * f.s);
    }
    if (f.max_rpm >= 1000.0f) {
        const float step = number_step(f.max_rpm);
        for (int i = 0; static_cast<float>(i) * step <= 1.001f; ++i) {
            const float revs = static_cast<float>(i) * step;
            char text[8];
            std::snprintf(text, sizeof(text), "%d", static_cast<int>(std::lround(revs * f.max_rpm / 1000.0f)));
            text_centred(f, fonts.label, at(f, x_of(revs), -10.0f), fade(revs >= f.redline - 0.001f ? theme::kRed : theme::kGrey, 0.9f * f.power), text);
        }
    }
    const float marker = x_of(f.marker.at), revs = x_of(f.rpm);
    f.draw->AddRectFilled(at(f, std::min(marker, revs), kBarBottom - 8.0f), at(f, std::max(marker, revs), kBarBottom - 4.0f),
        fade(theme::kWhite, 0.4f * f.marker.shown));
    draw_ring(f, at(f, marker, kBarBottom - 6.0f), 1.0f);

    draw_gear(f, at(f, -50.0f, 33.0f), fade(f.live, f.power), 0.92f);
    text_centred(f, fonts.speed, at(f, 42.0f, 22.0f), theme::kWhite, f.speed, fonts.speed->FontSize * 1.2f);
    draw_status(f, at(f, 42.0f, 47.0f), theme::kGrey);
    draw_handbrake(f, at(f, 92.0f, 50.0f));
    draw_indicators(f, 92.0f, -63.0f);

    // Clutch: a full line is engaged.
    f.draw->AddRectFilled(at(f, -kSide, 69.0f), at(f, kSide, 71.5f), fade(theme::kWhite, 0.10f), 1.2f * f.s);
    if (f.engagement > 0.005f)
        f.draw->AddRectFilled(at(f, -kSide, 69.0f), at(f, -kSide + 2.0f * kSide * std::clamp(f.engagement, 0.0f, 1.0f), 71.5f),
            fade(theme::kGrey, 0.8f * f.power), 1.2f * f.s);
}

void minimal(const Frame& f) {
    constexpr float kRim = 101.0f, kClutch = 91.0f;
    const auto& fonts = theme::fonts();
    // No glass: a soft shadow keeps it readable in front of a bright sky.
    for (const float width : {9.0f, 13.0f, 18.0f}) arc(f, kRim, 0.0f, 1.0f, IM_COL32(0, 0, 0, 52), width);
    draw_round_light(f, kRadius - 2.0f, false);
    arc(f, kRim, 0.0f, f.redline, fade(theme::kWhite, 0.30f), 4.0f);
    arc(f, kRim, f.redline, 1.0f, fade(theme::kRed, 0.8f * f.power), 4.0f);
    arc(f, kRim, 0.0f, f.rpm, fade(f.live, f.power), 5.0f);
    draw_way(f, kRim, 5.0f);
    arc(f, kClutch, 0.0f, 1.0f, IM_COL32(0, 0, 0, 80), 4.0f);
    arc(f, kClutch, 0.0f, f.engagement, fade(theme::kGrey, 0.9f * f.power), 2.0f);
    draw_ring(f, polar(f.c, kRim * f.s, angle(f.marker.at)), 0.9f);

    draw_gear(f, at(f, 0.0f, -8.0f), fade(f.live, f.power), 1.0f, true);
    text_centred(f, fonts.speed, at(f, 0.0f, 51.0f), theme::kWhite, f.speed, 0.0f, true);
    draw_status(f, at(f, 0.0f, 75.0f), theme::kWhite, true);
    for (const float x : {-54.0f, 54.0f}) f.draw->AddCircleFilled(at(f, x, 80.0f), 13.0f * f.s, IM_COL32(0, 0, 0, 120), 32);
    draw_indicators(f, 54.0f, 80.0f);
    if (f.lamp) f.draw->AddCircleFilled(at(f, 0.0f, 97.0f), 12.0f * f.s, IM_COL32(0, 0, 0, 120), 32);
    draw_handbrake(f, at(f, 0.0f, 97.0f));
}

} // namespace

ImU32 fade(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(static_cast<float>(color >> IM_COL32_A_SHIFT) * std::clamp(alpha, 0.0f, 1.0f));
    return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

ImU32 mix(ImU32 from, ImU32 to, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    ImU32 out{};
    for (int shift = 0; shift < 32; shift += 8) {
        const auto a = static_cast<float>((from >> shift) & 0xFF), b = static_cast<float>((to >> shift) & 0xFF);
        out |= static_cast<ImU32>(std::lround(a + (b - a) * t)) << shift;
    }
    return out;
}

void draw_look(GaugeLook look, const Frame& frame) {
    switch (look) {
    case GaugeLook::Sport: sport(frame); return;
    case GaugeLook::Muscle: muscle(frame); return;
    case GaugeLook::Classic: classic(frame); return;
    case GaugeLook::Eighties: eighties(frame); return;
    case GaugeLook::Nineties: nineties(frame); return;
    case GaugeLook::Offroad: offroad(frame); return;
    case GaugeLook::Truck: truck(frame); return;
    case GaugeLook::Bike: bike(frame); return;
    case GaugeLook::Race: race(frame); return;
    case GaugeLook::Minimal: minimal(frame); return;
    default: modern(frame); return;
    }
}

float top_of(GaugeLook look) { return look == GaugeLook::Race ? kRaceHeight : look == GaugeLook::Eighties ? kHousing : kRadius; }

} // namespace gauge
