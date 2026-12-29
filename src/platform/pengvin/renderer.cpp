#include "hud/renderer.hpp"

#include "core/log.hpp"
#include "core/platform.hpp"
#include "platform/pengvin/host.hpp"

#include <imgui.h>

#include <algorithm>
#include <vector>

namespace renderer {
namespace {

Callbacks g_callbacks{};
bool g_enabled{};

// Only touched by the thread that draws PengVIn's overlay.
std::uint32_t g_fonts{}; // canvas with the font texture, 0 for none
bool g_failed{};
double g_last_time{};
std::vector<pengvin_mesh_vertex_t> g_vertices;
std::vector<std::uint32_t> g_indices;

bool upload_fonts(const pengvin_overlay_t& o) {
    unsigned char* pixels{};
    int width{}, height{};
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    if (g_fonts) o.canvas_destroy(o.ctx, g_fonts);
    g_fonts = o.canvas_create(o.ctx, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    const auto stride = static_cast<std::uint32_t>(width) * 4u;
    const auto status = g_fonts ? o.canvas_update(o.ctx, g_fonts, pixels, std::size_t{stride} * static_cast<std::size_t>(height), stride) : -1;
    mtlog::writef("Gauge: %.0f x %.0f, font texture %d x %d (%s): canvas %u, status %d.", o.width, o.height, width, height,
        ImGui::GetIO().Fonts->Fonts[0]->GetDebugName(), g_fonts, status);
    if (!g_fonts) return false;
    ImGui::GetIO().Fonts->SetTexID(static_cast<ImTextureID>(g_fonts));
    return true;
}

void draw_lists(const pengvin_overlay_t& o, const ImDrawData& data) {
    for (const ImDrawList* list : data.CmdLists) {
        g_vertices.clear();
        for (const auto& v : list->VtxBuffer) {
            const auto c = ImGui::ColorConvertU32ToFloat4(v.col);
            g_vertices.push_back({v.pos.x, v.pos.y, v.uv.x, v.uv.y, c.x, c.y, c.z, c.w});
        }
        for (const auto& command : list->CmdBuffer) {
            if (command.UserCallback || !command.ElemCount) continue;
            const float left = std::max(command.ClipRect.x, 0.0f), top = std::max(command.ClipRect.y, 0.0f);
            const float right = std::min(command.ClipRect.z, o.width), bottom = std::min(command.ClipRect.w, o.height);
            if (right <= left || bottom <= top) continue;
            g_indices.clear();
            for (unsigned int i = 0; i < command.ElemCount; ++i)
                g_indices.push_back(command.VtxOffset + list->IdxBuffer[static_cast<int>(command.IdxOffset + i)]);
            o.push_clip(o.ctx, left, top, right - left, bottom - top);
            o.draw_mesh(o.ctx, static_cast<std::uint32_t>(command.GetTexID()), g_vertices.data(), g_vertices.size(),
                g_indices.data(), g_indices.size());
            o.pop_clip(o.ctx);
        }
    }
}

} // namespace

bool install(const Callbacks& callbacks) {
    g_callbacks = callbacks;
    g_enabled = true;
    return true;
}

bool uninstall() {
    g_enabled = false;
    return true;
}

} // namespace renderer

namespace pengvin {

void draw(const pengvin_overlay_t* surface) {
    using namespace renderer;
    if (!g_enabled || g_failed || surface->width < 1.0f || surface->height < 1.0f) return;
    if (surface->size < sizeof(pengvin_overlay_t)) {
        g_failed = true;
        mtlog::write("Gauge: this PengVIn cannot draw meshes.");
        return;
    }
    if (!g_callbacks.wanted()) return;
    if (!ImGui::GetCurrentContext()) {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    }
    auto& io = ImGui::GetIO();
    io.DisplaySize = {surface->width, surface->height};
    const double now = platform::seconds();
    io.DeltaTime = g_last_time != 0.0 ? std::clamp(static_cast<float>(now - g_last_time), 0.0001f, 0.1f) : 1.0f / 60.0f;
    g_last_time = now;
    if (g_callbacks.prepare(io.DisplaySize, 1.0f) || !g_fonts) {
        if (!upload_fonts(*surface)) {
            g_failed = true;
            return;
        }
    }
    ImGui::NewFrame();
    g_callbacks.draw();
    ImGui::Render();
    draw_lists(*surface, *ImGui::GetDrawData());
}

} // namespace pengvin
