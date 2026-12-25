# GTA 6 Manual Transmission

A single-player manual gearbox mod for GTA 6 running on PC under VODKA, LARP, LarpMoreBetter or VIctory Bogdy. Features:
sequential shifting with neutral and reverse, a clutch, stalling and restarting, a gear/RPM HUD,
and keyboard + Xbox (XInput) controller support.

Supports the **Scarlett 1.0.2.1** image, the same build as
[GTA6Master](https://github.com/dliedke/gta6master-vodka). The two can run together.

These programs ("runners") all run that image:

| Runner | Program | Loading the mod | State |
|---|---|---|---|
| VODKA | `vodka.exe` | `mods` folder or `mt-inject` | tested, the main one for development |
| LARP (larp-amd) | `larp.exe` | `mods` folder or `mt-inject` | tested (4.6.1) |
| LarpMoreBetter (LMB) | `larp.exe`, `larp-znver5.exe` | `mods` folder or `mt-inject` | tested (0.8.1); for the keyboard see below |
| VIctory Bogdy | `victory-amd.exe` | `mods` folder or `mt-inject` | tested with the keyboard (2.7, 3.1.1) |
| PengVIn (Linux) | | see [PengVIn](#pengvin-linux) | tested |

LMB gives gas and brakes with the mouse buttons by default. For W and S, turn on **Keyboard driving** in its settings and restart the
game: the mod takes W for the gas.

If `mt-inject` fails with error 5, the game runs as administrator (a launcher started that way passes it on): run `mt-inject` as
administrator too, or start the runner without it.

For any other runner, start the game and run `mt-inject attach <pid>`. The first lines of `mt.log` name the runner.

## Install

No building needed: download `gta6_mt.dll` from the [Releases](https://github.com/Ethan-Haque/gta6-manual-transmission/releases) page,
close the game and copy the file into the runner's `mods` folder. Make the folder if it is not there. The runner then loads the mod
with every start.

| Runner | Folder |
|---|---|
| LarpMoreBetter (LMB) | `mods` beside `larp-launcher.exe`, usually `%LOCALAPPDATA%\larp-more-better\mods` |
| VODKA | `mods` beside `vodka.exe` |
| VIctory Bogdy | `mods` beside `victory-amd.exe` |
| LARP | `mods` beside its `bin` folder |

LMB's own launcher can also do it: drop `gta6_mt.dll` on its window.

To update, replace the file with the game closed. To remove the mod, delete it.

For PengVIn see [PengVIn](#pengvin-linux).

## Build

Needs Visual Studio 2022 (or Build Tools) with the C++ desktop workload. CMake fetches MinHook
and Dear ImGui.

```
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

The output is in `build/Release/`: `gta6_mt.dll` and `mt-inject.exe` (keep them together).

To install your own build, close the game and run `cmake --build build --config Release --target install_mod`. It copies the mod into
the `mods` folder of every runner it finds in the usual place. For other folders set `VODKA_DIR`, `LARP_DIR`, `LMB_DIR` or `VICTORY_DIR` when
configuring CMake. `install_mod_vodka`, `install_mod_larp`, `install_mod_lmb` and `install_mod_victory` install for one runner only.

For the Linux version see [PengVIn](#pengvin-linux).

## Use

1. [Install](#install) the mod and start the game.
2. Get in a car. Manual mode is on from the first start, and a short lesson beside the gauge tells you what to press: first gear, pulling
   away, shifting up and down with matched revs, stopping, and the weapon wheel. Each step is a short list that is ticked off as you go.
3. Press **F4**, or hold **View** and press **Y** on a controller, for the menu. **Manual Transmission** turns the mod off and on.
   **How to Drive** lists the keys and starts the lesson again (**Driving Lesson**).

An `mt.ini` from an older version keeps manual mode as it was, and there the lesson waits in the menu if you have used the mod before.

The menu also has the clutch, stalling, driving feel and gauge settings. Changes work at once and
are saved. Arrows, Enter and Backspace work it on the keyboard; D-pad, A and B on a controller.

The gauge and menu are part of the game's own picture. In the pause menu, the map, loading screens
and fades they disappear, and all buttons go back to the game.

### Hot reload

With the game running, this builds the mod and swaps it in, also when the runner loaded it from `mods`:

```
cmake --build build --config Release --target reload
```

The old one stays in until the build has succeeded. The game gets a copy of the DLL, so it never blocks a build. The
file in `mods` is not changed: run `install_mod` to keep the new version for the next start, which works with the game open
after a reload. `mt-inject` (attach), `mt-inject detach` and `mt-inject reload` do the steps without building.

`developer_tools = true` in `mt.ini` adds the **Developer** pages to the menu: mapping, recordings, a value scanner and
diagnostics. Its **Diagnostics** page shows when the running DLL was built.

Settings and logs: `%LOCALAPPDATA%\gta6-mt\mt.ini` and `mt.log`.

Not tested: HDR and NVIDIA DLSS frame generation.

### Default controls

| Action | Keyboard | Controller |
|---|---|---|
| Clutch (hold) | Left Shift | LB |
| Shift up | Wheel up or E | B |
| Shift down | Wheel down or Q | X |
| Neutral | Z | — |
| Start engine (when it has stalled) | X | D-pad right |
| The game's own buttons | — | hold View |
| Open the menu | F4 | View + Y (in a car) |
| Developer pages (`developer_tools` only) | `toggle_panel`, empty | View + Menu (in a car) |

In a car, hold **View** and the other buttons are the game's own: hold LB for the weapon chooser, tap B for the
headlights, X hits someone beside the car. You can let go of View once the other button is down. A tap on View still opens the map, when you let go of it.
On foot and with the phone out View is only the game's. `game_buttons` in `mt.ini` picks another button; leave it empty to turn this off.
While the engine runs, D-pad right is the game's too.

With a PlayStation controller the menu and the lesson use its names: LB is L1, B Circle, X Square, Y Triangle, Menu Options, and View
is Create, the small button left of the touchpad. If the wrong ones show, set **Controls > Button Names** (`button_names` in `mt.ini`). `mt.ini` itself always uses the
Xbox names.

Change them in the menu under **Controls**, or in `[controls]` in `mt.ini`. **Gear Keys** there gives each gear its own key or
button (`gear_1` to `gear_6`, `gear_reverse`), empty by default. USB gear levers are not supported. `toggle_mod` can hold a key that switches manual mode directly; it is
empty by default. A button can also be a trigger (`PAD_LT`) for an analog
clutch.

The runners turn many keys into controller buttons. While you drive, the mod keeps its own keys and buttons from the game, and
does not take the game's keys for a controller. It knows the runners' default keys only: if you changed those, a key can do two
things at once. Keys the runner handles itself, such as N (horn) and H (headlights), cannot be kept from the game.
One flick of the mouse wheel is one gear. While it shifts, it does not switch weapons, except with Tab held. The middle and side mouse
buttons can be bound too (`MOUSE3` to `MOUSE5`); a wheel cannot be the clutch.
While the clutch is held, RB (the middle finger, or shooting) does not reach the game. With the clutch out it works as usual.

### How it drives

The keyboard and the controller each have their own driving settings, and the last one you used decides which apply: the preset,
**Clutch**, **Stalling**, **Launch Assist**, **Clutchless Shifts** and the clutch and downshift sliders. In the menu you change those of the
device you use it with; both presets are always shown. In `mt.ini` the keyboard's are in `[keyboard]`.

**Driving Feel > Controller Preset** and **Keyboard Preset** set how much is forgiven: Easy (the default) or Hardcore. Hardcore turns
Launch Assist off and clutchless shifts on. Anything you change yourself makes it Custom.

- With **Clutch: Automatic** (`auto_clutch = true`) it is a sequential box: you only shift. The engine never
  stalls, the car waits in gear until you give gas, and LB and D-pad right stay the game's. The rest of this
  list is about the manual clutch.
- With the phone out all buttons are the phone's, and the gear stays as it is.
- Shifting into a gear needs the clutch, or matching revs. Dropping into neutral
  needs neither. Reverse goes in below about 16 km/h (`reverse_max_speed`), also while still rolling forwards.
- Pulling away, the clutch loads the engine as in a real car. Let it out without gas and the car
  lurches, the revs drop and the engine **stalls**. With gas, the pull follows the pedal; rev first for
  a harder launch. With a little gas, or some revs before letting go, the clutch is slipped for you as
  softly as the engine needs, so it does not stall (`launch_throttle` in `[gearbox]`: how little gas is
  too little). `launch_assist = false` in `[engine]` turns that help off. `stall_lurch` sets how hard
  the car jumps when it stalls.
- Rolling backwards, first gear and a dropped clutch on the gas spin the driven wheels forwards until the car comes round. The same goes
  for reverse while rolling forwards. Without gas the engine stalls.
- In neutral or with the clutch in, the car rolls down a slope, but stands still on flat ground and gentle slopes (less than 5 %).
- Already rolling, the car keeps rolling at idle without gas. With Launch Assist off (Hardcore) that takes a flat road or a gentle
  slope: up a steeper hill or in a high gear the revs sink, and the engine dies unless you give gas or press the clutch. Braking to a stop in gear without the
  clutch stalls. A car that is still rolling then slows
  down against the dead engine, with its wheels turning.
  To restart, press the start key with the clutch in or in neutral. You always start in neutral
  when you get in a car.
- A keyboard or button clutch comes back in over `clutch_button_time` (0.1 s;
  raise it to feather launches more easily).
- With the clutch, revs are not matched for you: the game's own rev matching is switched off while
  the clutch slips and pulls the engine to the wheels' speed. `clutch_sync_time` (lower is quicker) and
  `clutch_bite` tune the clutch;
  `slip_clutch = false` gives the matching back. Shifts made without the pedal
  (`auto_clutch = true`) are still matched.
- Blip the throttle on a downshift. Too few revs and the engine is dragged up slowly while the car is held
  back; too many shove it forward; a near match is forgiven, matched revs go in without a jolt. Gas while the clutch comes back in
  counts too, and can send the revs past the wheels' speed. `flywheel` in `[engine]` sets how hard a miss
  hits, `downshift_time` how long it lasts. The gauge lights up after each one: green
  for a match (brighter when perfect), blue for too few revs, orange for too many (`shift_notice` in `[hud]`).
- Lifting off in a drift, the revs and the wheelspin fade instead of dying at once, so you have time to catch it or
  shift. `drift_momentum` in `[engine]` sets how long they last, 0 for the game's own. Real gas takes over from it, either
  brake or the clutch ends it, and driving straight is not affected.
- A gear far too low for your speed is a **money shift**: the driven wheels lock and the engine stalls. Press the
  clutch at once to save it. Nothing breaks for good. With the automatic clutch such a gear is refused, and with
  stalling off the wheels only lock for a moment.
- Without the clutch, lift off the gas and shift: the car drops into neutral, and the gear goes in once the revs match it
  (the mark on the gauge). Shifting up they fall there by themselves; shifting down, blip. After 0.8 s it is missed: you
  stay in neutral, and the next shift counts from the gear you came from. **Clutchless Shifts** in the menu
  (`clutchless_shifts` in `[gearbox]`) turns this on; it is off by default.
- Upshifts light the gauge as well: orange means the clutch came in well before the revs had fallen. It has no other effect.
- The controller rumbles where the clutch bites, when the engine struggles below idle, and for a stall, a missed downshift, a
  refused gear and a money shift. A matched downshift stays silent. `rumble` in `[general]` or **Controls** in the menu
  sets the strength, 0 is off. The game's own rumble goes on.
- Bigger engines are a little heavier and rev more slowly, small ones the other way round. `per_car_engine = false` in
  `[engine]` makes all cars alike. Trucks need it on: with the flywheel of a car they stall easily.
  With gas a truck's clutch always slips a little, even with Launch Assist off, or its first gear would spin the tyres.
- In neutral or with the clutch in, only your pedal moves the revs: `rev_rise_time` and
  `rev_fall_time` in `[engine]` set how fast. The engine sound follows them exactly.
- Coasting in gear, the engine sound keeps some load, so it is louder: `coast_sound`, 0 for the
  game's own sound. All of this can be tuned live under **Driving Feel** in the menu.
- Neutral is a forward gear with the clutch held open, the usual approach for RAGE games.
  It needs the `clutch` field mapped.

## PengVIn (Linux)

PengVIn is a Linux program of its own and does not load Windows mods, so there is a version made for it. It needs a PengVIn with
mod interface 1.2 or newer, and glibc 2.35 or newer (Ubuntu 22.04, Fedora 36, Arch).

Build it with GCC 11 or newer and CMake 3.24 or newer:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
cmake --install build --prefix dist
```

1. Copy the folder `dist/gta6-manual-transmission` into PengVIn's mods folder and switch the mod on in the launcher. New mods are
   off there.
2. Start the game and get in a car. `mt.ini` and `mt.log` are in `.pengvin/data/gta6-manual-transmission/` in the mods folder;
   PengVIn's own log of the mod is `.pengvin/logs/gta6-manual-transmission.log`.
3. Drive: manual mode is on from the first start. **F4** or **View + Y** opens the menu.

If something goes wrong, for example after an update of PengVIn, set `stage` under `[pengvin]` in `mt.ini` lower to find the part
that does it, and restart the game. The default is 4, everything:

| `stage` | What is on |
|---|---|
| 1 | Looks for the game's code and the car, changes nothing |
| 2 | The gearbox, with a controller. There is no menu yet: `enabled` under `[general]` turns it off and on |
| 3 | Gauge and menu |
| 4 | Keyboard, mouse wheel and rumble |

What differs from Windows:

- The mouse wheel shifts. E and Q are not bound, since the game uses them itself.
- `reload` and `detach` do not exist: PengVIn keeps a mod until the game ends. A new build or `stage` needs a restart.
- If the mod crashes it stays off until the game restarts, and the car goes back to the automatic gearbox.
- On another build of the game, or if another mod has changed the same code, it does not load and says why in both logs.

## Layout

```
src/trans/gearbox.*     the gearbox state machine (pure, unit tested)
src/trans/launch.hpp    engine and clutch while pulling away, stalling
src/trans/downshift.hpp engine and clutch after a downshift, rev matching
src/trans/rumble.hpp    what the controller's motors tell
src/trans/car_feel.hpp  bigger engines are heavier
src/trans/parking.hpp   holds the car you got out of
src/trans/slide.hpp     engine off the gas in a drift
src/config.*            mt.ini load/save
src/re/scanner.*        value scanner used to map fields
src/game/natives.*      native calls by hash + per-frame game-thread hook
src/game/entity.*       vehicle resolver and ECS component lookup
src/game/drivetrain.*   read/write mapped fields, memory snapshots
src/input/runner_keys.hpp  which keys the runners turn into which buttons (pure, unit tested)
src/input/wheel.*         the mouse wheel, taken from the runner's raw input
src/input/*             keyboard + XInput, edge detection, clutch ramp
src/game/game_state.*   in the world or in a menu (physics stand still while paused)
src/menu/menu.*         the in-game menu: pages, navigation (pure, unit tested)
src/menu/lesson.*       the tips of the first drive (pure, unit tested)
src/menu/dev_pages.cpp  its developer pages: auto-map, scanner, recordings (developer_tools in mt.ini)
src/hud/renderer_dx12.* draws ImGui into the game's frame by hooking Present
src/input/pad_router.*  what the game gets to see of the controller (pure, unit tested)
src/core/platform.hpp   what differs between Windows and Linux: clock, files, fonts
src/platform/windows/   its Windows side: MinHook, SEH, key state, start
src/platform/pengvin/   the PengVIn version: entry, hooks, natives, pads, keys, drawing
cmake/                  the targets of each version
src/hud/overlay.*       what is drawn: gauge, menu, tip, status card
src/hud/glyphs.*        pictures of keys and controller buttons
src/hud/menu_view.*     look of the in-game menu
src/hud/gauge.*         driving HUD: tachometer, gear, speed, clutch, notices
src/hud/panel.*         status card while a mapping, test or recording runs
src/hud/theme.*         shared colours, fonts and ImGui style
tools/hud_preview.cpp   renders the HUD and menu to PNG without the game (dev only)
src/mod.*               glue: tick, commands, published state
src/injector/main.cpp   mt-inject
tests/                  unit tests (ctest)
tests/pengvin_host_test.cpp  a make-believe PengVIn and game for the Linux library
```

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Code and fonts by others: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
