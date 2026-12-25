#include "hud/theme.hpp"

#include "core/platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace theme {
namespace {

Fonts g_fonts;
float g_hud_scale{};
float g_panel_scale{};

ImFont* load(const char* file, float size, const ImWchar* ranges = nullptr) {
    size = std::max(8.0f, std::round(size));
    auto* atlas = ImGui::GetIO().Fonts;
    const auto source = platform::font(file);
    if (!source.path.empty())
        if (ImFont* font = atlas->AddFontFromFileTTF(source.path.c_str(), size, nullptr, ranges)) return font;
    if (!source.data.empty()) {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false; // ImGui only reads it then
        std::snprintf(config.Name, sizeof(config.Name), "%s", file);
        auto* data = const_cast<unsigned char*>(source.data.data());
        if (ImFont* font = atlas->AddFontFromMemoryTTF(data, static_cast<int>(source.data.size()), size, &config, ranges)) return font;
    }
    ImFontConfig fallback;
    fallback.SizePixels = size;
    return atlas->AddFontDefault(&fallback);
}

void apply_style(float scale) {
    ImGuiStyle s;
    s.WindowPadding = {20, 18};
    s.FramePadding = {12, 7};
    s.CellPadding = {8, 6};
    s.ItemSpacing = {10, 9};
    s.ItemInnerSpacing = {8, 6};
    s.WindowRounding = 12;
    s.ChildRounding = 8;
    s.FrameRounding = 6;
    s.PopupRounding = 8;
    s.GrabRounding = 6;
    s.ScrollbarRounding = 6;
    s.ScrollbarSize = 10;
    s.WindowBorderSize = 1;
    s.FrameBorderSize = 0;
    s.WindowTitleAlign = {0.0f, 0.5f};
    s.WindowMenuButtonPosition = ImGuiDir_None;
    s.ScaleAllSizes(scale);

    auto grey = [](float v, float a = 1.0f) { return ImVec4(v, v, v, a); };
    auto* c = s.Colors;
    // Anything not listed below would keep ImGui's blue, so start from the neutral dark set.
    ImGui::StyleColorsDark(&s);
    for (int i = 0; i < ImGuiCol_COUNT; ++i) {
        const float v = c[i].x * 0.3f + c[i].y * 0.59f + c[i].z * 0.11f;
        c[i] = grey(v, c[i].w);
    }
    c[ImGuiCol_Text] = grey(0.95f);
    c[ImGuiCol_TextDisabled] = grey(0.62f);
    c[ImGuiCol_WindowBg] = {0.045f, 0.048f, 0.055f, 0.95f};
    c[ImGuiCol_PopupBg] = {0.08f, 0.083f, 0.09f, 0.98f};
    c[ImGuiCol_Border] = grey(1.0f, 0.10f);
    c[ImGuiCol_Separator] = grey(1.0f, 0.10f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_TitleBgCollapsed] = {0.045f, 0.048f, 0.055f, 1.0f};
    c[ImGuiCol_Button] = c[ImGuiCol_FrameBg] = grey(1.0f, 0.09f);
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_FrameBgHovered] = grey(1.0f, 0.17f);
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_FrameBgActive] = grey(1.0f, 0.25f);
    c[ImGuiCol_Header] = grey(1.0f, 0.0f);
    c[ImGuiCol_HeaderHovered] = grey(1.0f, 0.08f);
    c[ImGuiCol_HeaderActive] = grey(1.0f, 0.14f);
    c[ImGuiCol_PlotHistogram] = grey(0.95f);
    c[ImGuiCol_TableHeaderBg] = grey(1.0f, 0.05f);
    c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = grey(1.0f, 0.08f);
    c[ImGuiCol_TableRowBgAlt] = grey(1.0f, 0.025f);
    c[ImGuiCol_ScrollbarBg] = grey(0.0f, 0.0f);
    c[ImGuiCol_ScrollbarGrab] = grey(1.0f, 0.18f);
    c[ImGuiCol_ResizeGrip] = grey(1.0f, 0.10f);
    ImGui::GetStyle() = s;
}

} // namespace

const Fonts& fonts() noexcept { return g_fonts; }

float hud_scale(float screen_height, float user_scale) noexcept {
    return std::clamp(user_scale * screen_height / 1080.0f, 0.3f, 6.0f);
}

float panel_scale(float screen_height) noexcept {
    return std::clamp(screen_height / 1080.0f, 0.8f, 3.0f);
}

bool update(float screen_height, float user_scale) {
    const float hud = hud_scale(screen_height, user_scale);
    const float panel = panel_scale(screen_height);
    if (g_fonts.body && hud == g_hud_scale && panel == g_panel_scale) return false;
    g_hud_scale = hud;
    g_panel_scale = panel;

    static const ImWchar gear_glyphs[] = {'0', '9', '?', '?', 'N', 'N', 'R', 'R', 0};
    ImGui::GetIO().Fonts->Clear();
    g_fonts.body = load("segoeui.ttf", 18.0f * panel); // first: ImGui's default
    g_fonts.heading = load("seguisb.ttf", 21.0f * panel);
    g_fonts.gear = load("bahnschrift.ttf", 84.0f * hud, gear_glyphs);
    g_fonts.speed = load("bahnschrift.ttf", 30.0f * hud);
    g_fonts.label = load("bahnschrift.ttf", 14.0f * hud);
    g_fonts.notice = load("seguisb.ttf", 18.0f * hud);
    g_fonts.menu_title = load("seguisb.ttf", 40.0f * panel);
    g_fonts.menu = load("seguisb.ttf", 25.0f * panel);
    g_fonts.menu_small = load("seguisb.ttf", 19.0f * panel);
    apply_style(panel);
    return true;
}

} // namespace theme
