#pragma once

struct ImVec2;

// Draws Dear ImGui into the frame the game is about to show. On Windows (renderer_dx12.cpp) by hooking DXGI's
// Present in this process, on PengVIn (src/platform/pengvin/renderer.cpp) in its overlay callback.
// The hook uses the game's own window, swap chain and command queue, and keeps no reference to
// any of them between frames, so resizing and frame generation switching chains need no care.
namespace renderer {

struct Callbacks {
    bool (*wanted)();                  // is there anything to draw? Otherwise the frame is left alone
    // Between frames, with the size of the layout and how much wider than the frame it is (stretch.hpp); true if the fonts changed.
    bool (*prepare)(const ImVec2&, float stretch);
    void (*draw)();                    // between NewFrame and Render
    float (*hdr_nits)();
};

// On Windows after MinHook is initialized and once the game runs: it creates a small device of its own to find
// DXGI's functions, which must not happen while the game is still building its pipelines.
bool install(const Callbacks& callbacks);
// False means a call may still be in flight: keep the DLL loaded.
bool uninstall();

} // namespace renderer
