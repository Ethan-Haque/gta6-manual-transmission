#include "hud/overlay.hpp"

#include "config.hpp"
#include "core/log.hpp"
#include "mod.hpp"
#include "trans/gearbox.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <dwmapi.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <optional>
#include <thread>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace overlay {
namespace {

constexpr wchar_t kClassName[] = L"gta6_mt_overlay";
constexpr LONG kClickThrough = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
// Interactive without focus: clicks reach the panel while the game keeps the keyboard and keeps running.
constexpr LONG kInteractiveNoFocus = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
constexpr LONG kInteractiveFocus = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW;

std::thread g_thread;
std::atomic<bool> g_running{};
std::atomic<bool> g_panel{};
std::atomic<bool> g_started_ok{};
HWND g_window{};
HWND g_game_window{};

ID3D11Device* g_device{};
ID3D11DeviceContext* g_context{};
IDXGISwapChain* g_swap_chain{};
ID3D11RenderTargetView* g_target{};

// ---------- window / device ----------

struct FindGame {
    DWORD pid;
    HWND best;
    LONG best_area;
};

BOOL CALLBACK find_game_window(HWND window, LPARAM parameter) {
    auto* find = reinterpret_cast<FindGame*>(parameter);
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    if (pid != find->pid || window == g_window || !IsWindowVisible(window)) return TRUE;
    RECT rect{};
    GetClientRect(window, &rect);
    const LONG area = (rect.right - rect.left) * (rect.bottom - rect.top);
    if (area > find->best_area) { find->best = window; find->best_area = area; }
    return TRUE;
}

void create_target() {
    ID3D11Texture2D* back{};
    if (SUCCEEDED(g_swap_chain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}

void release_target() {
    if (g_target) { g_target->Release(); g_target = nullptr; }
}

bool create_device(HWND window) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, &desc, &g_swap_chain, &g_device, &level, &g_context))) return false;
    create_target();
    return true;
}

void destroy_device() {
    release_target();
    if (g_swap_chain) { g_swap_chain->Release(); g_swap_chain = nullptr; }
    if (g_context) { g_context->Release(); g_context = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (g_panel.load() && ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) return TRUE;
    switch (message) {
    case WM_SIZE:
        if (g_device && wparam != SIZE_MINIMIZED) {
            release_target();
            g_swap_chain->ResizeBuffers(0, LOWORD(lparam), HIWORD(lparam), DXGI_FORMAT_UNKNOWN, 0);
            create_target();
        }
        return 0;
    case WM_CLOSE:
        return 0; // only stop() closes it
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

void apply_interactivity(bool interactive, bool take_focus) {
    SetWindowLongW(g_window, GWL_EXSTYLE,
        !interactive ? kClickThrough : take_focus ? kInteractiveFocus : kInteractiveNoFocus);
    SetLayeredWindowAttributes(g_window, 0, 255, LWA_ALPHA);
    if (interactive && take_focus) {
        SetForegroundWindow(g_window);
    } else if (!interactive && take_focus && g_game_window) {
        SetForegroundWindow(g_game_window);
    }
}

// The panel key is read here, not in the game tick, so it works even if the game stops
// ticking while it is not focused.
bool panel_key_pressed(const Config& config) {
    static bool previous = false;
    bool held = false;
    for (const auto& b : config.bindings.toggle_panel)
        if (b.kind == keys::Kind::Key && (GetAsyncKeyState(b.code) & 0x8000)) held = true;
    const bool pressed = held && !previous;
    previous = held;
    DWORD pid{};
    const HWND foreground = GetForegroundWindow();
    return pressed && foreground && GetWindowThreadProcessId(foreground, &pid) && pid == GetCurrentProcessId();
}

// Keeps the overlay on top of the game's client area; hidden when the game is not in front.
void track_game_window() {
    if (!g_game_window || !IsWindow(g_game_window)) {
        FindGame find{GetCurrentProcessId(), nullptr, 0};
        EnumWindows(find_game_window, reinterpret_cast<LPARAM>(&find));
        g_game_window = find.best;
    }
    const HWND foreground = GetForegroundWindow();
    const bool show = g_game_window && (foreground == g_game_window || foreground == g_window);
    if (!show) {
        if (IsWindowVisible(g_window)) ShowWindow(g_window, SW_HIDE);
        return;
    }
    RECT client{};
    GetClientRect(g_game_window, &client);
    POINT origin{0, 0};
    ClientToScreen(g_game_window, &origin);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    RECT current{};
    GetWindowRect(g_window, &current);
    if (current.left != origin.x || current.top != origin.y || current.right - current.left != width ||
        current.bottom - current.top != height || !IsWindowVisible(g_window)) {
        SetWindowPos(g_window, HWND_TOPMOST, origin.x, origin.y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

// ---------- drawing ----------

ImU32 rpm_color(float rpm, bool shift_light) {
    if (shift_light) return IM_COL32(255, 60, 60, 255);
    if (rpm > 0.75f) return IM_COL32(255, 190, 40, 255);
    return IM_COL32(80, 220, 120, 255);
}

void draw_hud(const mod::HudState& hud, const Config& config) {
    if (!hud.visible) return;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float s = config.hud.scale * (screen.y / 1080.0f);
    const ImVec2 size{220.0f * s, 120.0f * s};
    const ImVec2 p{screen.x * config.hud.x, screen.y * config.hud.y};
    auto* draw = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();

    draw->AddRectFilled(p, {p.x + size.x, p.y + size.y}, IM_COL32(10, 12, 16, 170), 10.0f * s);

    // Gear letter, flashing red at the shift point.
    const bool flash = hud.shift_light && std::fmod(ImGui::GetTime(), 0.2) < 0.1;
    const ImU32 gear_color = hud.stalled ? IM_COL32(150, 150, 150, 255)
        : flash ? IM_COL32(255, 60, 60, 255) : IM_COL32(255, 255, 255, 255);
    draw->AddText(font, 72.0f * s, {p.x + 16.0f * s, p.y + 8.0f * s}, gear_color, trans::gear_label(hud.gear));

    // Speed.
    char text[64];
    std::snprintf(text, sizeof(text), "%.0f km/h", hud.speed * 3.6f);
    draw->AddText(font, 22.0f * s, {p.x + 100.0f * s, p.y + 18.0f * s}, IM_COL32(220, 220, 220, 255), text);
    if (!hud.drivetrain_mapped) {
        draw->AddText(font, 14.0f * s, {p.x + 100.0f * s, p.y + 46.0f * s}, IM_COL32(255, 190, 40, 255), "not mapped: F8");
    } else if (hud.stalled) {
        draw->AddText(font, 18.0f * s, {p.x + 100.0f * s, p.y + 46.0f * s}, IM_COL32(255, 80, 80, 255), "STALLED");
    }

    if (hud.engine_rpm >= 0.0f) {
        std::snprintf(text, sizeof(text), "%.0f rpm", hud.engine_rpm);
        draw->AddText(font, 18.0f * s, {p.x + 100.0f * s, p.y + 65.0f * s}, IM_COL32(220, 220, 220, 255), text);
    }

    // RPM bar.
    const ImVec2 bar{p.x + 14.0f * s, p.y + 88.0f * s};
    const float bar_w = size.x - 28.0f * s;
    draw->AddRectFilled(bar, {bar.x + bar_w, bar.y + 12.0f * s}, IM_COL32(50, 50, 55, 255), 3.0f * s);
    draw->AddRectFilled(bar, {bar.x + bar_w * hud.rpm, bar.y + 12.0f * s}, rpm_color(hud.rpm, hud.shift_light), 3.0f * s);
    const float redline = bar.x + bar_w * config.gearbox.shift_light_rpm;
    draw->AddLine({redline, bar.y - 2.0f * s}, {redline, bar.y + 14.0f * s}, IM_COL32(255, 60, 60, 200), 2.0f * s);

    // Rev-match target: bring the bar to this mark, then release the clutch.
    if (hud.match_rpm >= 0.0f) {
        const float x = bar.x + bar_w * std::min(hud.match_rpm, 1.0f);
        const ImU32 color = std::fabs(hud.rpm - hud.match_rpm) < 0.06f ? IM_COL32(80, 230, 120, 255) : IM_COL32(255, 255, 255, 255);
        draw->AddRectFilled({x - 2.0f * s, bar.y - 5.0f * s}, {x + 2.0f * s, bar.y + 15.0f * s}, color, 1.0f * s);
    }

    // Clutch engagement: thin bar under the RPM bar.
    draw->AddRectFilled({bar.x, bar.y + 18.0f * s}, {bar.x + bar_w * hud.engagement, bar.y + 22.0f * s},
        IM_COL32(90, 160, 255, 220), 2.0f * s);

    // Notices fade out after two seconds.
    if (!hud.message.empty() && hud.message_age < 2.0f) {
        const int alpha = static_cast<int>(255.0f * (1.0f - hud.message_age / 2.0f));
        draw->AddText(font, 20.0f * s, {p.x, p.y - 28.0f * s}, IM_COL32(255, 255, 255, alpha), hud.message.c_str());
    }
}

void checklist_line(bool done, const char* text) {
    ImGui::TextColored(done ? ImVec4(0.4f, 0.9f, 0.5f, 1) : ImVec4(0.8f, 0.8f, 0.8f, 1), "%s %s", done ? "[x]" : "[ ]", text);
}

void draw_automap_checklist(const re::AutomapResult& r) {
    const auto& p = r.progress;
    char text[160];
    std::snprintf(text, sizeof(text), "Sit still, idle a few seconds (%zu/20)", p.idle_samples);
    checklist_line(p.idle_samples >= 20, text);
    // No "rev in place" step: brake + throttle is a burnout in GTA 6. RPM is recognised
    // by its idle level and the drop after each upshift instead.
    std::snprintf(text, sizeof(text), "Drive up to 3rd gear or higher (seen: %d)", r.highest_gear_seen);
    checklist_line(r.highest_gear_seen >= 3, text);
    std::snprintf(text, sizeof(text), "Gear changes: %d/6 (stop and go again)", r.gear ? r.gear->changes : 0);
    checklist_line(r.gear && r.gear->changes >= 6, text);
}

void draw_automap_hud(const mod::DebugState& state) {
    if (!state.automap_active || g_panel.load()) return;
    ImGui::SetNextWindowPos({20, 20}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("##automap", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::TextUnformatted("Auto-mapping the gearbox (drive normally)");
    draw_automap_checklist(state.automap);
    if (state.automap.ready_to_apply)
        ImGui::TextColored({0.4f, 0.9f, 0.5f, 1}, "Ready: press F8 and click Apply");
    ImGui::End();
}

void draw_test_hud(const mod::DebugState& state) {
    if (state.test_status.empty() || g_panel.load()) return;
    ImGui::SetNextWindowPos({20, 20}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("##test", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::TextUnformatted(state.test_status.c_str());
    ImGui::End();
}

void draw_test_section(const mod::DebugState& state) {
    if (!ImGui::CollapsingHeader("Engine test and recording", ImGuiTreeNodeFlags_DefaultOpen)) return;
    if (!state.test_status.empty()) {
        ImGui::TextUnformatted(state.test_status.c_str());
        if (ImGui::Button("Stop")) mod::test_stop();
        return;
    }
    ImGui::TextWrapped("Engine test: park on flat, open ground with the engine running, then hands off for about "
                       "20 seconds. The car revs, rolls back a little and may spin its wheels.");
    if (ImGui::Button("Engine test")) mod::engine_test_start();
    ImGui::SameLine();
    if (ImGui::Button("Record 30 s of driving")) mod::record_start();
}

void draw_automap_section(const mod::DebugState& state) {
    if (!ImGui::CollapsingHeader("Auto-map (recommended)", ImGuiTreeNodeFlags_DefaultOpen)) return;
    if (!state.automap_active) {
        ImGui::TextWrapped("Finds gear, RPM and clutch by watching the car while you drive on the game's "
                           "automatic box. Get in a car, click Start, close this panel (F8) and follow the "
                           "checklist. Takes about a minute.");
        if (!state.vehicle_object) ImGui::TextColored({1, 0.7f, 0.2f, 1}, "Get in a car as the driver first.");
        if (ImGui::Button("Start auto-map")) mod::automap_start();
        return;
    }
    const auto& r = state.automap;
    ImGui::Text("Recording %.0f s, %zu samples. Candidates left: gear %zu, rpm %zu, clutch %zu",
        r.progress.seconds, r.progress.samples, r.progress.gear_candidates, r.progress.rpm_candidates,
        r.progress.clutch_candidates);
    draw_automap_checklist(r);
    auto pick = [](const char* name, const std::optional<re::AutomapPick>& p) {
        if (p) ImGui::Text("%-9s %-14s score %.2f  now %.3g", name, format_field_spec(p->spec).c_str(), p->score, p->value);
        else ImGui::TextDisabled("%-9s not found yet", name);
    };
    pick("gear", r.gear);
    pick("next_gear", r.next_gear);
    for (const auto& copy : r.gear_copies) ImGui::Text("  copy    %s", format_field_spec(copy).c_str());
    pick("rpm", r.rpm);
    pick("clutch", r.clutch);
    if (r.clutch && r.clutch_inverted) ImGui::TextDisabled("          (inverted: 0 = engaged)");
    pick("throttle", r.throttle);
    if (!r.ready_to_apply) ImGui::BeginDisabled();
    if (ImGui::Button("Apply")) mod::automap_apply();
    if (!r.ready_to_apply) ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Apply anyway") && r.gear) mod::automap_apply();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) mod::automap_stop();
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

void draw_panel() {
    const auto state = mod::debug_state();
    ImGui::SetNextWindowSize({760, 640}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({40, 40}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("GTA 6 Manual Transmission - setup  (F8 to close)")) {
        ImGui::End();
        return;
    }

    ImGui::Text("Natives: %s (%zu)   Vehicle resolver: %s   ECS types: %u",
        state.natives_ready ? "ready" : "NOT READY", state.handler_count,
        state.entity_ready ? "ok" : "MISSING", state.component_types);
    ImGui::Text("In vehicle: %s   Driver: %s   Object: 0x%llX   Speed: %.1f m/s",
        state.in_vehicle ? "yes" : "no", state.is_driver ? "yes" : "no",
        static_cast<unsigned long long>(state.vehicle_object), state.speed);
    for (const auto& warning : state.config_warnings) ImGui::TextColored({1, 0.7f, 0.2f, 1}, "%s", warning.c_str());
    if (ImGui::Button("Reload mt.ini")) mod::reload_config();
    ImGui::SameLine();
    ImGui::Text("Neutral/clutch cuts drive with: %s", state.drive_cut.c_str());
    ImGui::Text("Engine: %s", state.engine.c_str());

    draw_automap_section(state);
    draw_test_section(state);

    if (ImGui::CollapsingHeader("Drivetrain fields", ImGuiTreeNodeFlags_DefaultOpen) &&
        ImGui::BeginTable("fields", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Field", ImGuiTableColumnFlags_WidthFixed, 80);
        ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, 150);
        ImGui::TableSetupColumn("Live value", ImGuiTableColumnFlags_WidthFixed, 100);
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
            ImGui::TableNextColumn(); field_hint(field);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (ImGui::CollapsingHeader("Value scanner (manual mapping)")) {
        static int type_index = 6;
        static const char* const types[] = {"u8", "i8", "u16", "i16", "u32", "i32", "f32"};
        static float a = 1.0f, b = 0.0f;
        if (!state.vehicle_object) ImGui::TextColored({1, 0.7f, 0.2f, 1}, "Get in a car as the driver to scan.");
        ImGui::SetNextItemWidth(80);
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
            ImGui::SetNextItemWidth(130); ImGui::InputFloat("a", &a, 1.0f, 0.1f, "%.3g");
            ImGui::SameLine(); ImGui::SetNextItemWidth(130); ImGui::InputFloat("b", &b, 1.0f, 0.1f, "%.3g");
            ImGui::SameLine(); if (ImGui::Button("Equal a")) mod::scan_filter(re::Filter::Equal, a);
            ImGui::SameLine(); if (ImGui::Button("Between a..b")) mod::scan_filter(re::Filter::Between, a, b);

            if (ImGui::BeginTable("candidates", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                    {0, 240})) {
                ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, 150);
                ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 90);
                ImGui::TableSetupColumn("Actions");
                ImGui::TableHeadersRow();
                for (std::size_t i = 0; i < state.candidates.size(); ++i) {
                    const auto& c = state.candidates[i];
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(format_field_spec(c.spec).c_str());
                    ImGui::TableNextColumn(); ImGui::Text("%.4g", c.value);
                    ImGui::TableNextColumn();
                    if (ImGui::SmallButton("Freeze")) mod::freeze(c.spec, c.value);
                    for (int f = 0; f < mod::kFieldCount; ++f) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton(mod::field_name(static_cast<mod::Field>(f))))
                            mod::assign_field(static_cast<mod::Field>(f), c.spec);
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (state.scan_count > state.candidates.size())
                ImGui::TextDisabled("Showing the first %zu; narrow the scan further.", state.candidates.size());
        }
    }

    if (ImGui::CollapsingHeader("Frozen values (written every frame)", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (state.freezes.empty()) ImGui::TextDisabled("Freeze a candidate to test it: e.g. freeze a gear guess at 2 and drive.");
        for (std::size_t i = 0; i < state.freezes.size(); ++i) {
            const auto& f = state.freezes[i];
            ImGui::PushID(static_cast<int>(1000 + i));
            float value = static_cast<float>(f.value);
            ImGui::SetNextItemWidth(160);
            if (ImGui::InputFloat(format_field_spec(f.spec).c_str(), &value, 1.0f, 0.1f, "%.4g"))
                mod::freeze(f.spec, value);
            ImGui::SameLine();
            if (ImGui::SmallButton("Unfreeze")) mod::unfreeze(i);
            ImGui::PopID();
        }
    }
    ImGui::End();
}

// ---------- thread ----------

void run() {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);
    g_window = CreateWindowExW(kClickThrough, kClassName, L"GTA6 MT overlay", WS_POPUP,
        0, 0, 640, 480, nullptr, nullptr, instance, nullptr);
    if (!g_window) {
        mtlog::write("Overlay window could not be created.");
        g_running = false;
        return;
    }
    SetLayeredWindowAttributes(g_window, 0, 255, LWA_ALPHA);
    const MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(g_window, &margins);
    if (!create_device(g_window)) {
        mtlog::write("Overlay D3D11 device could not be created.");
        DestroyWindow(g_window);
        UnregisterClassW(kClassName, instance);
        g_window = nullptr;
        g_running = false;
        return;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX11_Init(g_device, g_context);
    g_started_ok = true;
    mtlog::write("Overlay started.");

    bool interactive = false;
    while (g_running.load()) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        track_game_window();
        const auto config = mod::config_copy();
        if (panel_key_pressed(config)) g_panel = !g_panel.load();
        const bool want_panel = g_panel.load();
        if (want_panel != interactive) {
            interactive = want_panel;
            apply_interactivity(interactive, config.panel_takes_focus);
        }
        if (!IsWindowVisible(g_window)) {
            Sleep(50);
            continue;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        draw_hud(mod::hud_state(), config);
        const auto debug = mod::debug_state();
        draw_automap_hud(debug);
        draw_test_hud(debug);
        if (interactive) draw_panel();
        ImGui::Render();

        const float clear[4] = {0, 0, 0, 0};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swap_chain->Present(1, 0);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroy_device();
    DestroyWindow(g_window);
    UnregisterClassW(kClassName, instance);
    g_window = nullptr;
    mtlog::write("Overlay stopped.");
}

} // namespace

bool start() {
    if (g_running.load()) return true;
    g_running = true;
    g_started_ok = false;
    g_thread = std::thread(run);
    for (int i = 0; i < 100 && g_running.load() && !g_started_ok.load(); ++i) Sleep(20);
    return g_started_ok.load();
}

void stop() {
    g_running = false;
    if (g_thread.joinable()) g_thread.join();
}

bool panel_open() noexcept { return g_panel.load(); }
void set_panel_open(bool open) noexcept { g_panel.store(open); }

} // namespace overlay
