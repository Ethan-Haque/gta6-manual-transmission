# GTA 6 Manual Transmission

[![Build](https://github.com/Ethan-Haque/gta6-manual-transmission/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/Ethan-Haque/gta6-manual-transmission/actions/workflows/build.yml)
[![License: GPL v3](https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg)](LICENSE)

This mod lets you drive stick in GTA 6 single player on a controller or keyboard. You work the clutch, pick your own gears and rev match your
downshifts, and if you mess up a launch, you stall.

It's for the PC recomp, on Windows and Linux: see the [tested runners](#compatibility). Written in C++20, hooking the game's own drivetrain.


https://github.com/user-attachments/assets/7f92b950-56be-4a88-a053-9d629e4b73a8



**[Install](#install)** · **[Controls](#controls)** · **[Troubleshooting](#troubleshooting)** · [Compatibility](#compatibility) ·
[Configuration](#configuration) · [Architecture](#architecture) · [Building](#building) · [Contributing](#contributing)

## Status

Early development (0.1.x). Behaviour, defaults and settings can change between releases. Hooks and offsets are specific to one build of the game, so a
game or runner update can break the mod.

Developed with heavy use of AI assistance. The gearbox, engine, input and menu logic is unit tested, and GitHub Actions builds and tests both platforms
on every push.

## Features

- **Controller and keyboard**: Xbox and PlayStation controllers, keyboard and mouse wheel, all rebindable. The clutch is one button to hold, and
  controllers rumble for clutch and engine.
- **Transmission**: sequential shifting through reverse and neutral, or one key per gear. The clutch is manual or
  [automatic](docs/driving.md#automatic-clutch).
- **Engine**: clutch load, [stalling](docs/driving.md#pulling-away-and-stalling), engine braking and a starter.
- **Shift outcomes**: matched revs engage without a jolt. A [missed rev-match](docs/driving.md#shifting) drags the car or shoves it forward. A gear far
  too low for the speed locks the driven wheels and stalls the engine.
- **Per-vehicle behaviour**: rev response, shift time and gear ratios depend on the [type of vehicle](docs/driving.md#every-car-is-different). About 185
  models are catalogued; the others are classified by engine, gears and class. Tuning is ongoing.
- **Presets**, from casual to demanding: [Easy](docs/driving.md#difficulty) (the default) assists launches and softens missed shifts, Hardcore does not.
  Keyboard and controller each keep their own, and the settings can be changed individually.
- **HUD**: a [gauge](docs/driving.md#the-gauge) in eleven styles with the revs to match and a shift light, an in-game menu, and a lesson on the first drive.

![The mod's gauge: its eleven looks, then the revs to match, the shift light and the colours for matched, too low and too high revs](docs/images/gauge.png)

*Rendered with the mod's own drawing code and sample data, not gameplay.*

| The menu | The first lesson, with a PlayStation controller |
|---|---|
| ![The in-game settings menu](docs/images/menu.png) | ![The driving lesson beside the gauge](docs/images/lesson.png) |

## Compatibility

**Game**: build **Scarlett 1.0.2.1** only.

**Runners**: one is required. Tested with:

| Runner | Tested up to |
|---|---|
| VODKA | 0.9.0 |
| Vodka Continued | 1.1.2 |
| Darner | v2026.12.26.01 |
| LARP (larp-amd) | 4.6.1 |
| LarpMoreBetter (LMB) | 0.8.1 |
| VIctory Bogdy | 3.1.1 |
| Tequila, native mode | 1.1.0 |
| PengVIn (Linux) | 0.3.2 |

Reported to work by users:

| Runner | Version |
|---|---|
| Tequila, standard mode | 0.8.2 |

Tequila's native mode needs Tequila 1.0.0 or later.

Newer versions and other runners may work, but are not tested. Linux also has [system requirements](docs/pengvin.md#system-requirements).

**Not supported**:

- Steering wheels and USB gear levers.
- Planes, helicopters and boats. The mod leaves them to the game.

**Limited**, see [Vehicles that work differently](docs/driving.md#vehicles-that-work-differently):

- Electric cars keep their single gear.
- The game does not simulate the clutch of some vehicles. They can be shifted, but do not stall.

## Install

### Windows

The mod is a single file.

1. Download [**GTA6-Manual-Transmission.dll**](https://github.com/Ethan-Haque/gta6-manual-transmission/releases/latest/download/GTA6-Manual-Transmission.dll).
2. Close the game and put the file into the runner's `mods` folder. Create the folder if it does not exist.
3. Start the game and get in a car. The first-drive lesson starts.

| Runner | Its `mods` folder |
|---|---|
| VODKA | beside `vodka.exe`; its launcher opens it with **Mods > Folders > Open folder** |
| Vodka Continued | beside `vodka-continued.exe`, usually `%LOCALAPPDATA%\vodka-continued\mods` |
| Darner | `%LOCALAPPDATA%\darner\mods`, or `mods` beside `darner.exe` |
| LARP (larp-amd) | beside its `bin` folder, usually `%LOCALAPPDATA%\CNF-Larp-AMD\mods` |
| LarpMoreBetter (LMB) | beside `larp-launcher.exe`; or drop the file on the launcher's window |
| VIctory Bogdy | beside `victory-amd.exe`, usually `%LOCALAPPDATA%\VIctoryBogdy\mods` |

**Update**: replace the file with the game closed. **Remove**: delete it.

### Linux

**With PengVIn's launcher**, which then also offers updates:

1. Open **Mods**, choose a mods folder if none is set, and switch to **Browse**.
2. Open **Sources**, paste `https://github.com/Ethan-Haque/gta6-manual-transmission`, press **Add**, then **Done**.
3. Select **GTA 6 Manual Transmission** and press **Install**.
4. Start the game and get in a car. The first-drive lesson starts.

**By hand**, instead of the steps above:

1. Download the zip ending in `pengvin-linux.zip` from the [latest release](https://github.com/Ethan-Haque/gta6-manual-transmission/releases/latest).
2. Close the game and unpack the zip into the mods folder chosen in the launcher's **Mods** tab. The folder `gta6-manual-transmission` has to lie
   directly in there; keep its name.
3. Enable the mod in the **Mods** tab, since new mods are off by default, and start the game.

Do not use the launcher's **Add mod**: it takes only the library, without the mod's name and version.
**Update**: replace the folder with the game closed. **Remove**: delete it.

[Linux (PengVIn)](docs/pengvin.md) covers requirements, files, DualSense triggers, the differences from Windows and what to do if something goes wrong.

## Controls

These are the defaults. Manual mode is on from the first start.

| Action | Keyboard | Xbox | PlayStation |
|---|---|---|---|
| Clutch (hold) | Left Shift | LB | L1 |
| Shift up | Wheel up or E * | B | Circle |
| Shift down | Wheel down or Q * | X | Square |
| Neutral | Z | shift down to N | shift down to N |
| Start a stalled engine, with the clutch held | X or gas | D-pad right or gas | D-pad right or gas |
| Handbrake: tap while standing to set or release it, hold for a slide | Space | A | Cross |
| The game's own buttons, in a car, such as when it shows one to press | — | hold View | hold Create |
| **Open the menu** | **F4** | **View + Y**, in a car | **Create + Triangle**, in a car |

\* On Linux only the mouse wheel shifts, since the game uses E and Q there.

In the menu, **Clutch** switches between manual and automatic, **Difficulty** selects the preset, **Controls** rebinds keys and buttons, **How to Drive**
repeats the lesson, and **Manual Mode** turns the mod's gearbox off.

For launching, shifting and stopping, see [The basics](docs/driving.md#the-basics).

## Configuration

Change settings in the in-game menu, or in `mt.ini` with the game closed. [Settings](docs/settings.md) lists every one with its default.

| | Settings `mt.ini` and log `mt.log` |
|---|---|
| Windows | `%LOCALAPPDATA%\gta6-mt\` |
| Linux | `.pengvin/data/gta6-manual-transmission/` in PengVIn's mods folder |

The mod asks GitHub for the latest release once per game start. It never installs anything itself. To turn the check off, use
**Updates and Feedback > Check Automatically** or `check_updates = false` under `[general]`.

## Troubleshooting

Check `mt.log` first; [Configuration](#configuration) has its location.

- **The mod does not appear in the game**
  - No `mt.log`: the runner did not load the mod. Check the folder in [Install](#install), and on Linux that the mod is enabled in the **Mods** tab.
  - The log ends with the mod waiting for the game or not finding it: the game is not the [supported build](#compatibility).
- **W and S do nothing in LMB**: it binds gas and brake to the mouse buttons by default. Turn on **Keyboard driving** in its settings and restart the
  game.
- **One button does two things**: the mod knows only the runners' default keys. See [Keyboard and mouse](docs/driving.md#keyboard-and-mouse).
- **A vehicle has no gauge or gears**: planes, helicopters, boats and a few special vehicles, such as a crane on tracks, are left to the game. So is a
  car that needs keys, until it is [stolen](docs/driving.md#starting-the-engine).

For anything else, see [Contributing](#contributing) to report it.

## Architecture

The mod is a DLL on Windows and a shared library on Linux, loaded into the game's process by the runner. It controls the game's own drivetrain and does
not set the car's speed directly.

- **Locating code and data** (`src/game/`): native functions are resolved by hash and most hooks by byte pattern. Drivetrain fields are reached through
  the game's entity-component tables.
- **Simulation** (`src/trans/`): hooks in the physics steps set the gear and the clutch engagement. The mod simulates the engine itself where the game's
  model is too forgiving, such as launches, stalls and downshifts. Neutral is a forward gear with the clutch held open.
- **Rendering and input** (`src/hud/`, `src/input/`): Dear ImGui draws the gauge and menu into the game's frame, through a Direct3D 12 Present hook on
  Windows and PengVIn's overlay on Linux. The mod's buttons are filtered out of the game's controller reads.
- **Testing** (`tests/`, `tools/drive/`): the gearbox, engine, input and menu logic contains no game or system code and is unit tested. On Linux the built
  library is also loaded into a stand-in for PengVIn and the game. A scripted test driver measures cars in the game.

## Building

Requires CMake 3.24 or newer, and Visual Studio 2022 with the C++ desktop workload on Windows or GCC 11 or newer on Linux. CMake fetches the
dependencies.

**Windows**: the mod is `build/Release/GTA6-Manual-Transmission.dll`.

```
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

**Linux**: the mod is the folder `dist/gta6-manual-transmission`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
cmake --install build --prefix dist
```

| Document | Contents |
|---|---|
| [Development](docs/development.md) | installing a build, hot reload, source layout, releases |
| [Reverse engineering](docs/reverse-engineering.md) | findings on the game's engine, clutch, tyres and more |
| [Mapping the game](docs/mapping.md) | locating the drivetrain fields again after a game update |
| [Test driver](docs/test-driver.md) | driving by script and comparing two versions of the mod |

## Contributing

- **Bugs and ideas**: open an [issue](https://github.com/Ethan-Haque/gta6-manual-transmission/issues), or use **Updates and Feedback** in the menu. Attach
  `mt.log` to a bug report.

## Credits and license

Parts are adapted from [GTA6Master](https://github.com/oakboat/gta6master) (MIT) and from
[VISE](https://github.com/letilav0/VISE) (MIT), which was also a valuable reference. The mod uses [MinHook](https://github.com/TsudaKageyu/minhook) and
[Dear ImGui](https://github.com/ocornut/imgui). Details and licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

GPL-3.0-or-later, see [LICENSE](LICENSE).

This is an unofficial fan project for single-player use. It is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive, and it
contains no game files.

https://libertycity.net/user/Ethan+Haque/
