# Linux (PengVIn)

PengVIn is a native Linux program and does not load Windows mods, so the mod has a Linux version. To install it, follow the
[README](../README.md#linux); to build it, see [Development](development.md#linux).

[System requirements](#system-requirements) · [Files](#files) · [DualSense triggers](#dualsense-triggers) ·
[What differs from Windows](#what-differs-from-windows) · [If something goes wrong](#if-something-goes-wrong)

## System requirements

| | |
|---|---|
| Game | build Scarlett 1.0.2.1 only |
| PengVIn | 0.3.1 or newer (mod interface 1.6), tested up to 0.3.2 |
| System | x86-64 Linux with glibc 2.35 or newer, which `ldd --version` shows. Ubuntu has it since 22.04, Fedora since 36 |
| `unzip` | only to install from the launcher |
| `xdg-open` (package `xdg-utils`) | only to open web pages and the log folder from the mod's menu |

This is what the mod needs. For the game itself see [PengVIn's requirements](https://git.gtahub.st/joshdude/PengVIn#requirements).

## Files

All of them are in PengVIn's mods folder:

| | |
|---|---|
| The mod | `gta6-manual-transmission/`. Keep the name: PengVIn files the settings under it |
| Settings and log | `mt.ini` and `mt.log` in `.pengvin/data/gta6-manual-transmission/` |
| PengVIn's log of the mod | `.pengvin/logs/gta6-manual-transmission.log` |

Keep only one copy of the mod in there. If you put it in by hand and now want to install it from the launcher, delete the old folder first. Your
settings stay.

## DualSense triggers

Trigger effects, the game's own as well as the mod's, need write access to the controller. If it is missing:

1. Connect the controller and open PengVIn's launcher. It says so, and shows a command that installs a rule for it. By hand that is:

   ```
   sudo cp ~/.local/share/PengVIn/udev/70-dualsense.rules /etc/udev/rules.d/
   sudo udevadm control --reload-rules && sudo udevadm trigger
   ```

   The file is only there once the launcher has found a DualSense without write access.
2. Reconnect the controller. PengVIn's log then says `Sony pad: output reports enabled`, or `output reports unavailable` if it did not work.

**Adaptive triggers** and the trigger strength in PengVIn's own settings count for the mod's effects too.

## What differs from Windows

**Controls**

- With keyboard and mouse, only the wheel shifts by default. E and Q are not bound, since the game uses them itself.
- On a DualSense whose touchpad PengVIn can read, PengVIn makes the touchpad's click View, and Create a change of the camera. In a car the mod
  makes both work as View does on Windows: hold one for the game's own buttons, or press it with Triangle for the menu. Only a tap differs:

  | Tap in a car | What it does |
  |---|---|
  | Create | changes the camera. The mod presses V for that, PengVIn's camera key, so PengVIn's keyboard controls have to be on and V not bound to something else |
  | Touchpad | opens the map |

  If PengVIn cannot read the touchpad, Create is View, and a tap opens the map.

**Running the mod**

- PengVIn cuts the game and its mods off from the internet. The launcher shows that this mod asks for it (`network = true` in `mod.toml`): it is for
  the [update check](settings.md#updates-and-feedback) and for opening pages in your browser.
- A new build or another `stage` needs a restart of the game: PengVIn keeps a mod until the game ends, so there is no `reload` or `detach`.
- With manual mode off the mod's hooks stay in the game's code and do nothing. On Windows most of them are taken out.
- If the mod crashes it stays off until the game restarts, and the car goes back to the automatic gearbox.
- On another build of the game, or if another mod has changed the same code, it does not load and says why in both logs.

## If something goes wrong

Look into both [logs](#files) first. If the mod loads but something goes wrong, for example after an update of PengVIn, find the part that does it:
lower `stage` under `[pengvin]` in `mt.ini` and restart the game. Each stage adds to the ones before; the default is 4, everything.

| `stage` | What is on |
|---|---|
| 1 | Looks for the game's code and the car, changes nothing |
| 2 | The gearbox, with a controller. There is no menu yet: `enabled` under `[general]` turns it off and on |
| 3 | Gauge and menu |
| 4 | Keyboard, mouse wheel, rumble and trigger effects |
