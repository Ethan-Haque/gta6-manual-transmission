#pragma once

namespace mod {

// Loads the settings, waits for the game and installs the hooks. `unload_event` ends the wait.
bool start(void* unload_event);
bool stop(); // undoes start(); false means the DLL must stay loaded

} // namespace mod
