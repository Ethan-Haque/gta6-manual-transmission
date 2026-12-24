#include "hud/menu_view.hpp"

#include "hud/theme.hpp"

#include <algorithm>
#include <cmath>

namespace menu_view {
namespace {

// Measured from the game's pause menu, for a screen 1080 high.
constexpr float kWidth = 560.0f, kMargin = 32.0f, kRowHeight = 60.0f, kRowPitch = 68.0f, kTop = 176.0f,
    kBelow = 146.0f;
constexpr ImU32 kPanel = IM_COL32(32, 32, 44, 240);
constexpr ImU32 kDark = IM_COL32(28, 28, 38, 255);
constexpr ImU32 kPink = IM_COL32(255, 134, 182, 255);

ImU32 with_alpha(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(static_cast<float>(color >> IM_COL32_A_SHIFT) * std::clamp(alpha, 0.0f, 1.0f));
    return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

float ease(float value, float target, float speed) {
    const float next = value + (target - value) * (1.0f - std::exp(-ImGui::GetIO().DeltaTime * speed));
    return std::fabs(next - target) < 0.004f ? target : next;
}

float width_of(ImFont* font, const char* text) { return font->CalcTextSizeA(font->FontSize, 10000.0f, 0.0f, text).x; }

void text(ImDrawList* draw, ImFont* font, float x, float centre_y, ImU32 color, const char* value) {
    draw->AddText(font, font->FontSize, {std::round(x), std::round(centre_y - font->FontSize * 0.56f)}, color, value);
}

void chevron(ImDrawList* draw, float x, float y, float r, bool right, ImU32 color, float width) {
    const float d = right ? r * 0.55f : -r * 0.55f;
    const ImVec2 points[]{{x - d, y - r}, {x + d, y}, {x - d, y + r}};
    draw->AddPolyline(points, 3, color, 0, width);
}

// Rows between the title and the help text with the button hints below it.
int rows_that_fit() {
    const float height = ImGui::GetIO().DisplaySize.y;
    return std::max(3, static_cast<int>((height / theme::panel_scale(height) - kTop - kBelow) / kRowPitch));
}

// Cut at the end when it is wider than `width`.
std::string shortened(ImFont* font, const std::string& value, float width) {
    if (width_of(font, value.c_str()) <= width) return value;
    const char* end = value.c_str();
    font->CalcTextSizeA(font->FontSize, std::max(0.0f, width - width_of(font, "...")), 0.0f, value.c_str(), nullptr, &end);
    return std::string(value.c_str(), end) + "...";
}

// A key cap or controller button with its meaning; returns the x after it.
float button_hint(ImDrawList* draw, float x, float y, float s, const char* key, const char* meaning, bool round, float alpha) {
    ImFont* font = theme::fonts().menu_small;
    const float h = 28.0f * s, key_width = std::max(h, width_of(font, key) + 14.0f * s);
    draw->AddRectFilled({x, y - h * 0.5f}, {x + key_width, y + h * 0.5f}, with_alpha(theme::kWhite, alpha), round ? h * 0.5f : 5.0f * s);
    text(draw, font, x + (key_width - width_of(font, key)) * 0.5f, y, with_alpha(kDark, alpha), key);
    x += key_width + 9.0f * s;
    text(draw, font, x, y, with_alpha(theme::kWhite, alpha), meaning);
    return x + width_of(font, meaning) + 22.0f * s;
}

} // namespace

bool draw(const menu::View& view, Animation& a) {
    a.shown = ease(a.shown, view.open ? 1.0f : 0.0f, view.open ? 18.0f : 22.0f);
    if (view.open) {
        const bool fresh = a.title != view.title || a.cursor < 0.0f;
        if (fresh) { a.cursor = static_cast<float>(view.cursor); a.title = view.title; a.top = 0; }
        const int count = static_cast<int>(view.rows.size());
        const int fit = rows_that_fit();
        // One more row stays in view past the cursor, so that it shows there is more.
        a.top = std::max(a.top, view.cursor + 2 - fit);
        a.top = std::min(a.top, view.cursor - 1);
        a.top = std::clamp(a.top, 0, std::max(0, count - fit));
        a.scroll = fresh ? static_cast<float>(a.top) : ease(a.scroll, static_cast<float>(a.top), 30.0f);
        a.cursor = ease(a.cursor, static_cast<float>(view.cursor), 30.0f);
        a.last = view;
    } else if (a.shown <= 0.0f) {
        a.cursor = -1.0f;
        return false;
    }
    const auto& v = a.last;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float s = theme::panel_scale(screen.y), alpha = a.shown;
    const float left = -(1.0f - a.shown) * 60.0f * s;
    const float right = left + kWidth * s;
    const float edge = left + kMargin * s, inner = right - kMargin * s;
    auto* draw = ImGui::GetForegroundDrawList();
    const auto& fonts = theme::fonts();

    draw->AddRectFilled({left, 0}, {right, screen.y}, with_alpha(kPanel, alpha));
    draw->AddRectFilledMultiColor({right, 0}, {right + 40.0f * s, screen.y}, with_alpha(IM_COL32(0, 0, 0, 70), alpha), 0, 0,
        with_alpha(IM_COL32(0, 0, 0, 70), alpha));

    text(draw, fonts.menu_title, edge, 84.0f * s, with_alpha(theme::kWhite, alpha), v.title.c_str());
    draw->AddRectFilled({edge, 120.0f * s}, {edge + 56.0f * s, 124.0f * s}, with_alpha(kPink, alpha), 2.0f * s);

    const auto row_top = [&](float index) { return (kTop + (index - a.scroll) * kRowPitch) * s; };
    const int count = static_cast<int>(v.rows.size()), shown = std::min(count, rows_that_fit());
    const float list_top = kTop * s, list_bottom = (kTop + static_cast<float>(shown) * kRowPitch - (kRowPitch - kRowHeight)) * s;
    draw->PushClipRect({left, list_top - 1.0f}, {right, list_bottom + 1.0f}, true);
    // The highlight fades to the right, like the game's.
    const float hy = row_top(a.cursor);
    const float solid = edge + (inner - edge) * 0.55f;
    draw->AddRectFilled({edge, hy}, {solid, hy + kRowHeight * s}, with_alpha(IM_COL32(248, 248, 248, 255), alpha));
    draw->AddRectFilledMultiColor({solid, hy}, {inner, hy + kRowHeight * s}, with_alpha(IM_COL32(248, 248, 248, 255), alpha),
        with_alpha(IM_COL32(188, 188, 198, 255), alpha), with_alpha(IM_COL32(188, 188, 198, 255), alpha),
        with_alpha(IM_COL32(248, 248, 248, 255), alpha));

    for (std::size_t i = 0; i < v.rows.size(); ++i) {
        const auto& row = v.rows[i];
        const bool selected = static_cast<int>(i) == v.cursor;
        const float y = row_top(static_cast<float>(i)) + kRowHeight * s * 0.5f;
        if (y < list_top - kRowPitch * s || y > list_bottom + kRowPitch * s) continue;
        const float strength = alpha * (row.dim ? 0.45f : 1.0f);
        const ImU32 color = with_alpha(selected ? kDark : theme::kWhite, strength);
        text(draw, fonts.menu, edge + 18.0f * s, y, color, row.label.c_str());
        float x = inner - 18.0f * s;
        if (row.opens) {
            chevron(draw, x - 4.0f * s, y, 7.0f * s, true, color, 2.4f * s);
            x -= 20.0f * s;
        }
        if (!row.value.empty()) {
            const bool arrows = selected && row.adjustable && !row.opens;
            if (arrows) { chevron(draw, x - 3.0f * s, y, 6.0f * s, true, color, 2.2f * s); x -= 20.0f * s; }
            const float room = x - (edge + 18.0f * s + width_of(fonts.menu, row.label.c_str())) - (arrows ? 40.0f : 18.0f) * s;
            const auto value = shortened(fonts.menu, row.value, room);
            x -= width_of(fonts.menu, value.c_str());
            text(draw, fonts.menu, x, y, color, value.c_str());
            if (arrows) chevron(draw, x - 15.0f * s, y, 6.0f * s, false, color, 2.2f * s);
        }
        if (row.fill >= 0.0f) { // a slim bar along the bottom of the row
            const float by = row_top(static_cast<float>(i)) + (kRowHeight - 9.0f) * s;
            const float from = edge + 18.0f * s, to = inner - 18.0f * s;
            draw->AddRectFilled({from, by}, {to, by + 3.0f * s}, with_alpha(color, 0.22f * (selected ? 1.4f : 1.0f)), 1.5f * s);
            if (row.fill > 0.0f) draw->AddRectFilled({from, by}, {from + (to - from) * row.fill, by + 3.0f * s}, color, 1.5f * s);
        }
    }

    draw->PopClipRect();

    if (shown < count) {
        const float x = inner + 12.0f * s, height = list_bottom - list_top, part = height / static_cast<float>(count);
        const float from = list_top + a.scroll * part;
        draw->AddRectFilled({x, list_top}, {x + 4.0f * s, list_bottom}, with_alpha(theme::kWhite, 0.15f * alpha), 2.0f * s);
        draw->AddRectFilled({x, from}, {x + 4.0f * s, from + part * static_cast<float>(shown)}, with_alpha(theme::kWhite, 0.8f * alpha), 2.0f * s);
    }

    if (v.cursor >= 0 && v.cursor < static_cast<int>(v.rows.size())) {
        const float y = list_bottom + 26.0f * s;
        draw->AddText(fonts.menu_small, fonts.menu_small->FontSize, {edge + 18.0f * s, y},
            with_alpha(IM_COL32(200, 202, 214, 255), alpha), v.rows[static_cast<std::size_t>(v.cursor)].help.c_str(), nullptr,
            inner - edge - 36.0f * s);
    }
    float x = edge;
    const float y = screen.y - 48.0f * s;
    x = button_hint(draw, x, y, s, v.pad ? "A" : "Enter", "SELECT", v.pad, alpha);
    button_hint(draw, x, y, s, v.pad ? "B" : "Backspace", v.depth ? "BACK" : "CLOSE", v.pad, alpha);
    return true;
}

void draw_hint(const std::string& value, float alpha) {
    if (value.empty() || alpha <= 0.0f) return;
    const float s = theme::panel_scale(ImGui::GetIO().DisplaySize.y);
    ImFont* font = theme::fonts().menu;
    auto* draw = ImGui::GetForegroundDrawList();
    const ImVec2 size = font->CalcTextSizeA(font->FontSize, 10000.0f, 440.0f * s, value.c_str());
    const ImVec2 at{32.0f * s, 32.0f * s};
    draw->AddRectFilled(at, {at.x + size.x + 40.0f * s, at.y + size.y + 28.0f * s}, with_alpha(kPanel, alpha));
    draw->AddRectFilled(at, {at.x + 4.0f * s, at.y + size.y + 28.0f * s}, with_alpha(kPink, alpha));
    draw->AddText(font, font->FontSize, {at.x + 22.0f * s, at.y + 14.0f * s}, with_alpha(theme::kWhite, alpha), value.c_str(),
        nullptr, 440.0f * s);
}

} // namespace menu_view
