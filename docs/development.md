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

## Test driver

The mod can drive the car itself, the same way every time, and measure it. That shows what a change did better than two drives by hand. It works
the controller where the game reads it, so clutch, shifts and pedals take the same way through the mod as a player's. Only for the Windows
runners, and only with `developer_tools = true`. The releases are built without it (`-DMT_TEST_DRIVER=OFF`), a build of your own has it.
The tools need Python 3; films also need ffmpeg.

1. Save the game. Sit in a car with manual mode on.
2. `python tools/drive/mt_drive.py go straight` takes the car to the drag strip of Gellhorn Raceway, where the scripts start: flat, straight and
   walled off, the same for every car. The car is repaired and put back there before each run. The place is past the start line, as standing before
   it starts the game's time trial. `mark <name>` keeps a place of your own, and `go` takes the car to it from anywhere.
3. `python tools/drive/mt_drive.py suite --label before`
4. Change the mod, `cmake --build build --config Release --target reload`, and `suite --label after`.
5. `python tools/drive/mt_drive.py compare before after` lists what changed by more than the runs differ among themselves.

`mt_drive.py spawn <car>` makes a car at the strip and puts you into it, `mt_drive.py cars [<class or name>]` lists them (`tools/drive/cars.txt`).
The car you came in is set aside behind the start, in the other lane. The game deletes none of them on request; it clears them itself
once you are far away. `mt_drive.py clear` puts all of them behind the start, and `spawn` takes one from there if it can.
A run at a place starts only when no vehicle stands in the lane, and ends as `crashed` once the car hits something or the
police are after you: they drive into the lane. During a set of runs they ignore you, until a minute after the last one.

**Touch the stick, a pedal or a driving key and the car is yours again.** It also stops when the game is paused or not in front.
`run <script>` drives one script, `path <name>` records a way to follow, `tools/drive/analyze.py <file>` reads any telemetry file. Results go to
`out/drive/`, the recordings beside `mt.ini`.

Scripts are in `tools/drive/scripts/`:

```
name upshift
place straight            ; optional: where to start
hold heading              ; or: hold nothing, or: follow <path>
device controller         ; or keyboard: with the settings of that one (its keys themselves are not tested)
step first: clutch out, gas 1 until wheel > 85% max 12
step to2:   gas 0, clutch in, up until gear = 2 max 1
```

| Part | Words |
|---|---|
| Actions | `gas 0..1`, `gas match` (revs as the road asks for), `gas match 88%` (missed on purpose), `revs 3000` or `revs 45%`, `speed <m/s>`, `speed path`, `brake 0..1`, `clutch in`/`out`, `up`, `down`, `gear R`/`N`/`1`.., `start`, `handbrake on`/`off`, `steer -1..1`, `steer auto`, `look -1..1` (camera, down to up) |
| Conditions | `time`, `rpm`, `wheel` (revs the road asks for), `speed`, `gear`, `stalled`, `clutch` (pedal 0..1), `done` (of the path), with `>`, `<` or `=`, joined by `and` |

What a step does not mention stays as it was. A step whose condition is not met within `max` seconds ends the run as failed.

**Tuning the feel.** `mt_drive.py fleet [<car>,...] --set feel --label before` drives a set of scripts in each of eight very different cars.
`--resume` leaves out what the label has already. `mt_drive.py table before-emperor after-emperor` puts what tells about the feel side by side:
how long the clutch slips, the lowest revs as a share of idle, the hardest pull in g, jolts against a car that rolls freely, speed gained off
the gas, and the surge after an upshift. The sets are in `SETS`, the figures in `TABLE`. `mt_drive.py measure <label>` works them out again from
kept recordings after a change to `analyze.py`.

The game makes about 100 cars this way, then refuses more (`the game refused the car`): they stay until it is started anew.

High-end cars (`TRACKED`) come last and briefly: their trackers call the police about 35 s after they were made, and only the player can lose
them. With a wanted level nothing is driven.

**Redlines.** In first person, `tools/drive/find_redline.py look <car>,...` puts pictures of the dials of each car into `out/redline/look/`, with the engine's
maximum in `engines.json`. For dials that sit too low for it, the script `look-lower` tilts the camera further. The red is read by eye and goes into the last column of `src/trans/car_catalog.cpp`; it may be more than the engine reaches.
`collect` and `search` look for such a number in the car's memory instead (`mt_drive.py dump <name>`); there was none, see
[the dials](reverse-engineering.md#the-dials-in-the-cabin).

`tools/drive/film.py` films such a drive, only the game's window and the game's sound, and cuts the takes by the names of the steps. It needs
`cmake --build build --config Release --target capture_audio`.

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
src/trans/tyres.hpp        how much of the clutch's torque the tyres take
src/trans/slide.hpp        engine off the gas in a drift
src/trans/engine_brake.hpp engine off the gas everywhere else
src/trans/handbrake.hpp    the handbrake, also of the cars you got out of
src/trans/theft.hpp        leaves a car that has to be stolen to the game
src/trans/at_wheel.hpp     whether the player or somebody else drives
src/trans/parking.hpp      keeps a standing car still
src/trans/left_steering.hpp straightens the wheels of a car you got out of
src/trans/limited.hpp      gears of vehicles whose engine is not known
src/trans/character.*      the kinds of cars, and which one a car is
src/trans/car_catalog.*    the kinds of the known models
src/trans/car_feel.hpp     what that makes of the player's settings
src/trans/gear_set.hpp     the gears of real boxes, fitted to the game's cars
src/trans/redline.hpp      where the red of a car's dial begins
src/trans/rumble.hpp       what the controller's motors tell
src/trans/trigger_feel.hpp what a DualSense's gas trigger tells

src/game/control_gate.hpp  whether the game has the controls, and how slow time is (pure)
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

src/dev/drive_script.*     the test driver's scripts (pure)
src/dev/driver.*           drives a car through one (pure)
src/dev/session.*          connects it to the game: requests, places, recording
src/dev/memory_dump.*      copies a car's data to a file, to search it from outside

src/re/*                   value scanner and auto-mapper used to find fields (pure)
src/core/platform.hpp      what differs between Windows and Linux: clock, files, fonts
src/platform/windows/      its Windows side: MinHook, key state, start
src/platform/pengvin/      the PengVIn version: entry, hooks, natives, pads, keys, drawing
src/injector/main.cpp      mt-inject

cmake/                     the targets of each version
tests/                     unit tests (ctest)
tests/pengvin_host_test.cpp  a make-believe PengVIn and game for the Linux library
tools/drive/               the test driver from outside: scripts, figures, films
tools/capture_audio.cpp    records the game's sound for films
tools/hud_preview.cpp      renders the HUD and menu to PNG without the game
```

## Releases

GitHub Actions builds and tests both versions on every push. Pushing a tag such as `v0.1.0` also publishes a release with the DLL and a zip for
each system. Raise the version in the first lines of `CMakeLists.txt` before: a tag that does not match it is not released. The log, the
properties of the DLL and `mod.toml` take it from there.

The release then commits `catalog.json` to `main` (`tools/pengvin_catalog.py`). PengVIn's Mod Browser installs and updates the mod from it. That
only works while the repository is public, and only for the zip of that release: never replace the file in a release, its checksum would not match.
