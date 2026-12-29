#include "hud/menu_view.hpp"

#include "hud/glyphs.hpp"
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

// A key or controller button with its meaning; returns the x after it.
float button_hint(ImDrawList* draw, float x, float y, float s, const char* key, const std::string& meaning, float alpha) {
    ImFont* font = theme::fonts().menu_small;
    const std::string line = std::string(key) + "  " + meaning;
    const glyphs::Style style{font, font, 32.0f * s, alpha};
    glyphs::draw(draw, x, y, line, style);
    return x + glyphs::width(line, style) + 22.0f * s;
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
            const glyphs::Style style{fonts.menu, fonts.menu_small, 34.0f * s, strength, selected};
            const float pictures = glyphs::width(row.glyphs, style);
            if (!row.glyphs.empty() && pictures <= room) {
                x -= pictures;
                glyphs::draw(draw, x, y, row.glyphs, style);
            } else {
                const auto value = shortened(fonts.menu, row.value, room);
                x -= width_of(fonts.menu, value.c_str());
                text(draw, fonts.menu, x, y, color, value.c_str());
            }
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
    // Only what works on this row. While it waits for a new button, all of the controller's could be the one.
    if (v.listening) {
        if (!v.pad) button_hint(draw, x, y, s, "[BACKSPACE]", "CANCEL", alpha);
        return true;
    }
    const auto& row = v.rows[static_cast<std::size_t>(v.cursor)];
    if (row.adjustable && !row.opens) x = button_hint(draw, x, y, s, v.pad ? "[PAD_LEFT] [PAD_RIGHT]" : "[LEFT] [RIGHT]", "CHANGE", alpha);
    if (!row.press.empty()) x = button_hint(draw, x, y, s, v.pad ? "[PAD_A]" : "[ENTER]", row.press, alpha);
    if (!row.reset.empty()) x = button_hint(draw, x, y, s, v.pad ? "[PAD_X]" : "[DELETE]", row.reset, alpha);
    button_hint(draw, x, y, s, v.pad ? "[PAD_B]" : "[BACKSPACE]", v.depth ? "BACK" : "CLOSE", alpha);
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

bool draw_lesson(const menu::Lesson::Tip& tip, const gauge::Place& gauge, LessonAnimation& a) {
    const float dt = ImGui::GetIO().DeltaTime;
    a.beside = 0.0f;
    const bool wanted = !tip.lines.empty();
    a.shown = std::clamp(a.shown + (wanted ? dt : -dt) / 0.2f, 0.0f, 1.0f);
    a.fresh = std::max(0.0f, a.fresh - dt / 0.7f);
    if (wanted) {
        if (a.last.title != tip.title) a.fresh = 1.0f;
        a.last = tip;
    } else if (a.shown <= 0.0f) {
        a.last = {};
        return false;
    }

    const auto& lines = a.last.lines;
    const int count = static_cast<int>(lines.size());
    const bool complete = a.last.done >= count;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float s = theme::panel_scale(screen.y), alpha = a.shown;
    ImFont* small = theme::fonts().menu_small;
    glyphs::Style style{theme::fonts().menu, small, 34.0f * s, alpha};
    const float indent = a.last.info ? 0.0f : 34.0f * s; // for the marks
    constexpr float kPitch = 44.0f;
    float width = width_of(small, a.last.title.c_str());
    float column = 0.0f; // where what follows a tab starts
    for (const auto& line : lines)
        if (const auto tab = line.find('\t'); tab != std::string::npos) column = std::max(column, glyphs::width(line.substr(0, tab), style) + 16.0f * s);
    for (const auto& line : lines) {
        const auto tab = line.find('\t');
        width = std::max(width, indent + (tab == std::string::npos ? glyphs::width(line, style) : column + glyphs::width(line.substr(tab + 1), style)));
    }
    const glyphs::Style note{small, small, 28.0f * s, alpha * 0.8f};
    if (!a.last.note.empty()) width = std::max(width, glyphs::width(a.last.note, note));
    // As wide as the widest of a controller's steps, and with its top where a step of four lines and a note ends level with the gauge: the text
    // stays in its place from one step to the next.
    constexpr float kUsualWidth = 484.0f, kUsualHeight = 96.0f + 4.0f * kPitch;
    width = std::max(width + 44.0f * s, kUsualWidth * s);
    const float height = (56.0f + kPitch * static_cast<float>(count) + (a.last.note.empty() ? 0.0f : 40.0f)) * s, gap = gauge.radius * 0.3f; // clear of the light around the gauge
    float x = gauge.x - gauge.radius - gauge.left - gap - width;
    if (x < 8.0f * s) x = std::min(gauge.x + gauge.radius + gauge.right + gap, screen.x - width - 8.0f * s);
    else a.beside = gap + width;
    const float y = std::clamp(gauge.y + gauge.radius - kUsualHeight * s, 8.0f * s, std::max(8.0f * s, screen.y - height - 8.0f * s));

    auto* draw = ImGui::GetForegroundDrawList();
    const ImVec2 from{x, y}, to{x + width, y + height};
    const ImU32 accent = complete ? theme::kMatched : kPink;
    draw->AddRectFilled(from, to, with_alpha(kPanel, alpha), 8.0f * s);
    draw->AddRect(from, to, with_alpha(accent, alpha * (complete ? 1.0f : 0.35f + 0.65f * a.fresh)), 8.0f * s, 0,
        (complete ? 2.5f : 1.5f + 2.5f * a.fresh) * s);
    x += 22.0f * s;
    text(draw, small, x, y + 25.0f * s, with_alpha(accent, alpha), a.last.title.c_str());
    for (int i = 0; i < count; ++i) {
        const float at = y + (46.0f + kPitch * (static_cast<float>(i) + 0.5f)) * s, mark = x + 9.0f * s;
        if (a.last.info) {
            // no marks
        } else if (i < a.last.done) {
            const ImVec2 tick[]{{mark - 8.0f * s, at}, {mark - 2.0f * s, at + 6.0f * s}, {mark + 8.0f * s, at - 7.0f * s}};
            draw->AddPolyline(tick, 3, with_alpha(theme::kMatched, alpha), 0, 3.0f * s);
        } else if (i == a.last.done) {
            chevron(draw, mark, at, 8.0f * s, true, with_alpha(kPink, alpha), 3.0f * s);
        } else {
            draw->AddCircleFilled({mark, at}, 3.0f * s, with_alpha(theme::kGrey, alpha), 16);
        }
        style.alpha = alpha * (a.last.info || i == a.last.done || complete ? 1.0f : i < a.last.done ? 0.5f : 0.75f);
        const auto& line = lines[static_cast<std::size_t>(i)];
        const auto tab = line.find('\t');
        glyphs::draw(draw, x + indent, at, line.substr(0, tab), style);
        if (tab != std::string::npos) glyphs::draw(draw, x + indent + column, at, line.substr(tab + 1), style);
    }
    if (!a.last.note.empty()) {
        const float top = y + (52.0f + kPitch * static_cast<float>(count)) * s;
        draw->AddLine({x, top}, {to.x - 22.0f * s, top}, with_alpha(theme::kGrey, alpha * 0.4f), s);
        glyphs::draw(draw, x, top + 21.0f * s, a.last.note, note);
    }
    return true;
}

} // namespace menu_view
