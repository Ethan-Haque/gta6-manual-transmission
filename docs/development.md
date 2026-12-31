# Development

Building the mod and finding your way in the source. The [architecture](../README.md#architecture) is in the README.

- [Build](#build): [Windows](#windows) · [Linux](#linux)
- While you work: [Install your build](#install-your-build) · [Hot reload](#hot-reload) · [Developer pages](#developer-pages) ·
  [Gauge and menu without the game](#gauge-and-menu-without-the-game)
- [Source layout](#source-layout) · [When manual mode is off](#when-manual-mode-is-off) · [Releases](#releases)
- Pages of their own: [Test driver](test-driver.md) · [Reverse engineering](reverse-engineering.md) · [Mapping the game](mapping.md)

## Build

CMake 3.24 or newer; it fetches Dear ImGui, and MinHook on Windows.

### Windows

Needs Visual Studio 2022 (or Build Tools) with the C++ desktop workload.

```
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

The output is in `build/Release/`: `GTA6-Manual-Transmission.dll`, which is the mod, and `mt-inject.exe` for [hot reload](#hot-reload) (keep them together).

### Linux

Needs GCC 11 or newer.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
cmake --install build --prefix dist
```

The mod is then the folder `dist/gta6-manual-transmission`. Put it into PengVIn's mods folder [by hand](../README.md#linux). The tests load the real
library into a stand-in for PengVIn and the game (`tests/pengvin_host_test.cpp`).

## Install your build

On Windows, close the game and run:

```
cmake --build build --config Release --target install_mod
```

It copies the mod into the `mods` folder of every runner it finds in the usual place. For other folders set `VODKA_DIR`, `VODKA_CONTINUED_DIR`,
`DARNER_DIR`, `LARP_DIR`, `LMB_DIR` or `VICTORY_DIR` when configuring CMake. `install_mod_vodka`, `install_mod_vodka_continued`,
`install_mod_darner`, `install_mod_larp`, `install_mod_lmb` and `install_mod_victory` install for one runner only.

## Hot reload

Windows only; PengVIn keeps a mod until the game ends. With the game running, this builds the mod and swaps it
in, also when the runner loaded it from `mods`:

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
[Mapping the game](mapping.md) explains how to use them after a game update.

## Gauge and menu without the game

On Windows:

```
cmake --build build --config Release --target hud_preview
build/Release/hud_preview <existing folder>
```

This runs the real drawing code with sample data and saves PNG files. The pictures in the README come from it.
`hud_preview <folder> - film` also saves 150 frames of every look during an upshift and a downshift, for a video at 30 frames per second.

## Source layout

Everything that decides how the car drives is kept free of game and system code, so that it can be unit tested. Such files are marked *pure*.

**The mod**
```
src/mod.*                   glue: tick, commands, published state
src/config.*                mt.ini load/save (pure)
src/dev_state.hpp           what the developer pages show and ask for
src/dllmain.cpp             the DLL's entry on Windows
src/core/                   log, ini files, byte patterns, memory, fault guard
src/core/platform.hpp       what differs between Windows and Linux: clock, files, fonts
src/core/web.hpp            web requests and opening pages, for the update check and the menu
src/core/update.*           versions, and the pages on GitHub (pure)
```

**How it drives**: `src/trans/`, all pure
```
gearbox.*                   the gearbox state machine
pedals.*                    what gas and brake the game is given
drive_input.hpp             what the vehicle simulation is told the driver does
clutch.hpp                  the player's clutch combined with the game's own
launch.hpp                  engine and clutch while pulling away, stalling
downshift.hpp               engine and clutch after a downshift, rev matching
free_rev.hpp                the engine in neutral or with the clutch in
engine_brake.hpp            engine off the gas
slide.hpp                   engine off the gas in a drift
starter.hpp                 the starter motor
gear_hold.hpp               holds a gear in the game's gearbox
tyres.hpp                   how much of the clutch's torque the tyres take
handbrake.hpp               the handbrake, also of the cars you got out of
parking.hpp                 keeps a standing car still
getting_out.hpp             when the player's keys are for walking again
left_steering.hpp           straightens the wheels of a car you got out of
at_wheel.hpp                whether the player or somebody else drives
theft.hpp                   leaves a car that has to be stolen to the game
not_driven.hpp              leaves planes, helicopters and boats to the game
limited.hpp                 gears of vehicles whose engine is not known
character.*                 the kinds of cars, and which one a car is
car_catalog.*               the kinds of the known models
car_feel.hpp                what that makes of the player's settings
gear_set.hpp                the gears of real boxes, fitted to the game's cars
redline.hpp                 where the red of a car's dial begins
engine_sound.hpp            how much load the engine sound hears
rumble.hpp                  what the controller's motors tell
trigger_feel.hpp            what a DualSense's gas trigger tells
```

**In the game**: `src/game/`
```
natives.*                   native calls by hash + per-frame game-thread hook
patterns.hpp                the code that is hooked, as byte patterns
hooks.hpp                   puts hooks into the game's code and takes them out, all at once
hook_switch.hpp             when to do that as manual mode goes on and off (pure)
physics_hook.*              the game's clutch, engine and wheels, hooked in its physics steps
pad_hook.*                  the controller as the game reads it
trigger_effects.hpp         a DualSense's gas trigger, on PengVIn
entity.*                    vehicle resolver and ECS component lookup
drivetrain.*                read/write mapped fields, memory snapshots
game_state.*                in the world or in a menu
pause_gate.hpp              tells a paused game from a slow frame (pure)
control_gate.hpp            whether the game has the controls, and how slow time is (pure)
spawn.*                     makes cars, for the test driver only
```

**Input, menu and drawing**
```
src/input/input.*           keyboard + controller, edge detection, clutch ramp
src/input/keys.*            the names of keys and buttons (pure)
src/input/device.hpp        keyboard or controller: which one drives (pure)
src/input/pad_router.*      what the game gets to see of the controller (pure)
src/input/view_layer.hpp    View held for the game's own buttons (pure)
src/input/dpad_hold.hpp     which of the D-pad's menus the game shows (pure)
src/input/corner_signals.hpp which of them the game was told to show, by its own actions (pure)
src/input/runner_keys.hpp   which keys the runners turn into which buttons (pure)
src/input/key_route.hpp     whether keys come through the pad, and which to keep from a game that reads them itself (pure)
src/input/wheel.*           the mouse wheel, taken from the runner's raw input

src/menu/menu.*             the in-game menu: pages, navigation (pure)
src/menu/pages.hpp          what its pages are made with
src/menu/lesson.*           the tips of the first drive (pure)
src/menu/dev_pages.cpp      its developer pages: auto-map, scanner, recordings (pure)

src/hud/overlay.*           what is drawn: gauge, menu, tip, status card
src/hud/renderer.hpp        draws ImGui into the game's frame
src/hud/renderer_dx12.cpp   on Windows, by hooking Present
src/hud/gauge.*             driving HUD: its place, movement and notices
src/hud/gauge_looks.*       the looks of the gauge
src/hud/inputs.*            the pedals and shift buttons beside the gauge
src/hud/look.hpp            which look a vehicle gets by itself (pure)
src/hud/motion.hpp          easing, springs and the mark of the revs to match (pure)
src/hud/menu_view.*         look of the in-game menu
src/hud/glyphs.*            pictures of keys and controller buttons
src/hud/panel.*             status card while a mapping, test or recording runs
src/hud/theme.*             shared colours, fonts and ImGui style
src/hud/free_fonts.hpp      the fonts inside the Linux version
src/hud/hdr.hpp             colours for an HDR10 frame (pure)
src/hud/stretch.hpp         how much wider the window shows the frame (pure)
```

**Systems and tools**
```
src/platform/windows/       the Windows side: MinHook, key state, start
src/platform/pengvin/       the PengVIn version: entry, hooks, natives, pads, keys, drawing
src/injector/               mt-inject
src/re/                     value scanner and auto-mapper used to find fields (pure)
src/dev/                    the test driver inside the mod: scripts, driving, recording

cmake/                      the targets of each version
tests/                      unit tests (ctest)
tests/pengvin_host_test.cpp a make-believe PengVIn and game for the Linux library
tests/darner_input_tests.cpp the pad hook on a make-believe Darner
tools/drive/                the test driver from outside: scripts, figures, films
tools/hud_preview.cpp       renders the HUD and menu to PNG without the game
tools/capture_audio.cpp     records the game's sound for films
tools/pengvin_catalog.py    writes catalog.json for PengVIn's Mod Browser
tools/release.py            releases a version everywhere
```

## When manual mode is off

On Windows the mod then takes its driving and mouse wheel hooks out of the game's code. Only what the menu needs stays: the script
update, the drawing, the controller, and one physics hook that tells when the game is paused. On PengVIn the hooks stay and do nothing.

## Releases

`tools/release.py` does all of a release. Write what changed for players into a file, commit everything on `develop`, and run:

```sh
python tools/release.py 0.1.6 notes.md --dry-run
python tools/release.py 0.1.6 notes.md --tested "Tested live in the title on PengVIn."
```

It sets the version, merges `develop` into `main` once the checks pass, tags the merge, adds the notes to the release and sends the update to
[PengVIn's community catalog](https://git.gtahub.st/pengvin-community/pengvin-community-mods), whose maintainers merge it. If it stops, run it again:
it goes on where it was. The rest of this section is what happens behind it.

GitHub Actions builds and tests both versions on every push. Pushing a tag such as `v0.1.0` also publishes a release with the DLL and a zip for
each system. Raise the version in the first lines of `CMakeLists.txt` before: a tag that does not match it is not released. The log, the
properties of the DLL and `mod.toml` take it from there.

The release then commits `catalog.json` to `main` (`tools/pengvin_catalog.py`). PengVIn's Mod Browser installs and updates the mod from it. That
only works while the repository is public, and only for the zip of that release: never replace the file in a release, its checksum would not match.
