#include "hud/panel.hpp"

#include "hud/theme.hpp"

#include <algorithm>
#include <cstdio>

namespace panel {
namespace {

float scaled(float value) { return value * theme::panel_scale(ImGui::GetIO().DisplaySize.y); }

void checklist_line(bool done, const char* text) {
    auto* draw = ImGui::GetWindowDrawList();
    const float r = scaled(8);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 c{p.x + r, p.y + ImGui::GetTextLineHeight() * 0.55f};
    if (done) {
        draw->AddCircleFilled(c, r, theme::kWhite);
        const ImVec2 tick[] = {{c.x - r * 0.45f, c.y + r * 0.02f}, {c.x - r * 0.1f, c.y + r * 0.38f}, {c.x + r * 0.48f, c.y - r * 0.34f}};
        draw->AddPolyline(tick, 3, IM_COL32(16, 17, 19, 255), 0, scaled(2));
    } else {
        draw->AddCircle(c, r - scaled(0.75f), theme::kGrey, 0, scaled(1.5f));
    }
    ImGui::SetCursorScreenPos({p.x + r * 2 + scaled(10), p.y});
    if (done) ImGui::TextDisabled("%s", text);
    else ImGui::TextUnformatted(text);
}

void draw_checklist(const re::AutomapResult& r) {
    const int changes = r.gear ? r.gear->changes : 0;
    const auto part = [](float value, float goal) { return std::clamp(value / goal, 0.0f, 1.0f) / 3.0f; };
    const float progress = part(static_cast<float>(r.progress.idle_samples), 20) +
        part(static_cast<float>(r.highest_gear_seen), 3) + part(static_cast<float>(changes), 6);
    ImGui::ProgressBar(progress, {scaled(380), scaled(5)}, "");
    char text[160];
    std::snprintf(text, sizeof(text), "Sit still and idle a few seconds (%zu/20)", std::min<std::size_t>(r.progress.idle_samples, 20));
    checklist_line(r.progress.idle_samples >= 20, text);
    // No "rev in place" step: brake + throttle is a burnout in GTA 6. RPM is recognised
    // by its idle level and the drop after each upshift instead.
    std::snprintf(text, sizeof(text), "Drive up to 3rd gear or higher (seen: %d)", r.highest_gear_seen);
    checklist_line(r.highest_gear_seen >= 3, text);
    std::snprintf(text, sizeof(text), "Change gear 6 times, stop and go again (%d/6)", std::min(changes, 6));
    checklist_line(changes >= 6, text);
}

} // namespace

void draw_status_card(const mod::DebugState& state) {
    ImGui::SetNextWindowPos({scaled(24), scaled(24)}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.75f);
    ImGui::Begin("##status_card", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    if (state.automap_active) {
        ImGui::PushFont(theme::fonts().heading);
        ImGui::TextUnformatted(state.automap.ready_to_apply ? "Ready: open Developer > Auto-Map and pick Apply" : "Auto-mapping: drive normally");
        ImGui::PopFont();
        draw_checklist(state.automap);
    }
    if (!state.test_status.empty()) ImGui::TextUnformatted(state.test_status.c_str());
    ImGui::End();
}

} // namespace panel
