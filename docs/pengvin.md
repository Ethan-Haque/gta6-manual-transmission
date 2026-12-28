# Linux (PengVIn)

PengVIn is a Linux program of its own and does not load Windows mods, so there is a version made for it.

[System requirements](#system-requirements) · [Install](#install) · [DualSense triggers](#dualsense-triggers) · [What differs from Windows](#what-differs-from-windows) ·
[If something goes wrong](#if-something-goes-wrong) · [Build](#build)

## System requirements

| | |
|---|---|
| Game | build Scarlett 1.0.2.1 only |
| PengVIn | 0.3.1 or newer (mod interface 1.6), tested up to 0.3.2 |
| System | x86-64 Linux with glibc 2.35 or newer, which `ldd --version` shows. Ubuntu has it since 22.04, Fedora since 36 |
| `unzip` | only to install from the launcher |
| `xdg-open` (package `xdg-utils`) | only to open web pages and the log folder from the mod's menu |

This is what the mod needs. For the game itself see [PengVIn's requirements](https://git.gtahub.st/joshdude/PengVIn#requirements).

## Install

### In the launcher

It then also offers the updates.

1. Open **Mods**, choose a mods folder if there is none yet, and switch to **Browse**.
2. Open **Sources**, paste `https://github.com/Ethan-Haque/gta6-manual-transmission`, press **Add**, then **Done**.
3. Pick **GTA 6 Manual Transmission** and press **Install**. That also switches it on.
4. Start the game and get in a car. Manual mode is on from the first start. **F4** or **View + Y** opens the menu.

If you have put the mod into the mods folder by hand before, delete it there first. Your settings stay.

### By hand

1. Download the `pengvin-linux` zip from the [Releases](https://github.com/Ethan-Haque/gta6-manual-transmission/releases) page, or
   [build it](development.md#linux).
2. Unpack it into PengVIn's mods folder, the one chosen in the launcher's **Mods** tab. The folder `gta6-manual-transmission` has to lie
   directly in there. Keep its name: PengVIn files the settings under it.
3. Switch the mod on in the **Mods** tab. New mods are off there.

To update, replace the folder with the game closed. To remove the mod, delete it.

Do not use the launcher's **Add mod** for this: it takes only the library, and PengVIn then shows no author, version or description. Do not
have both the library and the folder in the mods folder.

### Files

`mt.ini` and `mt.log` are in `.pengvin/data/gta6-manual-transmission/` in the mods folder; PengVIn's own log of the mod is
`.pengvin/logs/gta6-manual-transmission.log`.

## DualSense triggers

Trigger effects, the game's own as well as the mod's, need write access to the controller. If it is missing, PengVIn's
launcher says so while the controller is connected, and shows a command that installs a rule for it. By hand that is:

```
sudo cp ~/.local/share/PengVIn/udev/70-dualsense.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

The launcher puts the file there only when it has found a DualSense without write access, so connect the controller and open the launcher first.

Then reconnect the controller. PengVIn's log says `Sony pad: output reports enabled` if it works, and `output reports unavailable` if not.
**Adaptive triggers** and the trigger strength in PengVIn's own settings count for the mod's effects too.

## What differs from Windows

- The mouse wheel shifts. E and Q are not bound, since the game uses them itself.
- If PengVIn can read a DualSense's touchpad, it makes the touchpad's click View, and Create a change of the camera. In a car the mod makes Create work as on Windows:
  hold it for the game's own buttons, with Triangle for the menu. A tap still changes the camera; for that the mod presses V, PengVIn's camera key, so it
  needs PengVIn's keyboard controls on and V not bound to something else. The touchpad click does the same, but a tap opens the map.
  If PengVIn cannot read the touchpad, Create is View, and a tap opens the map.
- PengVIn cuts the game and its mods off from the internet. The launcher shows that this mod asks for it (`network = true` in `mod.toml`): it is for the
  [update check](settings.md#updates-and-feedback) and for opening pages in your browser.
- `reload` and `detach` do not exist: PengVIn keeps a mod until the game ends. A new build or `stage` needs a restart.
- With manual mode off the mod's hooks stay in the game's code and do nothing. On Windows most of them are taken out.
- If the mod crashes it stays off until the game restarts, and the car goes back to the automatic gearbox.
- On another build of the game, or if another mod has changed the same code, it does not load and says why in both logs.

## If something goes wrong

Look into both logs first, see [Files](#files). If the mod loads but something goes wrong, for example after an update of PengVIn, set `stage` under
`[pengvin]` in `mt.ini` lower to find the part that does it, and restart the game. The default is 4, everything:

| `stage` | What is on |
|---|---|
| 1 | Looks for the game's code and the car, changes nothing |
| 2 | The gearbox, with a controller. There is no menu yet: `enabled` under `[general]` turns it off and on |
| 3 | Gauge and menu |
| 4 | Keyboard, mouse wheel, rumble and trigger effects |

## Build

See [Development](development.md#linux).
