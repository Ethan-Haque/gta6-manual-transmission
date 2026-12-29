// Renders the real HUD and menu code offscreen with sample data and saves PNG files, so the
// look can be checked without the game. Usage: hud_preview [output directory] [folder with the Linux fonts]
#include "core/platform.hpp"
#include "hud/corner.hpp"
#include "hud/free_fonts.hpp"
#include "hud/gauge.hpp"
#include "hud/glyphs.hpp"
#include "hud/inputs.hpp"
#include "hud/menu_view.hpp"
#include "hud/panel.hpp"
#include "hud/theme.hpp"
#include "menu/lesson.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <vector>

using Microsoft::WRL::ComPtr;

static std::filesystem::path g_fonts; // empty: those of Windows

platform::Font platform::font(const char* file) {
    const auto path = g_fonts.empty() ? std::filesystem::path("C:\\Windows\\Fonts") / file : g_fonts / theme::free_font(file);
    if (!std::filesystem::exists(path)) return {};
    return {path.string(), {}};
}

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
    h.visible = h.drivetrain_mapped = true;
    h.gear = gear;
    h.rpm = rpm;
    h.speed = speed;
    h.max_rpm = 6000.0f;
    return h;
}

// Everything has come to rest.
gauge::Animation settled(const mod::HudState& state, const Config& config) {
    gauge::Animation animation;
    for (int i = 0; i < 100; ++i) gauge::update(state, config, animation, 0.02f);
    return animation;
}

// The gauge during a shift, frame by frame: clutch in, the other gear, the revs meet, clutch out.
mod::HudState shift_at(float t, int from, int to, float road_from, float road_to) {
    auto h = hud(from, road_from, 30.0f);
    if (t < 0.05f) return h;
    h.engagement = t < 0.40f ? 0.0f : std::min(1.0f, (t - 0.40f) / 0.1f);
    h.gear = t < 0.15f ? from : to;
    const float road = t < 0.15f ? road_from : road_to;
    h.rpm = road_from + (road_to - road_from) * std::clamp((t - 0.10f) / 0.3f, 0.0f, 1.0f);
    if (h.engagement < 0.95f) h.match_rpm = road;
    if (t >= 0.42f) { h.match = mod::Match::Perfect; h.match_age = t - 0.42f; }
    return h;
}

constexpr GaugeLook kLooks[]{GaugeLook::Modern, GaugeLook::Sport, GaugeLook::Muscle, GaugeLook::Classic, GaugeLook::Eighties,
    GaugeLook::Nineties, GaugeLook::Offroad,
    GaugeLook::Truck, GaugeLook::Bike, GaugeLook::Race, GaugeLook::Minimal};

std::vector<mod::HudState> hud_states() {
    std::vector<mod::HudState> list;
    list.push_back(hud(0, 0.17f, 0));                                       // neutral, idling
    list.push_back(hud(3, 0.62f, 24)); list.back().redline = 0.75f;         // mid-range, in a car whose dial turns red early
    list.push_back(hud(2, 0.35f, 18)); list.back().match_rpm = 0.7f; list.back().engagement = 0.1f;
    list.push_back(hud(4, 0.68f, 31)); list.back().match_rpm = 0.7f; list.back().engagement = 0.5f;
    list.push_back(hud(5, 0.95f, 55)); list.back().shift_light = true;
    list.push_back(hud(1, 0.0f, 0)); list.back().stalled = true;
    list.back().indicator_left = list.back().indicator_right = true;        // beside the widest text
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
    list.push_back(hud(0, 0.17f, 0)); list.back().handbrake = mod::HandbrakeLamp::On;
    list.back().indicator_left = true;
    list.back().message = "Handbrake on"; list.back().message_age = 0.5f;
    list.push_back(hud(2, 0.5f, 14)); list.back().handbrake = mod::HandbrakeLamp::Off;
    list.back().indicator_right = true;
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
    d.build_time = "Dec 23, 19:40:12";
    d.config_warnings = {"Unknown key 'FOO' in controls.shift_up"};
    return d;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path out = argc > 1 ? argv[1] : ".";
    if (argc > 2 && std::string(argv[2]) != "-") g_fonts = argv[2];
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) ||
        FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
            &g_device, nullptr, &g_context))) return 1;
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplDX11_Init(g_device.Get(), g_context.Get());

    const auto states = hud_states();
    const auto sheet = [&](GaugeLook look, float scale) {
        return [&states, look, scale] {
            for (int copy = 0; copy < 2; ++copy) // every state on both backgrounds
                for (std::size_t i = 0; i < states.size(); ++i) {
                    Config config = default_config();
                    config.hud.scale = scale;
                    config.hud.look = look;
                    config.hud.x = 0.01f + 0.5f * static_cast<float>(copy) + 0.122f * static_cast<float>(i % 4);
                    config.hud.y = 0.04f + 0.245f * static_cast<float>(i / 4);
                    gauge::paint(config, settled(states[i], config));
                }
        };
    };
    bool ok = true;
    for (const auto look : kLooks) {
        const std::string name = std::string("hud-") + gauge_look_name(look);
        ok &= render(out / (name + "-1080p.png"), 1920, 1080, 0.85f, sheet(look, 0.85f));
        ok &= render(out / (name + "-1440p.png"), 2560, 1440, 0.85f, sheet(look, 0.85f));
    }
    // One row for each look, a picture every 1/15 s, at 60 frames per second.
    const auto strip = [](int first, int from, int to, float road_from, float road_to) {
        return [=] {
            for (int row = 0; row < 3 && first + row < static_cast<int>(std::size(kLooks)); ++row) {
                Config config = default_config();
                config.hud.scale = 0.85f;
                config.hud.look = kLooks[first + row];
                config.hud.y = 0.08f + 0.3f * static_cast<float>(row);
                auto animation = settled(shift_at(0.0f, from, to, road_from, road_to), config);
                for (int frame = 0; frame < 52; ++frame) {
                    gauge::update(shift_at(static_cast<float>(frame) / 60.0f, from, to, road_from, road_to), config, animation, 1.0f / 60.0f);
                    if (frame % 4 != 3) continue;
                    config.hud.x = 0.005f + 0.0765f * static_cast<float>(frame / 4);
                    gauge::paint(config, animation);
                }
            }
        };
    };
    for (int first = 0; first < static_cast<int>(std::size(kLooks)); first += 3) {
        const auto number = std::to_string(first / 3 + 1);
        ok &= render(out / ("strip-up-" + number + ".png"), 2700, 1080, 0.85f, strip(first, 3, 4, 0.85f, 0.6f));
        ok &= render(out / ("strip-down-" + number + ".png"), 2700, 1080, 0.85f, strip(first, 4, 3, 0.5f, 0.72f));
    }
    // Every look on its own through a loop of driving, 60 pictures per second: hud_preview <folder> <fonts or -> film
    if (argc > 3) {
        std::vector<gauge::Animation> animations(std::size(kLooks));
        constexpr int kFrames = 300;
        for (int frame = -kFrames; frame < kFrames; ++frame) { // the first round only settles them
            const float t = static_cast<float>((frame + kFrames) % kFrames) / 60.0f;
            auto state = hud(3, 0.0f, 25.0f);
            const auto blend = [t](float from, float to, float start, float end) { return from + (to - from) * std::clamp((t - start) / (end - start), 0.0f, 1.0f); };
            // Third to the shift point, up into fourth, a while there, then a blip back into third.
            state.rpm = t < 2.0f ? blend(0.60f, 0.96f, 0.0f, 1.6f) : t < 3.4f ? blend(0.96f, 0.67f, 2.0f, 2.4f) : t < 4.6f ? blend(0.67f, 0.86f, 3.6f, 3.9f) : blend(0.86f, 0.60f, 4.6f, 5.0f);
            state.shift_light = state.rpm >= 0.92f;
            state.speed = t < 2.0f ? blend(22.0f, 35.0f, 0.0f, 1.6f) : blend(35.0f, 22.0f, 3.0f, 5.0f);
            state.gear = t >= 2.1f && t < 3.55f ? 4 : 3;
            state.handbrake = mod::HandbrakeLamp::Off;
            const bool up = t >= 1.95f && t < 2.55f, down = t >= 3.4f && t < 4.05f;
            if (up || down) {
                state.engagement = up ? blend(0.0f, 1.0f, 2.42f, 2.55f) : blend(0.0f, 1.0f, 3.92f, 4.05f);
                state.match_rpm = up ? (state.gear == 4 ? 0.67f : 0.96f) : state.gear == 3 ? 0.86f : 0.67f;
            }
            if (t >= 2.5f) { state.match = mod::Match::Perfect; state.match_age = t >= 4.0f ? t - 4.0f : t - 2.5f; }
            for (std::size_t i = 0; i < std::size(kLooks); ++i) {
                auto own = state;
                own.vehicle = i + 1;
                own.max_rpm = kLooks[i] == GaugeLook::Truck ? 2200.0f : kLooks[i] == GaugeLook::Sport ? 8000.0f : kLooks[i] == GaugeLook::Bike ? 11000.0f : 6000.0f;
                Config config = default_config();
                config.hud.scale = 1.2f;
                config.hud.look = kLooks[i];
                gauge::update(own, config, animations[i], 1.0f / 60.0f);
            }
            if (frame < 0 || frame % 2) continue;
            char name[32];
            std::snprintf(name, sizeof(name), "film-%03d.png", frame / 2);
            ok &= render(out / name, 1440, 1080, 1.2f, [&] {
                ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, {1440, 1080}, IM_COL32(38, 40, 48, 255));
                for (std::size_t i = 0; i < std::size(kLooks); ++i) {
                    Config config = default_config();
                    config.hud.scale = 1.2f;
                    config.hud.look = kLooks[i];
                    config.hud.x = (45.6f + 360.0f * static_cast<float>(i % 4)) / 1440.0f;
                    config.hud.y = (45.6f + 360.0f * static_cast<float>(i / 4)) / 1080.0f;
                    gauge::paint(config, animations[i]);
                }
            });
        }
        return ok ? 0 : 1;
    }
    // For the README: the looks, then the ring to match, the shift light and what the colours mean.
    ok &= render(out / "gauge.png", 1857, 487, 1.774f, [&] {
        const auto put = [](int i, mod::HudState state, GaugeLook look) {
            const float x = 233.0f * static_cast<float>(i % 8), y = 247.0f * static_cast<float>(i / 8);
            ImGui::GetBackgroundDrawList()->AddRectFilled({x, y}, {x + 226, y + 240}, IM_COL32(34, 34, 46, 255));
            if (look == GaugeLook::Truck) state.max_rpm = 2200.0f;
            Config config = default_config();
            config.hud.scale = 1.774f;
            config.hud.look = look;
            config.hud.x = (x + 23.4f) / 1857.0f;
            config.hud.y = (y + 30.4f) / 487.0f;
            gauge::paint(config, settled(state, config));
        };
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, {1857, 487}, IM_COL32(255, 255, 255, 255));
        for (int i = 0; i < 11; ++i) put(i, states[1], kLooks[i]);
        int place = 11;
        for (const std::size_t i : {std::size_t{2}, std::size_t{4}, std::size_t{10}, std::size_t{12}, std::size_t{13}}) put(place++, states[i], GaugeLook::Modern);
    });

    auto idle = panel_state();
    auto mapping = panel_state();
    mapping.config_warnings.clear();
    mapping.field_specs[0].clear();
    mapping.automap_active = true;
    mapping.automap.progress.idle_samples = 34;
    mapping.automap.highest_gear_seen = 2;
    mapping.automap.gear = re::AutomapPick{{}, 0.81f, 2, 3};
    const Config config = default_config(); // the shipped position
    ok &= render(out / "card-mapping.png", 1920, 1080, 1.0f, [&] {
        gauge::paint(config, settled(states[1], config));
        panel::draw_status_card(mapping);
    });

    // The in-game menu: opens it, goes through the pages behind these rows, and to the last row.
    const auto page = [&](std::vector<const char*> rows, bool pad) {
        return [rows, pad] {
            Config c = default_config();
            use_device(c, !pad);
            mod::DebugState state;
            state.version = "0.1.0";
            menu::Menu m;
            const auto tap = [&](bool menu::Input::*key) {
                menu::Input input;
                input.*key = true;
                m.update(input, 0.02f, true, c, state);
                m.update({}, 0.02f, true, c, state);
            };
            tap(&menu::Input::open_key);
            for (std::size_t i = 0; i < rows.size(); ++i) {
                for (std::size_t n = m.view(c, state).rows.size(); n > 0; --n) {
                    const auto v = m.view(c, state);
                    if (v.rows[static_cast<std::size_t>(v.cursor)].label == rows[i]) break;
                    tap(&menu::Input::down);
                }
                if (i + 1 < rows.size()) tap(&menu::Input::select);
            }
            auto view = m.view(c, state);
            view.pad = pad;
            menu_view::Animation menu_animation;
            menu_animation.shown = 1.0f;
            gauge::paint(c, settled(hud(3, 0.62f, 24), c));
            menu_view::draw(view, menu_animation);
        };
    };
    ok &= render(out / "menu-main.png", 1920, 1080, 1.0f, page({"Manual Mode"}, false));
    ok &= render(out / "menu-assists.png", 1920, 1080, 1.0f, page({"Assists", "Launch Assist"}, true));
    ok &= render(out / "menu-feel.png", 2560, 1440, 1.0f, page({"Driving Feel", "Clutch Grab Time"}, true));
    ok &= render(out / "menu-cars.png", 1920, 1080, 1.0f, page({"Cars and Engine", "Engine Braking"}, false));
    ok &= render(out / "menu-gauge.png", 1920, 1080, 1.0f, page({"Gauge", "Style"}, true));
    ok &= render(out / "menu-controls.png", 3840, 1600, 1.0f, page({"Controls", "Shift Down"}, false));
    ok &= render(out / "menu-controller.png", 1920, 1080, 1.0f, page({"Controls", "Controller Options", "Rumble"}, true));
    ok &= render(out / "menu-help.png", 1920, 1080, 1.0f, page({"How to Drive", "Shift Down"}, false));
    ok &= render(out / "menu-feedback.png", 1920, 1080, 1.0f, page({"Updates and Feedback", "Report a Problem"}, false));
    ok &= render(out / "menu-hint.png", 1920, 1080, 1.0f, [] {
        menu_view::draw_hint("Press F4, or hold View and press Y, to set up Manual Transmission.", 1.0f);
    });

    const auto lesson = [&](float x, float y, bool keyboard, menu::Lesson::Car car) {
        return [x, y, keyboard, car]() mutable {
            Config c = default_config();
            c.keyboard_active = keyboard;
            c.hud.x = x;
            c.hud.y = y;
            if (car.gear != 0) car.pedal = 1.0f - car.engagement;
            menu::Lesson l;
            if (car.speed > 0.0f) { l.update(0.1f, {1, 1.0f, 3.0f, true, 0.5f}, c); l.update(2.1f, {1, 1.0f, 3.0f}, c); }
            const auto tip = l.update(0.1f, car, c);
            auto gauge_state = hud(car.gear, 0.17f, car.speed);
            gauge_state.engagement = car.engagement;
            gauge::paint(c, settled(gauge_state, c));
            menu_view::LessonAnimation a;
            a.shown = 1.0f;
            menu_view::draw_lesson(tip, gauge::place(c), a);
        };
    };
    ok &= render(out / "lesson-keys.png", 1920, 1080, 1.0f, lesson(0.86f, 0.78f, true, {0, 0.0f}));
    ok &= render(out / "lesson-pad.png", 1920, 1080, 1.0f, lesson(0.46f, 0.78f, false, {2, 1.0f, 8.0f}));
    ok &= render(out / "lesson-left.png", 2560, 1440, 1.0f, lesson(0.0f, 0.04f, true, {1, 0.0f, 0.0f, true, 0.5f}));

    // The player's inputs, in the middle of a blipped downshift.
    const auto pressed = [&](float x, bool keyboard, bool clutch, bool with_lesson) {
        return [=] {
            Config c = default_config();
            c.keyboard_active = keyboard;
            c.hud.x = x;
            auto state = hud(3, 0.62f, 24.0f);
            state.engagement = 0.0f;
            state.match_rpm = 0.7f;
            gauge::paint(c, settled(state, c));
            mod::Inputs in;
            in.visible = true;
            in.has_clutch = clutch;
            in.clutch = 1.0f;
            in.brake = 0.35f;
            in.throttle = 0.7f;
            in.shift_down_age = 0.05f;
            in.clutch_key = keyboard ? "[LSHIFT]" : "[PAD_LB]";
            in.brake_key = keyboard ? "[S]" : "[PAD_LT]";
            in.throttle_key = keyboard ? "[W]" : "[PAD_RT]";
            in.shift_up_key = keyboard ? "[E]" : "[PAD_B]";
            in.shift_down_key = keyboard ? "[Q]" : "[PAD_X]";
            inputs::Animation animation;
            animation.shown = 1.0f;
            auto place = gauge::place(c);
            inputs::draw(in, place, animation);
            if (!with_lesson) return;
            menu::Lesson l;
            menu_view::LessonAnimation a;
            a.shown = 1.0f;
            menu_view::draw_lesson(l.update(0.1f, {1, 0.0f}, c), place, a);
        };
    };
    ok &= render(out / "inputs-pad.png", 1920, 1080, 1.0f, pressed(0.86f, false, true, false));
    ok &= render(out / "inputs-keys.png", 2560, 1440, 1.0f, pressed(0.3f, true, true, false));
    ok &= render(out / "inputs-auto.png", 1920, 1080, 1.0f, pressed(0.86f, false, false, false));
    ok &= render(out / "inputs-lesson.png", 1920, 1080, 1.0f, pressed(0.86f, false, true, true));
    ok &= render(out / "inputs-left.png", 1920, 1080, 1.0f, pressed(0.0f, true, true, true));
    keys::use_playstation_names(true);
    ok &= render(out / "inputs-ps.png", 1920, 1080, 1.0f, pressed(0.86f, false, true, false));
    keys::use_playstation_names(false);

    // Beside the game's D-pad menus, whose measured places are the boxes: {from the right, from the bottom} at 1080.
    const auto corner = [&](mod::CornerMenu menu, float scale) {
        return [menu, scale] {
            const ImVec2 screen = ImGui::GetIO().DisplaySize;
            const float u = screen.y / 1080.0f;
            const ImVec2 box = menu == mod::CornerMenu::Car ? ImVec2{463, 390} : menu == mod::CornerMenu::People ? ImVec2{168, 175}
                : menu == mod::CornerMenu::Couple ? ImVec2{260, 225} : menu == mod::CornerMenu::View ? ImVec2{230, 165}
                : menu == mod::CornerMenu::Call ? ImVec2{473, 109} : ImVec2{190, 165};
            if (menu != mod::CornerMenu::None)
                ImGui::GetBackgroundDrawList()->AddRectFilled({screen.x - box.x * u, screen.y - box.y * u}, screen, IM_COL32(200, 60, 60, 255));
            Config c = default_config();
            c.hud.scale = scale;
            auto state = hud(1, 0.17f, 0.0f);
            state.corner = menu;
            const auto animation = settled(state, c); // it has moved
            gauge::paint(c, animation);
            menu::Lesson l;
            menu_view::LessonAnimation a;
            a.shown = 1.0f;
            menu_view::draw_lesson(l.update(0.1f, {1, 0.0f}, c), gauge::place(c, animation.aside), a);
        };
    };
    // The same with the menus in the middle 16:9 of a wider screen, as LMB has them. Nothing may cover the box.
    enum class Beside { Nothing, Inputs, Lesson };
    const auto centred = [&](mod::CornerMenu menu, ImVec2 box, float scale, Beside beside) {
        return [&ok, menu, box, scale, beside, taken = 0.0f]() mutable {
            const ImVec2 screen = ImGui::GetIO().DisplaySize;
            const float u = screen.y / 1080.0f, side = corner::side(screen.x, screen.y, 1.0f), edge = screen.x - side;
            ImGui::GetBackgroundDrawList()->AddRectFilled({edge - box.x * u, screen.y - box.y * u}, {edge, screen.y}, IM_COL32(200, 60, 60, 255));
            Config c = default_config();
            c.hud.scale = scale;
            auto state = hud(1, 0.17f, 0.0f);
            state.corner = menu;
            gauge::Animation animation;
            animation.side = side;
            animation.beside = taken; // of the last frame
            for (int i = 0; i < 100; ++i) gauge::update(state, c, animation, 0.02f);
            gauge::paint(c, animation);
            auto place = gauge::place(c, animation.aside);
            inputs::Animation in;
            in.shown = 1.0f;
            mod::Inputs pressed;
            pressed.visible = pressed.has_clutch = true;
            pressed.clutch_key = "[PAD_LB]"; pressed.brake_key = "[PAD_LT]"; pressed.throttle_key = "[PAD_RT]";
            if (beside == Beside::Inputs) inputs::draw(pressed, place, in);
            menu::Lesson l;
            menu_view::LessonAnimation a;
            a.shown = 1.0f;
            if (beside == Beside::Lesson) menu_view::draw_lesson(l.update(0.1f, {1, 0.0f}, c), place, a);
            const bool settled_down = taken == place.left + a.beside;
            taken = place.left + a.beside;
            const float left = place.x - place.radius - taken, right = place.x + place.radius;
            if (settled_down && ((left < edge && right > edge - box.x * u) || right > screen.x || left < 0.0f))
                std::fprintf(stderr, "The gauge is in the way of a centred menu: %.0f to %.0f, the menu ends at %.0f.\n", left, right, edge), ok = false;
        };
    };
    ok &= render(out / "centred-car.png", 3840, 1600, 1.0f, centred(mod::CornerMenu::Car, {463, 390}, 1.0f, Beside::Nothing));
    ok &= render(out / "centred-phone.png", 3840, 1600, 1.0f, centred(mod::CornerMenu::Phone, {190, 165}, 1.0f, Beside::Nothing));
    ok &= render(out / "centred-car-large.png", 3840, 1600, 1.6f, centred(mod::CornerMenu::Car, {463, 390}, 1.6f, Beside::Nothing));
    ok &= render(out / "centred-car-inputs.png", 3840, 1600, 1.0f, centred(mod::CornerMenu::Car, {463, 390}, 1.0f, Beside::Inputs));
    ok &= render(out / "centred-car-lesson.png", 3840, 1600, 1.0f, centred(mod::CornerMenu::Car, {463, 390}, 1.0f, Beside::Lesson));
    ok &= render(out / "centred-car-superwide.png", 5120, 1440, 1.0f, centred(mod::CornerMenu::Car, {463, 390}, 1.0f, Beside::Nothing));
    ok &= render(out / "corner-none.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::None, 1.0f));
    // A text or a call with the button beside it, measured the same way: the gauge has to be clear of it without moving.
    const auto message = [&](float scale) {
        return [&, scale] {
            const ImVec2 screen = ImGui::GetIO().DisplaySize;
            const float u = screen.y / 1080.0f;
            ImGui::GetBackgroundDrawList()->AddRectFilled({screen.x - 473.0f * u, screen.y - 109.0f * u}, {screen.x - 38.0f * u, screen.y - 29.0f * u}, IM_COL32(200, 60, 60, 255));
            Config c = default_config();
            c.hud.scale = scale;
            gauge::paint(c, settled(hud(1, 0.17f, 0.0f), c));
            const auto where = gauge::place(c);
            if (where.y + where.radius > screen.y - 109.0f * u) std::fprintf(stderr, "The gauge covers the messages at size %.1f.\n", scale), ok = false;
        };
    };
    ok &= render(out / "corner-message.png", 1920, 1080, 1.0f, message(1.0f));
    ok &= render(out / "corner-message-large.png", 1920, 1080, 1.6f, message(1.6f));
    ok &= render(out / "corner-message-wide.png", 3840, 1600, 1.0f, message(1.0f));
    ok &= render(out / "corner-people.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::People, 1.0f));
    ok &= render(out / "corner-couple.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::Couple, 1.0f));
    ok &= render(out / "corner-view.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::View, 1.0f));
    ok &= render(out / "corner-phone.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::Phone, 1.0f));
    ok &= render(out / "corner-call.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::Call, 1.0f));
    ok &= render(out / "corner-phone-wide.png", 3840, 1600, 1.0f, corner(mod::CornerMenu::Phone, 1.0f));
    ok &= render(out / "corner-car.png", 1920, 1080, 1.0f, corner(mod::CornerMenu::Car, 1.0f));
    ok &= render(out / "corner-car-large.png", 1920, 1080, 1.6f, corner(mod::CornerMenu::Car, 1.6f));
    ok &= render(out / "corner-car-wide.png", 3840, 1600, 1.0f, corner(mod::CornerMenu::Car, 1.0f));

    keys::use_playstation_names(true);
    ok &= render(out / "lesson-ps.png", 1920, 1080, 1.0f, lesson(0.86f, 0.78f, false, {1, 0.0f}));
    ok &= render(out / "lesson-end.png", 1920, 1080, 1.0f, [&] {
        const Config c = default_config();
        menu::Lesson l;
        menu::Lesson::Tip tip;
        for (const auto& car : {menu::Lesson::Car{1, 1.0f, 3.0f, true, 0.5f}, menu::Lesson::Car{2, 1.0f, 8.0f}, menu::Lesson::Car{1, 1.0f, 5.0f},
                 menu::Lesson::Car{0, 0.0f, 0.0f}}) {
            l.update(0.1f, car, c);
            tip = l.update(2.1f, car, c);
        }
        menu::Lesson::Car wheel{1, 0.0f, 0.0f};
        menu::Lesson stop;
        for (const auto& car : {menu::Lesson::Car{1, 1.0f, 3.0f, true, 0.5f}, menu::Lesson::Car{2, 1.0f, 8.0f}, menu::Lesson::Car{1, 1.0f, 5.0f}}) {
            stop.update(0.1f, car, c);
            stop.update(2.1f, car, c);
        }
        menu::Lesson::Car standing{1, 0.0f, 0.0f};
        standing.pedal = 1.0f;
        menu_view::LessonAnimation first;
        first.shown = 1.0f;
        const auto below = gauge::place(c);
        menu_view::draw_lesson(stop.update(0.1f, standing, c), {below.x, below.y - 600.0f, below.radius}, first);
        wheel.layer = true;
        auto practice = l.update(0.1f, wheel, c);
        menu_view::LessonAnimation above;
        above.shown = 1.0f;
        auto place = gauge::place(c);
        menu_view::draw_lesson(practice, {place.x, place.y - 300.0f, place.radius}, above);
        wheel.weapons = true;
        l.update(0.6f, wheel, c);
        tip = l.update(2.1f, wheel, c);
        menu_view::LessonAnimation a;
        a.shown = 1.0f;
        menu_view::draw_lesson(tip, gauge::place(c), a);
        Config help = c;
        menu::Menu m;
        const auto tap = [&](bool menu::Input::*key) {
            menu::Input input;
            input.*key = true;
            m.update(input, 0.02f, true, help);
            m.update({}, 0.02f, true, help);
        };
        tap(&menu::Input::open_key);
        while (m.view(help).rows[static_cast<std::size_t>(m.view(help).cursor)].label != "How to Drive") tap(&menu::Input::down);
        tap(&menu::Input::select);
        menu_view::Animation animation;
        animation.shown = 1.0f;
        menu_view::draw(m.view(help), animation);
    });
    ok &= render(out / "menu-ps.png", 1920, 1080, 1.0f, page({"Controls", "Shift Down"}, true));
    keys::use_playstation_names(false);

    // Every picture of a key or button, as on both controllers, on dark and on light.
    ok &= render(out / "glyphs.png", 1920, 1080, 1.0f, [] {
        auto* draw = ImGui::GetForegroundDrawList();
        const auto& fonts = theme::fonts();
        for (int i = 0; i < 4; ++i) {
            keys::use_playstation_names(i % 2 == 0);
            const bool light = i >= 2;
            const float top = 20.0f + 260.0f * static_cast<float>(i);
            draw->AddRectFilled({20, top}, {1900, top + 240}, light ? IM_COL32(240, 240, 244, 255) : IM_COL32(32, 32, 44, 255));
            const glyphs::Style style{fonts.menu, fonts.menu_small, 48.0f, 1.0f, light};
            glyphs::draw(draw, 40, top + 45, "[PAD_A] [PAD_B] [PAD_X] [PAD_Y]  [PAD_LB] [PAD_RB] [PAD_LT] [PAD_RT] [PAD_LS] [PAD_RS]  "
                "[PAD_UP] [PAD_DOWN] [PAD_LEFT] [PAD_RIGHT]  [PAD_BACK] [PAD_START]", style);
            glyphs::draw(draw, 40, top + 120, "[E] [LSHIFT] [RSHIFT] [LCTRL] [F4] [ENTER] [BACKSPACE] [SPACE] [UP] [NUMPAD1]  "
                "[WHEEL_UP] [WHEEL_DOWN] [MOUSE3] [MOUSE4]", style);
            glyphs::draw(draw, 40, top + 195, "Keep [LSHIFT] held, give gas: [W]", {fonts.menu, fonts.menu_small, 34.0f, 1.0f, light});
        }
        keys::use_playstation_names(false);
    });

    // The developer pages: the rows to open on the way there, then how far to move down.
    auto scan = panel_state();
    scan.scan_active = true;
    scan.scan_count = 512;
    scan.snapshot_bytes = 90000;
    for (int i = 0; i < 40; ++i) scan.candidates.push_back({{false, 16, 0x60u + 4u * i, ValueType::F32}, 0.1 * i});
    scan.freezes.push_back({{false, 16, 0x64, ValueType::F32}, 2});
    const auto developer = [&](const mod::DebugState& state, std::vector<int> rows, int down) {
        return [&state, rows, down] {
            Config c = default_config();
            c.developer_tools = true;
            menu::Menu m;
            const auto tap = [&](bool menu::Input::*key) {
                menu::Input input;
                input.*key = true;
                m.update(input, 0.02f, true, c, state);
                m.update({}, 0.02f, true, c, state);
            };
            tap(&menu::Input::open_dev_key);
            for (const int row : rows) {
                for (int i = 0; i < row; ++i) tap(&menu::Input::down);
                tap(&menu::Input::select);
            }
            for (int i = 0; i < down; ++i) tap(&menu::Input::down);
            auto view = m.view(c, state);
            view.pad = true;
            menu_view::Animation animation;
            animation.shown = 1.0f;
            menu_view::draw(view, animation);
        };
    };
    ok &= render(out / "dev-main.png", 1920, 1080, 1.0f, developer(idle, {}, 0));
    ok &= render(out / "dev-automap.png", 1920, 1080, 1.0f, developer(mapping, {0}, 0));
    ok &= render(out / "dev-fields.png", 1920, 1080, 1.0f, developer(idle, {4}, 0));
    ok &= render(out / "dev-scanner.png", 2560, 1440, 1.0f, developer(scan, {5}, 7));
    ok &= render(out / "dev-candidates.png", 1920, 1080, 1.0f, developer(scan, {5, 2}, 25));
    ok &= render(out / "dev-candidate.png", 1920, 1080, 1.0f, developer(scan, {5, 2, 1}, 1));
    ok &= render(out / "dev-frozen.png", 1920, 1080, 1.0f, developer(scan, {6}, 0));
    ok &= render(out / "dev-diagnostics.png", 1920, 1080, 1.0f, developer(idle, {7}, 9));

    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    return ok ? 0 : 1;
}
