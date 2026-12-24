// Renders the real HUD and panel code offscreen with sample data and saves PNG files, so the
// look can be checked without the game. Usage: hud_preview [output directory]
#include "hud/gauge.hpp"
#include "hud/menu_view.hpp"
#include "hud/panel.hpp"
#include "hud/theme.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_internal.h>

#include <cstdio>
#include <filesystem>
#include <functional>
#include <vector>

using Microsoft::WRL::ComPtr;

// The panel's commands do nothing here.
namespace mod {
const char* field_name(Field field) {
    static const char* const names[] = {"gear", "next_gear", "rpm", "clutch", "top_gear", "throttle"};
    return names[static_cast<int>(field)];
}
void scan_start(ValueType) {}
void scan_filter(re::Filter, double, double) {}
void scan_clear() {}
void freeze(const FieldSpec&, double) {}
void unfreeze(std::size_t) {}
void assign_field(Field, const FieldSpec&) {}
void clear_field(Field) {}
void reload_config() {}
void automap_start() {}
void automap_stop() {}
void automap_apply() {}
void record_start() {}
void engine_test_start() {}
void set_feel(const Feel&, bool) {}
Config config_copy() { return {}; }
void test_stop() {}
} // namespace mod

namespace {

ComPtr<ID3D11Device> g_device;
ComPtr<ID3D11DeviceContext> g_context;

bool save_png(const std::filesystem::path& path, UINT width, UINT height, const D3D11_MAPPED_SUBRESOURCE& map) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGR, map.RowPitch,
            map.RowPitch * height, static_cast<BYTE*>(map.pData), &bitmap))) return false;
    return SUCCEEDED(frame->WriteSource(bitmap.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

bool render(const std::filesystem::path& path, UINT width, UINT height, float hud_scale, const std::function<void()>& scene) {
    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> texture, staging;
    ComPtr<ID3D11RenderTargetView> target;
    if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &texture)) ||
        FAILED(g_device->CreateRenderTargetView(texture.Get(), nullptr, &target))) return false;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &staging))) return false;

    auto& io = ImGui::GetIO();
    io.DisplaySize = {static_cast<float>(width), static_cast<float>(height)};
    io.DeltaTime = 0.02f;
    if (theme::update(io.DisplaySize.y, hud_scale)) ImGui_ImplDX11_InvalidateDeviceObjects();
    for (int i = 0; i < 3; ++i) { // windows need a few frames to settle their size
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        // Left half: night. Right half: bright sky, the hardest case for white text.
        auto* back = ImGui::GetBackgroundDrawList();
        const float w = io.DisplaySize.x, h = io.DisplaySize.y;
        back->AddRectFilledMultiColor({0, 0}, {w / 2, h}, IM_COL32(28, 30, 44, 255), IM_COL32(50, 44, 60, 255), IM_COL32(70, 62, 60, 255), IM_COL32(38, 38, 42, 255));
        back->AddRectFilledMultiColor({w / 2, 0}, {w, h}, IM_COL32(150, 200, 240, 255), IM_COL32(190, 220, 245, 255), IM_COL32(245, 235, 215, 255), IM_COL32(235, 225, 205, 255));
        scene();
        ImGui::Render();
        g_context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
    g_context->CopyResource(staging.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(g_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map))) return false;
    const bool saved = save_png(path, width, height, map);
    g_context->Unmap(staging.Get(), 0);
    std::printf("%s %s\n", saved ? "saved" : "FAILED", path.string().c_str());
    return saved;
}

mod::HudState hud(int gear, float rpm, float speed) {
    mod::HudState h;
    h.visible = h.manual_enabled = h.drivetrain_mapped = true;
    h.gear = gear;
    h.rpm = rpm;
    h.speed = speed;
    h.max_rpm = 6000.0f;
    return h;
}

std::vector<mod::HudState> hud_states() {
    std::vector<mod::HudState> list;
    list.push_back(hud(0, 0.17f, 0));                                       // neutral, idling
    list.push_back(hud(3, 0.62f, 24));                                      // mid-range
    list.push_back(hud(2, 0.35f, 18)); list.back().match_rpm = 0.7f; list.back().engagement = 0.1f;
    list.push_back(hud(4, 0.68f, 31)); list.back().match_rpm = 0.7f; list.back().engagement = 0.5f;
    list.push_back(hud(5, 0.95f, 55)); list.back().shift_light = true;
    list.push_back(hud(1, 0.0f, 0)); list.back().stalled = true;
    list.back().message = "STALLED  -  clutch in + start"; list.back().message_age = 0.5f;
    list.push_back(hud(0, 0.0f, 12)); list.back().drivetrain_mapped = false; list.back().max_rpm = -1;
    list.push_back(hud(-1, 0.4f, 2)); list.back().max_rpm = -1;             // maximum RPM unknown
    list.push_back(hud(10, 0.8f, 92)); list.back().max_rpm = 8500;
    list.back().message = "Clutch!"; list.back().message_age = 1.75f;
    list.push_back(hud(6, 0.5f, 60)); list.back().max_rpm = 14000;
    list.push_back(hud(3, 0.7f, 27)); list.back().match = mod::Match::Perfect; list.back().match_age = 0.1f;
    list.push_back(hud(3, 0.72f, 27)); list.back().match = mod::Match::Good; list.back().match_age = 0.1f;
    list.push_back(hud(3, 0.5f, 27)); list.back().match = mod::Match::RevsLow; list.back().match_age = 0.1f;
    list.push_back(hud(3, 0.9f, 27)); list.back().match = mod::Match::RevsHigh; list.back().match_age = 0.1f;
    return list;
}

mod::DebugState panel_state() {
    mod::DebugState d;
    d.natives_ready = d.entity_ready = d.in_vehicle = d.is_driver = true;
    d.handler_count = 6812;
    d.component_types = 412;
    d.vehicle_object = 0x1F2A4C3D000;
    d.drive_cut = "physics";
    d.engine = "3177 rpm (idle 1000, max 6000), clutch 1.00, game's clutch 0.95, type 1";
    d.field_specs[0] = "c16+0xD4:i32";
    d.field_known[0] = true;
    d.field_values[0] = 3;
    d.config_warnings = {"Unknown key 'FOO' in controls.shift_up"};
    return d;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path out = argc > 1 ? argv[1] : ".";
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) ||
        FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
            &g_device, nullptr, &g_context))) return 1;
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplDX11_Init(g_device.Get(), g_context.Get());

    const auto states = hud_states();
    const auto sheet = [&](float scale) {
        return [&states, scale] {
            for (int copy = 0; copy < 2; ++copy) // every state on both backgrounds
                for (std::size_t i = 0; i < states.size(); ++i) {
                    Config config = default_config();
                    config.hud.scale = scale;
                    config.hud.x = 0.01f + 0.5f * static_cast<float>(copy) + 0.122f * static_cast<float>(i % 4);
                    config.hud.y = 0.04f + 0.245f * static_cast<float>(i / 4);
                    gauge::Animation animation;
                    animation.shown = 1.0f;
                    gauge::draw(states[i], config, animation);
                }
        };
    };
    bool ok = render(out / "hud-1080p.png", 1920, 1080, 0.85f, sheet(0.85f));
    ok &= render(out / "hud-1440p.png", 2560, 1440, 0.85f, sheet(0.85f));

    auto idle = panel_state();
    auto mapping = panel_state();
    mapping.config_warnings.clear();
    mapping.field_specs[0].clear();
    mapping.automap_active = true;
    mapping.automap.progress.idle_samples = 34;
    mapping.automap.highest_gear_seen = 2;
    mapping.automap.gear = re::AutomapPick{{}, 0.81f, 2, 3};
    const Config config = default_config(); // the shipped position
    const auto in_game = [&](bool open, const mod::DebugState& state) {
        return [&config, &states, &state, open] {
            gauge::Animation animation;
            animation.shown = 1.0f;
            gauge::draw(states[1], config, animation);
            if (open) panel::draw(state);
            else panel::draw_status_card(state);
        };
    };
    ok &= render(out / "panel-idle.png", 1920, 1080, 1.0f, in_game(true, idle));
    ok &= render(out / "panel-mapping.png", 1920, 1080, 1.0f, in_game(true, mapping));
    ok &= render(out / "card-mapping.png", 1920, 1080, 1.0f, in_game(false, mapping));
    ok &= render(out / "panel-1440p.png", 2560, 1440, 1.0f, in_game(true, idle));

    // The in-game menu: each page, with the keyboard and the controller, and the tip.
    const auto page = [&](int index, bool pad) {
        return [&, index, pad] {
            Config c = default_config();
            c.enabled = true;
            menu::Menu m;
            const auto tap = [&](bool menu::Input::*key) {
                menu::Input input;
                input.*key = true;
                m.update(input, 0.02f, true, c);
                m.update({}, 0.02f, true, c);
            };
            tap(&menu::Input::open_key);
            for (int i = 0; i < index; ++i) tap(&menu::Input::down);
            if (index >= 4) { tap(&menu::Input::select); tap(&menu::Input::down); }
            auto view = m.view(c);
            view.pad = pad;
            menu_view::Animation menu_animation;
            menu_animation.shown = 1.0f;
            gauge::Animation animation;
            animation.shown = 1.0f;
            gauge::draw(states[1], c, animation);
            menu_view::draw(view, menu_animation);
        };
    };
    ok &= render(out / "menu-main.png", 1920, 1080, 1.0f, page(0, false));
    ok &= render(out / "menu-feel.png", 2560, 1440, 1.0f, page(4, true));
    ok &= render(out / "menu-gauge.png", 1920, 1080, 1.0f, page(5, true));
    ok &= render(out / "menu-controls.png", 3840, 1600, 1.0f, page(6, false));
    ok &= render(out / "menu-hint.png", 1920, 1080, 1.0f, [] {
        menu_view::draw_hint("Press F4, or hold RB + D-pad down, to set up Manual Transmission.", 1.0f);
    });

    // Every Advanced section open, scrolled to the end.
    auto advanced = panel_state();
    advanced.scan_active = true;
    advanced.scan_count = 512;
    advanced.snapshot_bytes = 90000;
    for (int i = 0; i < 8; ++i) advanced.candidates.push_back({{false, 16, 0x60u + 4u * i, ValueType::F32}, 0.1 * i});
    advanced.freezes.push_back({{false, 16, 0xD4, ValueType::I32}, 2});
    ok &= render(out / "panel-advanced.png", 1920, 1080, 1.0f, [&] {
        if (auto* window = ImGui::FindWindowByName("Developer Panel")) {
            for (const char* name : {"Diagnostics", "Drivetrain fields", "Value scanner (manual mapping)",
                     "Frozen values (written every frame)"}) window->StateStorage.SetInt(window->GetID(name), 1);
            window->Scroll.y = window->ScrollMax.y;
        }
        ImGui::SetNextWindowSize({820, 1020});
        panel::draw(advanced);
    });

    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    return ok ? 0 : 1;
}
