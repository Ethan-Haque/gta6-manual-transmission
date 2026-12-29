#include "hud/overlay.hpp"

#include "game/game_state.hpp"
#include "hud/corner.hpp"
#include "hud/gauge.hpp"
#include "hud/inputs.hpp"
#include "hud/menu_view.hpp"
#include "hud/panel.hpp"
#include "hud/renderer.hpp"
#include "hud/theme.hpp"
#include "mod.hpp"

#include <imgui.h>

#include <algorithm>

namespace overlay {
namespace {

// Only touched by the presenting thread.
mod::HudState g_hud;
gauge::Animation g_gauge;
inputs::Animation g_inputs;
menu_view::Animation g_menu;
menu_view::LessonAnimation g_lesson;
float g_hint_alpha{};
std::string g_hint;
bool g_drew{}; // something was on screen in the last frame: it may still have to fade out

bool wanted() {
    g_hud = mod::hud_state();
    if (game_state::paused()) { // also when the tick stands still
        g_hud.visible = false;
        g_hud.inputs.visible = false;
        g_hud.menu.open = false;
        g_hud.status_card = false;
        g_hud.hint.clear();
        g_hud.lesson = {};
    }
    return g_drew || g_hud.visible || g_hud.inputs.visible || g_hud.menu.open || !g_hud.hint.empty() || !g_hud.lesson.lines.empty() || g_hud.status_card;
}

bool prepare(const ImVec2& size, float stretch) {
    g_gauge.side = g_hud.centred_menus ? corner::side(size.x / stretch, size.y, stretch) : 0.0f;
    return theme::update(size.y, mod::config_copy().hud.scale);
}

void draw() {
    const auto config = mod::config_copy();
    bool drew = gauge::draw(g_hud, config, g_gauge);
    auto place = gauge::place(config, g_gauge.aside);
    drew |= inputs::draw(g_hud.inputs, place, g_inputs);
    drew |= menu_view::draw(g_hud.menu, g_menu);

    drew |= menu_view::draw_lesson(g_hud.lesson, place, g_lesson);
    g_gauge.beside = place.left + g_lesson.beside;

    // The menu takes the tip's place.
    const bool hint = !g_hud.hint.empty() && !g_hud.menu.open;
    if (hint) g_hint = g_hud.hint;
    const float step = ImGui::GetIO().DeltaTime / 0.25f;
    g_hint_alpha = std::clamp(g_hint_alpha + (hint ? step : -step), 0.0f, 1.0f);
    menu_view::draw_hint(g_hint, g_hint_alpha);
    drew |= g_hint_alpha > 0.0f;

    if (g_hud.status_card && !g_hud.menu.open) { // the menu takes its place as well
        panel::draw_status_card(mod::debug_state());
        drew = true;
    }
    g_drew = drew;
}

float hdr_nits() { return std::clamp(mod::config_copy().hud.hdr_nits, 80.0f, 1000.0f); }

} // namespace

bool start() { return renderer::install({&wanted, &prepare, &draw, &hdr_nits}); }
bool stop() { return renderer::uninstall(); }

} // namespace overlay
