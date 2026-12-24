#include "hud/panel.hpp"

#include "hud/theme.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>

namespace panel {
namespace {

float scaled(float value) { return value * theme::panel_scale(ImGui::GetIO().DisplaySize.y); }

void heading(const char* text) {
    ImGui::Dummy({0, scaled(4)});
    ImGui::Separator();
    ImGui::Dummy({0, scaled(2)});
    ImGui::PushFont(theme::fonts().heading);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}

void note(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void warning(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kRed);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

// The one action that moves the player forward: white with dark text.
bool primary_button(const char* label) {
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(245, 245, 245, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 255, 255, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(205, 205, 205, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(16, 17, 19, 255));
    const bool clicked = ImGui::Button(label);
    ImGui::PopStyleColor(4);
    return clicked;
}

void status_cell(const char* label, const char* value, bool good) {
    ImGui::TableNextColumn();
    ImGui::TextDisabled("%s", label);
    const float r = scaled(4);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 c{p.x + r, p.y + ImGui::GetTextLineHeight() * 0.55f};
    if (good) ImGui::GetWindowDrawList()->AddCircleFilled(c, r, theme::kWhite);
    else ImGui::GetWindowDrawList()->AddCircle(c, r, theme::kGrey, 0, scaled(1.5f));
    ImGui::SetCursorScreenPos({p.x + r * 2 + scaled(8), p.y});
    ImGui::TextUnformatted(value);
}

void draw_status(const mod::DebugState& state) {
    const bool game = state.natives_ready && state.entity_ready;
    const bool mapped = !state.field_specs[static_cast<int>(mod::Field::Gear)].empty();
    if (!ImGui::BeginTable("status", 3, ImGuiTableFlags_SizingStretchSame)) return;
    status_cell("Game", game ? "Connected" : "Not ready", game);
    status_cell("Vehicle", !state.in_vehicle ? "On foot" : state.is_driver ? "Driving" : "Passenger",
        state.in_vehicle && state.is_driver);
    status_cell("Gearbox", mapped ? "Mapped" : "Not mapped yet", mapped);
    ImGui::EndTable();
}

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

void draw_automap_details(const re::AutomapResult& r) {
    if (!ImGui::TreeNode("Details")) return;
    ImGui::Text("Recording %.0f s, %zu samples. Candidates left: gear %zu, rpm %zu, clutch %zu",
        r.progress.seconds, r.progress.samples, r.progress.gear_candidates, r.progress.rpm_candidates,
        r.progress.clutch_candidates);
    if (ImGui::BeginTable("picks", 4, ImGuiTableFlags_BordersInnerH)) {
        auto pick = [](const char* name, const std::optional<re::AutomapPick>& p) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(name);
            ImGui::TableNextColumn();
            if (!p) { ImGui::TextDisabled("not found yet"); return; }
            ImGui::TextUnformatted(format_field_spec(p->spec).c_str());
            ImGui::TableNextColumn(); ImGui::Text("score %.2f", p->score);
            ImGui::TableNextColumn(); ImGui::Text("now %.3g", p->value);
        };
        pick("gear", r.gear);
        pick("next_gear", r.next_gear);
        for (const auto& copy : r.gear_copies) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextDisabled("gear copy");
            ImGui::TableNextColumn(); ImGui::TextUnformatted(format_field_spec(copy).c_str());
        }
        pick("rpm", r.rpm);
        pick(r.clutch && r.clutch_inverted ? "clutch (0 = engaged)" : "clutch", r.clutch);
        pick("throttle", r.throttle);
        ImGui::EndTable();
    }
    ImGui::TreePop();
}

void draw_automap(const mod::DebugState& state) {
    heading("Auto-map");
    if (!state.automap_active) {
        note("Finds gear, RPM and clutch by watching the car while you drive on the game's automatic box. "
             "Get in a car, click Start, close this panel from the menu and follow the checklist. Takes about a minute.");
        if (!state.vehicle_object) ImGui::TextUnformatted("Get in a car as the driver first.");
        if (primary_button("Start auto-map")) mod::automap_start();
        return;
    }
    const auto& r = state.automap;
    draw_checklist(r);
    draw_automap_details(r);
    ImGui::BeginDisabled(!r.ready_to_apply);
    if (primary_button("Apply")) mod::automap_apply();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Apply anyway") && r.gear) mod::automap_apply();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) mod::automap_stop();
}

// Takes effect while dragging, so it can be tuned by ear; written to mt.ini on release.
void draw_feel() {
    heading("Feel");
    static mod::Feel feel;
    static bool dragging{};
    if (!dragging) {
        const auto c = mod::config_copy();
        feel = {c.clutch_button_time, c.clutch_sync_time, c.flywheel, c.rev_rise_time, c.rev_fall_time, c.coast_sound,
                c.engine_inertia, c.stall_lurch, c.downshift_time, c.drift_momentum};
    }
    bool changed = false, released = false;
    dragging = false;
    const auto slider = [&](const char* label, float& value, float low, float high) {
        ImGui::SetNextItemWidth(scaled(320));
        changed |= ImGui::SliderFloat(label, &value, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        dragging |= ImGui::IsItemActive();
        released |= ImGui::IsItemDeactivatedAfterEdit();
    };
    slider("Clutch button release (s)", feel.clutch_button_time, 0.0f, 0.5f);
    slider("Clutch catch (s)", feel.clutch_sync_time, 0.05f, 0.6f);
    slider("Lurch when stalling", feel.stall_lurch, 1.0f, 5.0f);
    slider("Engine weight pulling away", feel.engine_inertia, 0.1f, 0.8f);
    slider("Downshift lurch", feel.flywheel, 1.0f, 5.0f);
    slider("Downshift drag (s)", feel.downshift_time, 0.1f, 0.8f);
    slider("Drift momentum", feel.drift_momentum, 0.0f, 1.0f);
    slider("Free revs up (s)", feel.rev_rise_time, 0.1f, 1.0f);
    slider("Free revs down (s)", feel.rev_fall_time, 0.3f, 3.0f);
    slider("Engine sound coasting in gear", feel.coast_sound, 0.0f, 1.0f);
    note("For the times, lower is quicker. A heavier engine lurches longer before it dies. The lurch is for downshifts without a blip. Free revs are in neutral or with the clutch in. "
         "Coasting sound 0 is the game's own.");
    if (changed || released) mod::set_feel(feel, released);
}

void draw_tests(const mod::DebugState& state) {
    heading("Engine test and recording");
    if (!state.test_status.empty()) {
        ImGui::TextUnformatted(state.test_status.c_str());
        if (ImGui::Button("Stop")) mod::test_stop();
        return;
    }
    note("Engine test: park on flat, open ground with the engine running, then hands off for about "
         "20 seconds. The car revs, rolls back a little and may spin its wheels.");
    if (ImGui::Button("Engine test")) mod::engine_test_start();
    ImGui::SameLine();
    if (ImGui::Button("Record 30 s of driving")) mod::record_start();
}

void draw_diagnostics(const mod::DebugState& state) {
    ImGui::Text("Natives: %s (%zu)   Vehicle resolver: %s   ECS types: %u",
        state.natives_ready ? "ready" : "NOT READY", state.handler_count,
        state.entity_ready ? "ok" : "MISSING", state.component_types);
    ImGui::Text("Object: 0x%llX   Speed: %.1f m/s", static_cast<unsigned long long>(state.vehicle_object), state.speed);
    ImGui::Text("Neutral/clutch cuts drive with: %s", state.drive_cut.c_str());
    ImGui::TextWrapped("Engine: %s", state.engine.c_str());
}

void field_hint(mod::Field field) {
    switch (field) {
    case mod::Field::Gear: ImGui::TextDisabled("u8/i8/i32. 1st at a standstill; scan Equal 1, drive to 2nd, Equal 2..."); break;
    case mod::Field::NextGear: ImGui::TextDisabled("Like gear, but changes a moment before gear does."); break;
    case mod::Field::Rpm: ImGui::TextDisabled("f32 ~0.2 idle, rises with throttle in neutral/standstill (Increased/Decreased)."); break;
    case mod::Field::Clutch: ImGui::TextDisabled("f32 0..1, drops briefly during each automatic shift."); break;
    case mod::Field::TopGear: ImGui::TextDisabled("u8, constant per car (often 5-6); try Equal 6 in a sports car."); break;
    case mod::Field::Throttle: ImGui::TextDisabled("f32 0..1, follows your throttle input; cuts drive if no clutch."); break;
    }
}

void draw_fields(const mod::DebugState& state) {
    if (!ImGui::BeginTable("fields", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg)) return;
    ImGui::TableSetupColumn("Field", ImGuiTableColumnFlags_WidthFixed, scaled(80));
    ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, scaled(150));
    ImGui::TableSetupColumn("Live value", ImGuiTableColumnFlags_WidthFixed, scaled(100));
    ImGui::TableSetupColumn("How to find it");
    ImGui::TableHeadersRow();
    for (int i = 0; i < mod::kFieldCount; ++i) {
        const auto field = static_cast<mod::Field>(i);
        ImGui::PushID(i);
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); ImGui::TextUnformatted(mod::field_name(field));
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(state.field_specs[i].empty() ? "-" : state.field_specs[i].c_str());
        if (!state.field_specs[i].empty()) { ImGui::SameLine(); if (ImGui::SmallButton("x")) mod::clear_field(field); }
        ImGui::TableNextColumn();
        if (state.field_known[i]) ImGui::Text("%.4g", state.field_values[i]); else ImGui::TextDisabled("-");
        ImGui::TableNextColumn();
        ImGui::PushTextWrapPos(0.0f);
        field_hint(field);
        ImGui::PopTextWrapPos();
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void draw_scanner(const mod::DebugState& state) {
    static int type_index = 6;
    static const char* const types[] = {"u8", "i8", "u16", "i16", "u32", "i32", "f32"};
    static float a = 1.0f, b = 0.0f;
    if (!state.vehicle_object) ImGui::TextDisabled("Get in a car as the driver to scan.");
    ImGui::SetNextItemWidth(scaled(80));
    ImGui::Combo("type", &type_index, types, IM_ARRAYSIZE(types));
    ImGui::SameLine();
    if (ImGui::Button("New scan")) mod::scan_start(static_cast<ValueType>(type_index));
    ImGui::SameLine();
    if (ImGui::Button("Clear")) mod::scan_clear();
    ImGui::SameLine();
    ImGui::Text("candidates: %zu   (%zu KB scanned)", state.scan_count, state.snapshot_bytes / 1024);

    if (state.scan_active) {
        if (ImGui::Button("Changed")) mod::scan_filter(re::Filter::Changed);
        ImGui::SameLine(); if (ImGui::Button("Unchanged")) mod::scan_filter(re::Filter::Unchanged);
        ImGui::SameLine(); if (ImGui::Button("Increased")) mod::scan_filter(re::Filter::Increased);
        ImGui::SameLine(); if (ImGui::Button("Decreased")) mod::scan_filter(re::Filter::Decreased);
        ImGui::SetNextItemWidth(scaled(130)); ImGui::InputFloat("a", &a, 1.0f, 0.1f, "%.3g");
        ImGui::SameLine(); ImGui::SetNextItemWidth(scaled(130)); ImGui::InputFloat("b", &b, 1.0f, 0.1f, "%.3g");
        ImGui::SameLine(); if (ImGui::Button("Equal a")) mod::scan_filter(re::Filter::Equal, a);
        ImGui::SameLine(); if (ImGui::Button("Between a..b")) mod::scan_filter(re::Filter::Between, a, b);

        if (ImGui::BeginTable("candidates", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                {0, scaled(240)})) {
            ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, scaled(150));
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, scaled(90));
            ImGui::TableSetupColumn("Actions");
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < state.candidates.size(); ++i) {
                const auto& c = state.candidates[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(format_field_spec(c.spec).c_str());
                ImGui::TableNextColumn(); ImGui::Text("%.4g", c.value);
                ImGui::TableNextColumn();
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {scaled(7), 0});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {scaled(6), scaled(6)});
                if (ImGui::SmallButton("Freeze")) mod::freeze(c.spec, c.value);
                for (int f = 0; f < mod::kFieldCount; ++f) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton(mod::field_name(static_cast<mod::Field>(f))))
                        mod::assign_field(static_cast<mod::Field>(f), c.spec);
                }
                ImGui::PopStyleVar(2);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (state.scan_count > state.candidates.size())
            ImGui::TextDisabled("Showing the first %zu; narrow the scan further.", state.candidates.size());
    }
}

void draw_freezes(const mod::DebugState& state) {
    if (state.freezes.empty()) ImGui::TextDisabled("Freeze a candidate to test it: e.g. freeze a gear guess at 2 and drive.");
    for (std::size_t i = 0; i < state.freezes.size(); ++i) {
        const auto& f = state.freezes[i];
        ImGui::PushID(static_cast<int>(1000 + i));
        float value = static_cast<float>(f.value);
        ImGui::SetNextItemWidth(scaled(160));
        if (ImGui::InputFloat(format_field_spec(f.spec).c_str(), &value, 1.0f, 0.1f, "%.4g"))
            mod::freeze(f.spec, value);
        ImGui::SameLine();
        if (ImGui::SmallButton("Unfreeze")) mod::unfreeze(i);
        ImGui::PopID();
    }
}

} // namespace

void draw(const mod::DebugState& state) {
    // Text grows with the game window, so a new resolution needs a new panel size too.
    static float placed_scale{};
    const auto when = placed_scale == scaled(1) ? ImGuiCond_FirstUseEver : ImGuiCond_Always;
    placed_scale = scaled(1);
    ImGui::SetNextWindowSize({scaled(820), scaled(780)}, when);
    ImGui::SetNextWindowPos({scaled(40), scaled(40)}, when);
    if (!ImGui::Begin("Developer Panel", nullptr, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    draw_status(state);
    for (const auto& text : state.config_warnings) warning(text.c_str());
    draw_automap(state);
    draw_feel();
    draw_tests(state);

    heading("Advanced");
    if (ImGui::Button("Reload mt.ini")) mod::reload_config();
    if (ImGui::CollapsingHeader("Diagnostics")) draw_diagnostics(state);
    if (ImGui::CollapsingHeader("Drivetrain fields")) draw_fields(state);
    if (ImGui::CollapsingHeader("Value scanner (manual mapping)")) draw_scanner(state);
    if (ImGui::CollapsingHeader("Frozen values (written every frame)")) draw_freezes(state);
    ImGui::End();
}

void draw_status_card(const mod::DebugState& state) {
    if (!state.automap_active && state.test_status.empty()) return;
    ImGui::SetNextWindowPos({scaled(24), scaled(24)}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.75f);
    ImGui::Begin("##status_card", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    if (state.automap_active) {
        ImGui::PushFont(theme::fonts().heading);
        ImGui::TextUnformatted(state.automap.ready_to_apply ? "Ready: open the developer panel and click Apply" : "Auto-mapping: drive normally");
        ImGui::PopFont();
        draw_checklist(state.automap);
    }
    if (!state.test_status.empty()) ImGui::TextUnformatted(state.test_status.c_str());
    ImGui::End();
}

} // namespace panel
