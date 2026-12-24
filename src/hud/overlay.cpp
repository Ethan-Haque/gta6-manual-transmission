#include "hud/overlay.hpp"

#include "game/game_state.hpp"
#include "hud/gauge.hpp"
#include "hud/menu_view.hpp"
#include "hud/panel.hpp"
#include "hud/renderer_dx12.hpp"
#include "hud/theme.hpp"
#include "input/input.hpp"
#include "mod.hpp"

#include <Windows.h>

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cfloat>

namespace overlay {
namespace {

std::atomic<bool> g_panel{};

// Only touched by the presenting thread.
mod::HudState g_hud;
gauge::Animation g_gauge;
menu_view::Animation g_menu;
float g_hint_alpha{};
std::string g_hint;
bool g_drew{}; // something was on screen in the last frame: it may still have to fade out

bool wanted() {
    g_hud = mod::hud_state();
    if (game_state::paused()) { // also when the tick stands still
        g_hud.visible = false;
        g_hud.menu.open = false;
        g_hud.hint.clear();
    }
    return g_drew || g_hud.visible || g_hud.menu.open || !g_hud.hint.empty() || (g_panel.load() && !game_state::paused());
}

bool prepare(const ImVec2& size) { return theme::update(size.y, mod::config_copy().hud.scale); }

// The panel is worked with the mouse. The game may hold the real cursor: ImGui draws its own.
void feed_mouse(bool active) {
    auto& io = ImGui::GetIO();
    io.MouseDrawCursor = active;
    const HWND window = GetForegroundWindow();
    RECT client{};
    POINT at{};
    if (!active || !input::game_has_focus() || !GetCursorPos(&at) || !ScreenToClient(window, &at) ||
        !GetClientRect(window, &client) || client.right <= 0 || client.bottom <= 0) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        io.AddMouseButtonEvent(0, false);
        return;
    }
    io.AddMousePosEvent(static_cast<float>(at.x) * io.DisplaySize.x / static_cast<float>(client.right),
        static_cast<float>(at.y) * io.DisplaySize.y / static_cast<float>(client.bottom));
    io.AddMouseButtonEvent(0, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
}

void draw() {
    const auto config = mod::config_copy();
    const bool paused = game_state::paused();
    const bool panel = g_panel.load() && !paused;
    feed_mouse(panel);
    bool drew = gauge::draw(g_hud, config, g_gauge);
    drew |= menu_view::draw(g_hud.menu, g_menu);

    // The menu takes the tip's place.
    const bool hint = !g_hud.hint.empty() && !g_hud.menu.open;
    if (hint) g_hint = g_hud.hint;
    const float step = ImGui::GetIO().DeltaTime / 0.25f;
    g_hint_alpha = std::clamp(g_hint_alpha + (hint ? step : -step), 0.0f, 1.0f);
    menu_view::draw_hint(g_hint, g_hint_alpha);
    drew |= g_hint_alpha > 0.0f;

    if (!paused && config.developer_tools) {
        const auto debug = mod::debug_state();
        if (panel) panel::draw(debug);
        else panel::draw_status_card(debug);
        drew |= panel;
    }
    g_drew = drew;
}

float hdr_nits() { return std::clamp(mod::config_copy().hud.hdr_nits, 80.0f, 1000.0f); }

} // namespace

bool start() { return renderer::install({&wanted, &prepare, &draw, &hdr_nits}); }
bool stop() {
    if (!renderer::uninstall()) return false;
    g_panel = false;
    return true;
}

bool panel_open() noexcept { return g_panel.load(); }
void toggle_panel() noexcept { g_panel.store(!g_panel.load()); }

} // namespace overlay
