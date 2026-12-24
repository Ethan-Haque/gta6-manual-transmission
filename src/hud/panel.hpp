#pragma once

#include "mod.hpp"

// The small status card shown while driving during a mapping, test or recording.
namespace panel {

void draw_status_card(const mod::DebugState& state);

} // namespace panel
