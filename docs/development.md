# Development

For Windows. The Linux version is built as described in [PengVIn](pengvin.md#build).

## Build

Needs Visual Studio 2022 (or Build Tools) with the C++ desktop workload, and CMake 3.24 or newer. CMake fetches MinHook and Dear ImGui.

```
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

The output is in `build/Release/`: `gta6_mt.dll` and `mt-inject.exe` (keep them together).

## Install your build

Close the game and run:

```
cmake --build build --config Release --target install_mod
```

It copies the mod into the `mods` folder of every runner it finds in the usual place. For other folders set `VODKA_DIR`, `LARP_DIR`, `LMB_DIR` or
`VICTORY_DIR` when configuring CMake. `install_mod_vodka`, `install_mod_larp`, `install_mod_lmb` and `install_mod_victory` install for one runner
only.

## Hot reload

With the game running, this builds the mod and swaps it in, also when the runner loaded it from `mods`:

```
cmake --build build --config Release --target reload
```

The old one stays in until the build has succeeded. The game gets a copy of the DLL, so it never blocks a build. The file in `mods` is not
changed: run `install_mod` to keep the new version for the next start, which works with the game open after a reload.

`mt-inject` does the steps without building. It is a tool for development and not part of the releases, since the runners load the mod themselves:

| Command | What it does |
|---|---|
| `mt-inject` or `mt-inject attach [pid]` | loads the DLL beside it into the game |
| `mt-inject detach [pid]` | unloads the mod |
| `mt-inject reload [pid]` | swaps the loaded mod for the DLL beside it |
| `mt-inject list` | lists the running runners |

If it fails with error 5, the game runs as administrator (a launcher started that way passes it on). Run `mt-inject` as administrator too, or start
the runner without it.

## Developer pages

`developer_tools = true` in `mt.ini` adds the **Developer** pages to the menu: mapping, recordings, a value scanner and diagnostics. In a car,
**View + Menu** opens them directly, or a key set as `toggle_panel`. The **Diagnostics** page shows when the running DLL was built.
[Reverse engineering](reverse-engineering.md) explains how to use them after a game update.

## See the gauge and menu without the game

```
cmake --build build --config Release --target hud_preview
build/Release/hud_preview <existing folder>
```

This runs the real drawing code with sample data and saves PNG files. The pictures in the README come from it.
`hud_preview <folder> - film` also saves 150 frames of every look during an upshift and a downshift, for a video at 30 frames per second.

## Source layout

Everything that decides how the car drives is kept free of game and Windows code, so that it can be unit tested. The files marked *pure* are.

```
src/mod.*                  glue: tick, commands, published state
src/config.*               mt.ini load/save (pure)

src/trans/gearbox.*        the gearbox state machine (pure, as all of trans/)
src/trans/launch.hpp       engine and clutch while pulling away, stalling
src/trans/downshift.hpp    engine and clutch after a downshift, rev matching
src/trans/slide.hpp        engine off the gas in a drift
src/trans/handbrake.hpp    the handbrake, also of the cars you got out of
src/trans/parking.hpp      keeps a standing car still
src/trans/limited.hpp      gears of vehicles whose engine is not known
src/trans/car_feel.hpp     bigger engines are heavier
src/trans/rumble.hpp       what the controller's motors tell

src/game/natives.*         native calls by hash + per-frame game-thread hook
src/game/hooks.hpp         puts hooks into the game's code and takes them out, all at once
src/game/hook_switch.hpp   when to do that as manual mode goes on and off (pure)
src/game/physics_hook.*    the game's clutch, engine and wheels, hooked in its physics steps
src/game/pad_hook.*        the controller as the game reads it
src/game/entity.*          vehicle resolver and ECS component lookup
src/game/drivetrain.*      read/write mapped fields, memory snapshots
src/game/game_state.*      in the world or in a menu (physics stand still while paused)

src/input/*                keyboard + controller, edge detection, clutch ramp
src/input/pad_router.*     what the game gets to see of the controller (pure)
src/input/runner_keys.hpp  which keys the runners turn into which buttons (pure)
src/input/wheel.*          the mouse wheel, taken from the runner's raw input

src/menu/menu.*            the in-game menu: pages, navigation (pure)
src/menu/lesson.*          the tips of the first drive (pure)
src/menu/dev_pages.cpp     its developer pages: auto-map, scanner, recordings (pure)

src/hud/renderer_dx12.*    draws ImGui into the game's frame by hooking Present
src/hud/overlay.*          what is drawn: gauge, menu, tip, status card
src/hud/gauge.*            driving HUD: its place, movement and notices
src/hud/gauge_looks.*      the looks of the gauge
src/hud/motion.hpp         easing, springs and the mark of the revs to match (pure)
src/hud/look.hpp           which look a vehicle gets by itself (pure)
src/hud/menu_view.*        look of the in-game menu
src/hud/glyphs.*           pictures of keys and controller buttons
src/hud/panel.*            status card while a mapping, test or recording runs
src/hud/theme.*            shared colours, fonts and ImGui style

src/re/*                   value scanner and auto-mapper used to find fields (pure)
src/core/platform.hpp      what differs between Windows and Linux: clock, files, fonts
src/platform/windows/      its Windows side: MinHook, key state, start
src/platform/pengvin/      the PengVIn version: entry, hooks, natives, pads, keys, drawing
src/injector/main.cpp      mt-inject

cmake/                     the targets of each version
tests/                     unit tests (ctest)
tests/pengvin_host_test.cpp  a make-believe PengVIn and game for the Linux library
tools/hud_preview.cpp      renders the HUD and menu to PNG without the game
```

## Releases

GitHub Actions builds and tests both versions on every push. Pushing a tag such as `v0.1.0` also publishes a release with the DLL and a zip for
each system. Raise the version in the first lines of `CMakeLists.txt` before: a tag that does not match it is not released. The log, the
properties of the DLL and `mod.toml` take it from there.
