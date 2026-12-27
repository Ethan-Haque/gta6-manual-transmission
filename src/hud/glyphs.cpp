#include "hud/glyphs.hpp"

#include "input/keys.hpp"

#include <algorithm>
#include <cmath>

namespace glyphs {
namespace {

enum class Shape { Label, Key, Arrow, Shift, Mouse, Face, Bumper, Trigger, Stick, Dpad, Lines, Windows, Create };

struct Glyph {
    Shape shape{};
    std::string label;
    std::string name; // as in mt.ini
};

Glyph glyph_of(const std::string& name) {
    const auto binding = keys::parse_one(name);
    if (!binding) return {Shape::Label, name, name};
    Glyph g{Shape::Key, keys::display_name(*binding), name};
    if (name == "LSHIFT" || name == "RSHIFT") { g.shape = Shape::Shift; g.label = name == "LSHIFT" ? "Shift" : "R Shift"; }
    else if (name == "UP" || name == "DOWN" || name == "LEFT" || name == "RIGHT") g.shape = Shape::Arrow;
    else if (name == "WHEEL_UP" || name == "WHEEL_DOWN" || name == "MOUSE3") g.shape = Shape::Mouse;
    else if (name == "PAD_A" || name == "PAD_B" || name == "PAD_X" || name == "PAD_Y") g.shape = Shape::Face;
    else if (name == "PAD_LB" || name == "PAD_RB") g.shape = Shape::Bumper;
    else if (name == "PAD_LT" || name == "PAD_RT") g.shape = Shape::Trigger;
    else if (name == "PAD_LS" || name == "PAD_RS") g.shape = Shape::Stick;
    else if (name == "PAD_START") g.shape = Shape::Lines;
    else if (name == "PAD_BACK") g.shape = keys::playstation_names() ? Shape::Create : Shape::Windows;
    else if (name.rfind("PAD_", 0) == 0) g.shape = Shape::Dpad;
    return g;
}

float text_width(ImFont* font, const std::string& text) { return font->CalcTextSizeA(font->FontSize, 10000.0f, 0.0f, text.c_str()).x; }

float glyph_width(const Glyph& g, const Style& style) {
    const float h = style.height, text = text_width(style.small, g.label);
    switch (g.shape) {
    case Shape::Label: return text_width(style.font, g.label);
    case Shape::Key: return std::max(h, text + h * 0.5f);
    case Shape::Shift: return text + h * 1.05f;
    case Shape::Mouse: return h * (g.name == "MOUSE3" ? 0.66f : 1.02f);
    case Shape::Bumper: return text + h * 0.7f;
    case Shape::Trigger: return text + h * 0.55f;
    case Shape::Create: return text + h * 0.8f;
    case Shape::Lines:
    case Shape::Windows: return text + h * 1.25f;
    default: return h;
    }
}

struct Pen {
    ImDrawList* draw;
    const Style& style;
    ImU32 main, back, dim; // the glyph, what is written on it, and its parts that do not matter

    Pen(ImDrawList* list, const Style& s) : draw(list), style(s),
        main(shade(s.on_light ? IM_COL32(28, 28, 38, 255) : IM_COL32(255, 255, 255, 255))),
        back(shade(s.on_light ? IM_COL32(255, 255, 255, 255) : IM_COL32(28, 28, 38, 255))),
        dim(shade(s.on_light ? IM_COL32(160, 162, 174, 255) : IM_COL32(112, 114, 130, 255))) {}

    [[nodiscard]] ImU32 shade(ImU32 color) const {
        const auto a = static_cast<ImU32>(static_cast<float>(color >> IM_COL32_A_SHIFT) * std::clamp(style.alpha, 0.0f, 1.0f));
        return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
    }
    void text(ImFont* font, float x, float y, ImU32 color, const std::string& value) const {
        draw->AddText(font, font->FontSize, {std::round(x), std::round(y - font->FontSize * 0.56f)}, color, value.c_str());
    }
    void label(float centre, float y, ImU32 color, const std::string& value) const {
        text(style.small, centre - text_width(style.small, value) * 0.5f, y, color, value);
    }
};

// The keycap, with its front edge below.
void cap(const Pen& p, float x, float y, float w) {
    const float h = p.style.height, r = h * 0.18f;
    p.draw->AddRectFilled({x, y - h * 0.5f}, {x + w, y + h * 0.5f}, p.dim, r);
    p.draw->AddRectFilled({x, y - h * 0.5f}, {x + w, y + h * 0.39f}, p.main, r);
}

void face(const Pen& p, const std::string& name, ImVec2 c) {
    const float h = p.style.height, r = h * 0.5f, k = h * 0.21f, line = std::max(1.5f, h * 0.075f);
    p.draw->AddCircleFilled(c, r, p.shade(IM_COL32(20, 21, 29, 255)), 40);
    p.draw->AddCircle(c, r - 0.5f, p.shade(IM_COL32(130, 132, 148, 255)), 40, std::max(1.0f, h * 0.035f));
    const char button = name.back();
    if (!keys::playstation_names()) {
        const ImU32 color = p.shade(button == 'A' ? IM_COL32(125, 210, 95, 255) : button == 'B' ? IM_COL32(250, 95, 85, 255)
            : button == 'X' ? IM_COL32(90, 160, 255, 255) : IM_COL32(250, 200, 60, 255));
        p.label(c.x, c.y, color, std::string(1, button));
        return;
    }
    if (button == 'A') {
        const ImU32 color = p.shade(IM_COL32(135, 180, 245, 255));
        p.draw->AddLine({c.x - k, c.y - k}, {c.x + k, c.y + k}, color, line);
        p.draw->AddLine({c.x - k, c.y + k}, {c.x + k, c.y - k}, color, line);
    } else if (button == 'B') {
        p.draw->AddCircle(c, k * 1.2f, p.shade(IM_COL32(255, 105, 105, 255)), 32, line);
    } else if (button == 'X') {
        p.draw->AddRect({c.x - k, c.y - k}, {c.x + k, c.y + k}, p.shade(IM_COL32(230, 145, 215, 255)), 0.0f, 0, line);
    } else {
        p.draw->AddTriangle({c.x, c.y - k * 1.35f}, {c.x + k * 1.25f, c.y + k * 0.8f}, {c.x - k * 1.25f, c.y + k * 0.8f},
            p.shade(IM_COL32(75, 220, 165, 255)), line);
    }
}

void dpad(const Pen& p, const std::string& name, ImVec2 c) {
    const float r = p.style.height * 0.48f, a = p.style.height * 0.16f, round = p.style.height * 0.07f;
    p.draw->AddRectFilled({c.x - a, c.y - r}, {c.x + a, c.y + r}, p.dim, round);
    p.draw->AddRectFilled({c.x - r, c.y - a}, {c.x + r, c.y + a}, p.dim, round);
    const ImVec2 to = name == "PAD_UP" ? ImVec2{0, -1} : name == "PAD_DOWN" ? ImVec2{0, 1} : name == "PAD_LEFT" ? ImVec2{-1, 0} : ImVec2{1, 0};
    const ImVec2 from{c.x + to.x * a, c.y + to.y * a}, end{c.x + to.x * r, c.y + to.y * r};
    const float sx = to.x == 0.0f ? a : 0.0f, sy = to.y == 0.0f ? a : 0.0f;
    p.draw->AddRectFilled({std::min(from.x, end.x) - sx, std::min(from.y, end.y) - sy},
        {std::max(from.x, end.x) + sx, std::max(from.y, end.y) + sy}, p.main, round);
}

void mouse(const Pen& p, const std::string& name, float x, float y) {
    const float h = p.style.height, w = h * 0.62f, line = std::max(1.5f, h * 0.065f);
    const float cx = x + w * 0.5f + line * 0.5f;
    p.draw->AddRect({cx - w * 0.5f, y - h * 0.47f}, {cx + w * 0.5f, y + h * 0.47f}, p.main, w * 0.5f, 0, line);
    p.draw->AddRectFilled({cx - h * 0.07f, y - h * 0.3f}, {cx + h * 0.07f, y - h * 0.02f}, p.main, h * 0.07f);
    if (name == "MOUSE3") return;
    const float ax = x + h * 0.86f, k = h * 0.15f, d = name == "WHEEL_UP" ? -1.0f : 1.0f;
    const ImVec2 tip{ax, y + d * h * 0.3f}, left{ax - k, y + d * h * 0.05f}, right{ax + k, y + d * h * 0.05f};
    if (d < 0.0f) p.draw->AddTriangleFilled(tip, right, left, p.main);
    else p.draw->AddTriangleFilled(tip, left, right, p.main);
    p.draw->AddLine({ax, y + d * h * 0.08f}, {ax, y - d * h * 0.28f}, p.main, line * 1.3f);
}

void draw_glyph(const Pen& p, const Glyph& g, float x, float y) {
    const float h = p.style.height, w = glyph_width(g, p.style), line = std::max(1.5f, h * 0.065f);
    const ImVec2 c{x + w * 0.5f, y};
    switch (g.shape) {
    case Shape::Label: p.text(p.style.font, x, y, p.main, g.label); break;
    case Shape::Key:
        cap(p, x, y, w);
        p.label(c.x, y - h * 0.05f, p.back, g.label);
        break;
    case Shape::Arrow: {
        cap(p, x, y, w);
        const float dx = g.name == "LEFT" ? -1.0f : g.name == "RIGHT" ? 1.0f : 0.0f, dy = g.name == "UP" ? -1.0f : g.name == "DOWN" ? 1.0f : 0.0f;
        const float k = h * 0.2f, cy = y - h * 0.05f;
        // The corners turn with the arrow, so their order round it, which the smooth edges need, stays the same.
        p.draw->AddTriangleFilled({c.x + dx * k, cy + dy * k}, {c.x - dx * k * 0.6f - dy * k, cy - dy * k * 0.6f + dx * k},
            {c.x - dx * k * 0.6f + dy * k, cy - dy * k * 0.6f - dx * k}, p.back);
        break;
    }
    case Shape::Shift: {
        cap(p, x, y, w);
        const float ax = x + h * 0.42f, ay = y - h * 0.05f, k = h * 0.2f;
        const ImVec2 arrow[]{{ax, ay - k * 1.15f}, {ax + k, ay}, {ax + k * 0.45f, ay}, {ax + k * 0.45f, ay + k}, {ax - k * 0.45f, ay + k},
            {ax - k * 0.45f, ay}, {ax - k, ay}};
        p.draw->AddPolyline(arrow, 7, p.back, ImDrawFlags_Closed, line * 0.8f);
        p.text(p.style.small, x + h * 0.75f, ay, p.back, g.label);
        break;
    }
    case Shape::Mouse: mouse(p, g.name, x, y); break;
    case Shape::Face: face(p, g.name, c); break;
    case Shape::Bumper: // flat and wide
        p.draw->AddRectFilled({x, y - h * 0.36f}, {x + w, y + h * 0.36f}, p.main, h * 0.24f,
            g.name == "PAD_LB" ? ImDrawFlags_RoundCornersTopLeft | ImDrawFlags_RoundCornersBottomRight
                               : ImDrawFlags_RoundCornersTopRight | ImDrawFlags_RoundCornersBottomLeft);
        p.label(c.x, y, p.back, g.label);
        break;
    case Shape::Trigger: // tall, round at the top
        p.draw->AddRectFilled({x, y - h * 0.5f}, {x + w, y + h * 0.5f}, p.main, w * 0.42f, ImDrawFlags_RoundCornersTop);
        p.label(c.x, y + h * 0.06f, p.back, g.label);
        break;
    case Shape::Stick:
        p.draw->AddCircleFilled(c, h * 0.5f, p.dim, 40);
        p.draw->AddCircleFilled(c, h * 0.4f, p.main, 40);
        p.label(c.x, y, p.back, g.label);
        break;
    case Shape::Dpad: dpad(p, g.name, c); break;
    // Hardly anyone knows these by their sign, so they carry their name as well.
    case Shape::Lines:
    case Shape::Windows: {
        p.draw->AddRectFilled({x, y - h * 0.42f}, {x + w, y + h * 0.42f}, p.main, h * 0.42f);
        const float at = x + h * 0.52f;
        if (g.shape == Shape::Lines) {
            for (int i = -1; i <= 1; ++i) {
                const float row = std::round(y + static_cast<float>(i) * h * 0.15f);
                p.draw->AddLine({at - h * 0.18f, row}, {at + h * 0.18f, row}, p.back, line);
            }
        } else {
            p.draw->AddRect({at - h * 0.2f, y - h * 0.18f}, {at + h * 0.08f, y + h * 0.05f}, p.back, 0.0f, 0, line);
            p.draw->AddRectFilled({at - h * 0.08f, y - h * 0.06f}, {at + h * 0.2f, y + h * 0.18f}, p.back);
        }
        p.text(p.style.small, x + h * 0.84f, y, p.back, g.label);
        break;
    }
    case Shape::Create: // its sign, three short rays, says nothing at this size: only the name
        p.draw->AddRectFilled({x, y - h * 0.42f}, {x + w, y + h * 0.42f}, p.main, h * 0.42f);
        p.label(c.x, y, p.back, g.label);
        break;
    }
}

// Calls `word` and `glyph` for the parts of a line in turn.
template <class Word, class Picture>
void split(const std::string& line, Word word, Picture picture) {
    for (std::size_t at = 0; at < line.size();) {
        const bool key = line[at] == '[';
        const auto end = std::min(line.find(key ? ']' : '[', at), line.size());
        if (key) picture(glyph_of(line.substr(at + 1, end - at - 1)));
        else word(line.substr(at, end - at));
        at = end + key;
    }
}

} // namespace

float width(const std::string& line, const Style& style) {
    float total = 0.0f;
    split(line, [&](const std::string& text) { total += text_width(style.font, text); },
        [&](const Glyph& g) { total += glyph_width(g, style); });
    return total;
}

void draw(ImDrawList* list, float x, float centre_y, const std::string& line, const Style& style) {
    const Pen pen(list, style);
    split(line, [&](const std::string& text) { pen.text(style.font, x, centre_y, pen.main, text); x += text_width(style.font, text); },
        [&](const Glyph& g) { draw_glyph(pen, g, x, centre_y); x += glyph_width(g, style); });
}

} // namespace glyphs
