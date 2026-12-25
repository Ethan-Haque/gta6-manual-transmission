# GTA 6 Manual Transmission

[![Build](https://github.com/Ethan-Haque/gta6-manual-transmission/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/Ethan-Haque/gta6-manual-transmission/actions/workflows/build.yml)
[![License: GPL v3](https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg)](LICENSE)

Drive GTA 6 with a real manual gearbox: a clutch that bites, an engine that stalls, and downshifts you have to rev-match yourself.
A single-player mod for the PC and Linux programs that run the game, written in C++20.

![The mod's gauge: its eleven looks, then the revs to match, the shift light and the colours for matched, too low and too high revs](docs/images/gauge.png)

*Rendered with the mod's own drawing code and sample data, not gameplay.*

## Features

- **Clutch and gears**: sequential shifting with neutral and reverse, or a key for each gear. Prefer only to shift? Set the clutch to automatic.
- **An engine that behaves like one**: it bogs, lurches and stalls when you drop the clutch, and restarts with a starter.
- **Shifts that matter**: matched revs go in without a jolt, a missed downshift drags the car, and a money shift locks the wheels.
- **Two presets**: Easy smooths out what you miss, Hardcore leaves it all to you. Keyboard and controller each keep their own.
- **Gauge, menu and lesson in the game**: a tachometer with shift feedback, different for each kind of vehicle, all settings in a menu, and a short lesson on the first drive.
- **Keyboard, Xbox and PlayStation controllers**, with the matching button pictures and rumble for clutch and engine.

| The menu | The first lesson, with a PlayStation controller |
|---|---|
| ![The in-game settings menu](docs/images/menu.png) | ![The driving lesson beside the gauge](docs/images/lesson.png) |

## What you need

The mod supports one build of the game, **Scarlett 1.0.2.1**, in one of the programs ("runners") that run it:

| Runner | Program | State |
|---|---|---|
| VODKA | `vodka.exe` | tested, the main one for development |
| LARP (larp-amd) | `larp.exe` | tested (4.6.1) |
| LarpMoreBetter (LMB) | `larp.exe`, `larp-znver5.exe` | tested (0.8.1); for the keyboard see [Troubleshooting](#troubleshooting) |
| VIctory Bogdy | `victory-amd.exe` | tested with the keyboard (2.7, 3.1.1) |
| PengVIn (Linux) | | tested, see [PengVIn](docs/pengvin.md) |

It can run together with the [GTA6Master](https://github.com/oakboat/gta6master) trainer. Not tested: HDR and NVIDIA DLSS frame generation.

## Install

On Linux, add this repository's link under **Mods > Browse > Sources** in PengVIn's launcher and press **Install**, see
[PengVIn](docs/pengvin.md#install).
On Windows:

1. Download `gta6_mt.dll` from the [Releases](https://github.com/Ethan-Haque/gta6-manual-transmission/releases) page.
2. Close the game and copy the file into the runner's `mods` folder. Make the folder if it is not there.
3. Start the game. The runner loads the mod with every start.

| Runner | Folder |
|---|---|
| LarpMoreBetter (LMB) | `mods` beside `larp-launcher.exe`, usually `%LOCALAPPDATA%\larp-more-better\mods`. Or drop the DLL on the launcher's window |
| VODKA | `mods` beside `vodka.exe` |
| VIctory Bogdy | `mods` beside `victory-amd.exe` |
| LARP | `mods` beside its `bin` folder |

To update, replace the file with the game closed. To remove the mod, delete it.

## Drive

Get in a car. Manual mode is on from the first start, and a short lesson beside the gauge tells you what to press: first gear, pulling away,
shifting with matched revs, stopping, and the weapon wheel.

| Action | Keyboard | Controller (Xbox) | PlayStation |
|---|---|---|---|
| Clutch (hold) | Left Shift | LB | L1 |
| Shift up | Wheel up or E | B | Circle |
| Shift down | Wheel down or Q | X | Square |
| Neutral | Z | — | — |
| Start engine (when it has stalled) | X | D-pad right | D-pad right |
| Handbrake: tap while standing to set or release it, hold for a slide | Space | A | Cross |
| The game's own buttons (in a car) | — | hold View | hold Create |
| Open the menu | F4 | View + Y (in a car) | Create + Triangle (in a car) |

In the menu, **Manual Mode** turns the mod off and on, **Driving Feel** has the presets, **Controls** changes the keys, and **How to Drive**
lists them and starts the lesson again (**Driving Lesson**). [Driving and settings](docs/driving.md) explains everything in detail.

## Troubleshooting

Settings and the log are in `%LOCALAPPDATA%\gta6-mt\`: `mt.ini` and `mt.log`. The first lines of the log name the runner. Please attach the log
when you open an [issue](https://github.com/Ethan-Haque/gta6-manual-transmission/issues). It does not contain your Windows user name.

- **Nothing happens in the game**: look for `mt.log`. If it is not there, the runner did not load the mod: check the folder in
  [Install](#install). If its last lines say that the mod waits for the game or did not find it, the runner has another build of the game
  than the supported one.
- **Your antivirus warns about the DLL**: it is not signed, and it changes the code of a running game, which can look suspicious. If you would
  rather not trust the download, [build it yourself](docs/development.md#build).
- **W and S do nothing in LMB**: it gives gas and brakes with the mouse buttons by default. Turn on **Keyboard driving** in its settings and restart
  the game: the mod takes W for the gas.

## How it works

The mod is a DLL (a shared library on Linux) that works the game's own drivetrain instead of faking the car's speed.

- **Finding the game's code**: native functions are found by hash and most hooks by byte pattern. The vehicle's gearbox is reached through the
  game's entity-component tables.
- **Driving it**: hooks in the game's physics steps set the gear and how far the clutch is engaged. Where the game's engine model is too kind, the
  mod simulates the engine itself, such as when pulling away, stalling and on downshifts. Neutral is a forward gear with the clutch held open.
- **Off means off**: with manual mode off on Windows, the mod takes its driving and mouse wheel hooks out of the game's code. Only what the menu
  needs stays: the script update, the drawing, the controller, and one physics hook that tells when the game is paused.
- **Drawing and input**: the gauge and menu are drawn into the game's frame with Dear ImGui (Direct3D 12 on Windows). The mod's buttons are taken
  out of what the game reads from the controller.
- **Testing**: the gearbox, engine, input and menu logic has no game or system code in it and is unit tested. On Linux the real library is also
  loaded into a stand-in for the game. GitHub Actions builds and tests both versions.

More in the docs:

- [Driving and settings](docs/driving.md)
- [Development](docs/development.md): build, hot reload, source layout
- [Reverse engineering](docs/reverse-engineering.md): what is known about the game's drivetrain, and how to map it after an update
- [PengVIn (Linux)](docs/pengvin.md)

## Credits and license

Parts are adapted from [GTA6Master](https://github.com/oakboat/gta6master) (MIT), and [VISE](https://github.com/letilav0/VISE) was a valuable
reference. The mod uses [MinHook](https://github.com/TsudaKageyu/minhook) and [Dear ImGui](https://github.com/ocornut/imgui). Details and licenses:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

GPL-3.0-or-later, see [LICENSE](LICENSE).

This is an unofficial fan project for single-player use. It is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive, and it
contains no game files.
