# PengVIn (Linux)

PengVIn is a Linux program of its own and does not load Windows mods, so there is a version made for it. It needs a PengVIn with
mod interface 1.2 or newer, and glibc 2.35 or newer (Ubuntu 22.04, Fedora 36, Arch).

## Install

1. Download the `pengvin-linux` zip from the [Releases](https://github.com/Ethan-Haque/gta6-manual-transmission/releases) page and unpack it, or
   [build it](#build).
2. Copy the folder `gta6-manual-transmission` into PengVIn's mods folder and switch the mod on in the launcher. New mods are off there.
3. Start the game and get in a car. Manual mode is on from the first start. **F4** or **View + Y** opens the menu.

`mt.ini` and `mt.log` are in `.pengvin/data/gta6-manual-transmission/` in the mods folder; PengVIn's own log of the mod is
`.pengvin/logs/gta6-manual-transmission.log`.

## If something goes wrong

For example after an update of PengVIn: set `stage` under `[pengvin]` in `mt.ini` lower to find the part that does it, and restart the game.
The default is 4, everything:

| `stage` | What is on |
|---|---|
| 1 | Looks for the game's code and the car, changes nothing |
| 2 | The gearbox, with a controller. There is no menu yet: `enabled` under `[general]` turns it off and on |
| 3 | Gauge and menu |
| 4 | Keyboard, mouse wheel and rumble |

## What differs from Windows

- The mouse wheel shifts. E and Q are not bound, since the game uses them itself.
- `reload` and `detach` do not exist: PengVIn keeps a mod until the game ends. A new build or `stage` needs a restart.
- With manual mode off the mod's hooks stay in the game's code and do nothing. On Windows most of them are taken out.
- If the mod crashes it stays off until the game restarts, and the car goes back to the automatic gearbox.
- On another build of the game, or if another mod has changed the same code, it does not load and says why in both logs.

## Build

Needs GCC 11 or newer and CMake 3.24 or newer:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
cmake --install build --prefix dist
```

The mod is then the folder `dist/gta6-manual-transmission`. The tests load the real library into a stand-in for PengVIn and the game
(`tests/pengvin_host_test.cpp`).
