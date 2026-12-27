#include "hud/inputs.hpp"

#include "hud/glyphs.hpp"
#include "hud/theme.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace inputs {
namespace {

// In units of the gauge, whose circle has the radius kRadius.
constexpr float kGap = 14.0f, kPadding = 14.0f;
constexpr float kKey = 28.0f;                    // height of a button's picture
constexpr float kBar = 20.0f, kColumn = 42.0f, kColumnGap = 12.0f;
constexpr float kBarTop = -46.0f, kBarBottom = 66.0f; // from the middle
constexpr float kShiftRow = -84.0f, kLabelRow = -58.0f, kKeyRow = 86.0f;
constexpr float kArrow = 5.0f, kShiftGap = 18.0f;

constexpr float kPressLit = 0.15f, kPressFade = 0.15f; // seconds; a tap has to show in a video as well
constexpr float kUnpressed = 0.35f;

struct Pedal { const char* name; float value; const std::string* key; float width; };

} // namespace

bool draw(const mod::Inputs& inputs, gauge::Place& at, Animation& a) {
    a.shown = motion::ramp(a.shown, inputs.visible, inputs.visible ? 0.25f : 0.1f, ImGui::GetIO().DeltaTime);
    if (inputs.visible) a.last = inputs;
    if (a.shown <= 0.0f) return false;

    const auto& in = a.last;
    const float s = at.radius / gauge::kRadius, alpha = a.shown;
    ImFont* label = theme::fonts().label;
    glyphs::Style style{theme::fonts().notice, theme::fonts().notice, kKey * s, alpha};
    const auto text_width = [label](const char* text) { return label->CalcTextSizeA(label->FontSize, 10000.0f, 0.0f, text).x; };

    Pedal pedals[]{{"Clutch", in.clutch, &in.clutch_key, 0.0f}, {"Brake", in.brake, &in.brake_key, 0.0f}, {"Gas", in.throttle, &in.throttle_key, 0.0f}};
    const int first = in.has_clutch ? 0 : 1; // in the order of the pedals in a car
    float row = kColumnGap * s * static_cast<float>(2 - first);
    for (int i = first; i < 3; ++i) {
        auto& p = pedals[i];
        p.width = std::max({kColumn * s, text_width(p.name), glyphs::width(*p.key, style)});
        row += p.width;
    }
    const float arrow = (kArrow * 2.0f + 5.0f) * s; // with the space behind it
    const float down = in.shift_down_key.empty() ? 0.0f : arrow + glyphs::width(in.shift_down_key, style);
    const float up = in.shift_up_key.empty() ? 0.0f : arrow + glyphs::width(in.shift_up_key, style);
    const float shifts = down + up + (down > 0.0f && up > 0.0f ? kShiftGap * s : 0.0f);
    const float width = std::max(row, shifts) + kPadding * 2.0f * s;

    // On the left of the gauge, or on the right if there is no room.
    const float gap = kGap * s;
    float x = at.x - at.radius - gap - width;
    if (x < 0.0f) {
        x = at.x + at.radius + gap;
        at.right += gap + width;
    } else {
        at.left += gap + width;
    }

    auto* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled({x, at.y - at.radius}, {x + width, at.y + at.radius}, gauge::fade(theme::kGlass, alpha), 14.0f * s);
    const float middle = x + width * 0.5f;

    float key = middle - shifts * 0.5f;
    const auto shift = [&](const std::string& name, float age, float way, float wide) {
        if (name.empty()) return;
        const float lit = std::clamp((kPressLit + kPressFade - age) / kPressFade, 0.0f, 1.0f);
        const float y = at.y + kShiftRow * s, k = kArrow * s, cx = key + k;
        style.alpha = alpha * (kUnpressed + (1.0f - kUnpressed) * lit);
        const ImU32 color = gauge::fade(theme::kWhite, style.alpha);
        // Its corners clockwise, as ImGui smooths the edges only then.
        if (way < 0.0f) draw->AddTriangleFilled({cx, y - k}, {cx + k, y + k * 0.7f}, {cx - k, y + k * 0.7f}, color);
        else draw->AddTriangleFilled({cx, y + k}, {cx - k, y - k * 0.7f}, {cx + k, y - k * 0.7f}, color);
        glyphs::draw(draw, key + arrow, y, name, style);
        key += wide + kShiftGap * s;
    };
    shift(in.shift_down_key, in.shift_down_age, 1.0f, down);
    shift(in.shift_up_key, in.shift_up_age, -1.0f, up);
    style.alpha = alpha;

    float left = middle - row * 0.5f;
    for (int i = first; i < 3; ++i) {
        const auto& p = pedals[i];
        const float cx = left + p.width * 0.5f, half = kBar * 0.5f * s, value = std::clamp(p.value, 0.0f, 1.0f);
        const float top = at.y + kBarTop * s, bottom = at.y + kBarBottom * s;
        draw->AddText(label, label->FontSize, {std::round(cx - text_width(p.name) * 0.5f), std::round(at.y + kLabelRow * s - label->FontSize * 0.5f)},
            gauge::fade(theme::kGrey, alpha), p.name);
        draw->AddRectFilled({cx - half, top}, {cx + half, bottom}, gauge::fade(theme::kWhite, 0.16f * alpha), 4.0f * s);
        if (value > 0.005f)
            draw->AddRectFilled({cx - half, bottom - (bottom - top) * value}, {cx + half, bottom}, gauge::fade(theme::kWhite, alpha), 4.0f * s);
        if (!p.key->empty()) glyphs::draw(draw, cx - glyphs::width(*p.key, style) * 0.5f, at.y + kKeyRow * s, *p.key, style);
        left += p.width + kColumnGap * s;
    }
    return true;
}

} // namespace inputs
