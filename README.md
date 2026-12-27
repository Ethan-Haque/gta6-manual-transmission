# GTA 6 Manual Transmission

[![Build](https://github.com/Ethan-Haque/gta6-manual-transmission/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/Ethan-Haque/gta6-manual-transmission/actions/workflows/build.yml)
[![License: GPL v3](https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg)](LICENSE)

Drive GTA 6 with a real manual gearbox: a clutch that bites, an engine that stalls, and downshifts you have to rev-match yourself.
A mod for single player on Windows and Linux, written in C++20.

![The mod's gauge: its eleven looks, then the revs to match, the shift light and the colours for matched, too low and too high revs](docs/images/gauge.png)

*Rendered with the mod's own drawing code and sample data, not gameplay.*

**[Install](#install)** · **[How to drive](#drive)** · **[Troubleshooting](#troubleshooting)** · [Settings](docs/settings.md) ·
[Driving in detail](docs/driving.md) · [Linux](docs/pengvin.md) · [How it works](#how-it-works) · [Build it](docs/development.md)

## What it does

- **Clutch and gears**: shift up and down through neutral and reverse, or use a key for each gear. Prefer only to shift? Set the clutch to automatic.
- **An engine that behaves like one**: it bogs, lurches and stalls when you drop the clutch, and restarts with a starter.
- **Shifts that matter**: matched revs go in without a jolt, a missed downshift drags the car, and a money shift (a gear far too low) locks the wheels.
- **Every car is different**: a superbike revs at once, a truck takes its time, and most cars get the gears of a real manual gearbox.
- **Two presets**: Easy smooths out what you miss, Hardcore leaves it all to you. Keyboard and controller each keep their own.
- **All in the game**: a gauge that suits each kind of vehicle, a menu for the settings, a short lesson on the first drive, and a note when there is a new version.
- **Keyboard, Xbox and PlayStation controllers**, with the matching button pictures and rumble for clutch and engine.

| The menu | The first lesson, with a PlayStation controller |
|---|---|
| ![The in-game settings menu](docs/images/menu.png) | ![The driving lesson beside the gauge](docs/images/lesson.png) |

## Install

You need game version **Scarlett 1.0.2.1** and a runner. We have tested the mod with these:

| Runner | Tested up to |
|---|---|
| VODKA | 0.9.0 |
| Vodka Continued | 1.1.2 |
| Darner | v2026.12.26.01 |
| LARP (larp-amd) | 4.6.1 |
| LarpMoreBetter (LMB) | 0.8.1 |
| VIctory Bogdy | 3.1.1 |
| PengVIn (Linux) | about 0.3.2 |

Newer versions and other runners may work, but are not tested.

### Windows

The mod is a single file:

1. Download [**gta6_mt.dll**](https://github.com/Ethan-Haque/gta6-manual-transmission/releases/latest/download/gta6_mt.dll).
2. Close the game and put the file into your runner's `mods` folder. Make the folder if it is not there.
3. Start the game and get in a car. A short lesson tells you what to press.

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

**In PengVIn's launcher**, which then also offers the updates:

1. Open **Mods**, choose a mods folder if there is none yet, and switch to **Browse**.
2. Open **Sources**, paste `https://github.com/Ethan-Haque/gta6-manual-transmission`, press **Add**, then **Done**.
3. Pick **GTA 6 Manual Transmission** and press **Install**.
4. Start the game and get in a car. A short lesson tells you what to press.

**By hand**, instead of the steps above:

1. Download the zip ending in `pengvin-linux.zip` from the [latest release](https://github.com/Ethan-Haque/gta6-manual-transmission/releases/latest).
2. Close the game and unpack the zip into PengVIn's mods folder, the one chosen in the launcher's **Mods** tab. The folder
   `gta6-manual-transmission` has to lie directly in there; keep its name.
3. Switch the mod on in the **Mods** tab, since new mods are off there, and start the game.

Do not use the launcher's **Add mod**: it takes only the library, without the mod's name and version.
**Update**: replace the folder with the game closed. **Remove**: delete it.

[Linux (PengVIn)](docs/pengvin.md) has what it needs, where the settings and logs are, DualSense triggers, and what differs from Windows.

## Drive

Manual mode is on from the first start. The basics:

- **Pull away**: hold the clutch, shift up into 1st, give some gas, let the clutch out.
- **Shift up**: hold the clutch, shift, let it out. The gauge turns red when it is time.
- **Shift down**: hold the clutch, shift, tap the gas until the revs reach the ring on the gauge, let the clutch out.
- **Stop**: hold the clutch and brake, then go to neutral.
- **Stalled?** Hold the clutch and press the start button.

| Action | Keyboard | Xbox | PlayStation |
|---|---|---|---|
| Clutch (hold) | Left Shift | LB | L1 |
| Shift up | Wheel up or E * | B | Circle |
| Shift down | Wheel down or Q * | X | Square |
| Neutral | Z | shift down to N | shift down to N |
| Start a stalled engine | X | D-pad right | D-pad right |
| Handbrake: tap while standing to set or release it, hold for a slide | Space | A | Cross |
| The game's own buttons, in a car, such as when it shows one to press | — | hold View | hold Create |
| **Open the menu** | **F4** | **View + Y**, in a car | **Create + Triangle**, in a car |

\* On Linux only the mouse wheel shifts, since the game uses E and Q there.

**Too hard, or too easy?** In the menu, **Clutch: Automatic** leaves you only the shifting, and **Difficulty** switches between Easy and Hardcore.
**Controls** changes the keys, **How to Drive** has the lesson again, and **Manual Mode** turns it all off.

More: [Driving in detail](docs/driving.md) and [every setting](docs/settings.md).

## Troubleshooting

The log tells most of it: `%LOCALAPPDATA%\gta6-mt\mt.log` on Windows, `.pengvin/data/gta6-manual-transmission/mt.log` in the mods folder on Linux.

- **Nothing happens in the game**: look for `mt.log`. If it is not there, the runner did not load the mod: check the folder in
  [Install](#install), and on Linux that the mod is switched on in the **Mods** tab. If its last lines say that the mod waits for the game or did
  not find it, you have another version of the game than the supported one.
- **Your antivirus warns about the DLL**: it is not signed, and it changes the code of a running game, which can look suspicious. If you would
  rather not trust the download, [build it yourself](docs/development.md#build).
- **W and S do nothing in LMB**: it gives gas and brakes with the mouse buttons by default. Turn on **Keyboard driving** in its settings and restart
  the game.
- **Create + Triangle gets you out of the car in Darner**: hold Create for a moment first, since Darner passes it on a little late.
- **Create does nothing in Darner**: restart the game, as the mod can only change that when it starts. The touchpad's click works too.
- **The mod's rumble is missing in Darner**: it does not pass that on. The game's own rumble stays.
- **A button does two things at once**: the mod knows the runners' default keys only, see [Keyboard and mouse](docs/driving.md#keyboard-and-mouse).
- **A vehicle has no gauge or gears**: planes, helicopters, boats and vehicles with one gear are left to the game, and so is a car until it is
  [stolen](docs/driving.md#starting-the-engine).

Still stuck? Pick **Updates and Feedback > Report a Problem** in the menu, or open an
[issue](https://github.com/Ethan-Haque/gta6-manual-transmission/issues) here, and attach the log. It does not contain your Windows user name.

## How it works

The mod works the game's own drivetrain instead of faking the car's speed. It is a DLL, or a shared library on Linux, loaded into the game.

- **Finding the game's code**: native functions are found by hash and most hooks by byte pattern. The gearbox is reached through the game's
  entity-component tables.
- **Driving it**: hooks in the physics steps set the gear and how far the clutch is engaged. Where the game's engine model is too kind, such as
  when pulling away, stalling and on downshifts, the mod simulates the engine itself. Neutral is a forward gear with the clutch held open.
- **Drawing and input**: the gauge and menu are drawn into the game's frame with Dear ImGui (Direct3D 12 on Windows). The mod's buttons are taken
  out of what the game reads from the controller.
- **Testing**: the gearbox, engine, input and menu logic has no game or system code in it and is unit tested. On Linux the real library is also
  loaded into a stand-in for the game. A test driver drives cars by script and measures them. GitHub Actions builds and tests both versions.

| To read on | |
|---|---|
| [Development](docs/development.md) | build it, reload it while the game runs, find your way in the source |
| [Reverse engineering](docs/reverse-engineering.md) | what is known about the game's engine, clutch, tyres and more |
| [Mapping the game](docs/mapping.md) | find the gearbox again after an update of the game |
| [Test driver](docs/test-driver.md) | drive by script and compare two versions of the mod |

## Credits and license

Parts are adapted from [GTA6Master](https://github.com/oakboat/gta6master) (MIT) and from
[VISE](https://github.com/letilav0/VISE) (MIT), which was also a valuable reference. The mod uses [MinHook](https://github.com/TsudaKageyu/minhook) and
[Dear ImGui](https://github.com/ocornut/imgui). Details and licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

GPL-3.0-or-later, see [LICENSE](LICENSE).

This is an unofficial fan project for single-player use. It is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive, and it
contains no game files.
