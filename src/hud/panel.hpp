#pragma once

#include "mod.hpp"

// The F8 setup panel, and the small status card shown while driving during a mapping or test.
namespace panel {

void draw(const mod::DebugState& state);
void draw_status_card(const mod::DebugState& state);

} // namespace panel
