# GTA 6 Manual Transmission (VODKA)

A single-player manual gearbox mod for GTA 6 running on PC under the VODKA runner. Features:
sequential shifting with neutral and reverse, a clutch, stalling and restarting, a gear/RPM HUD,
and keyboard + Xbox (XInput) controller support.

> **First run:** GTA 6's gearbox fields (gear, RPM, clutch) aren't public yet, so the mod
> learns them. Press **F8**, then **Start auto-map**, close the panel and drive normally for about a
> minute. When the checklist turns green, press **F8**, then **Apply**. Manual scanning is the
> fallback: [docs/reverse-engineering.md](docs/reverse-engineering.md).

Supports the **Scarlett 1.0.2.1** image under VODKA, the same build as
[GTA6Master](https://github.com/dliedke/gta6master-vodka). The two can run together.

## Build

Needs Visual Studio 2022 (or Build Tools) with the C++ desktop workload. CMake fetches MinHook
and Dear ImGui.

```
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

The output is in `build/Release/`: `gta6_mt.dll` and `mt-inject.exe` (keep them together).

## Use

1. Run the game in **windowed or borderless** mode. The HUD is a separate overlay window and
   can't draw over exclusive fullscreen.
2. Once you're in game: `mt-inject` (or `mt-inject attach <pid>`, see `mt-inject list`).
   It targets `vodka.exe`, not the launcher.
3. First run only: **F8**, then **Start auto-map**, drive, then **Apply** (see above).
4. Drive. **F9** turns manual mode on and off.
5. To unload: `mt-inject detach`.

Settings and logs: `%LOCALAPPDATA%\gta6-mt\mt.ini` and `mt.log`.

### Default controls

| Action | Keyboard | Controller |
|---|---|---|
| Shift up | Left Shift | B |
| Shift down | Left Ctrl | X |
| Clutch (hold) | Z | LB |
| Neutral | N | — |
| Start engine | X | D-pad right |
| Manual mode on/off | F9 | — |
| Setup panel | F8 | — |

All rebindable in `[controls]`. A button can also be a trigger (`PAD_LT`) for an analog
clutch. The game still sees the buttons you press, so pick ones it doesn't use while driving.

### How it drives

- Shifting into a gear needs the clutch, unless `auto_clutch = true`. Dropping into neutral
  doesn't. Reverse goes in below about 16 km/h (`reverse_max_speed`), also while still rolling forwards.
- Pulling away, the clutch loads the engine as in a real car. Let it out without gas and the car
  lurches, the revs drop and the engine **stalls**. With gas, the pull follows the pedal; rev first for
  a harder launch. With a little gas, or some revs before letting go, the clutch is slipped for you as
  softly as the engine needs, so it does not stall (`launch_throttle` in `[gearbox]`: how little gas is
  too little). `launch_assist = false` in `[engine]` turns that help off. `stall_lurch` sets how hard
  the car jumps when it stalls.
- Already rolling, the car keeps rolling at idle without gas. Braking to a stop in gear without the
  clutch stalls. A car that is still rolling then slows
  down against the dead engine, with its wheels turning.
  To restart, press the start key with the clutch in or in neutral. You always start in neutral
  when you get in a car.
- A keyboard or button clutch comes back in over `clutch_button_time` (0.1 s;
  raise it to feather launches more easily).
- With the clutch, revs are not matched for you: the game's own rev matching is switched off while
  the clutch slips and pulls the engine to the wheels' speed. Blip the throttle on a downshift, or
  the car lurches: `flywheel` in `[engine]` sets how hard. `clutch_sync_time` (lower is quicker) and
  `clutch_bite` tune the clutch;
  `slip_clutch = false` gives the matching back. Shifts made without the pedal
  (`auto_clutch = true`) are still matched.
- In neutral or with the clutch in, only your pedal moves the revs: `rev_rise_time` and
  `rev_fall_time` in `[engine]` set how fast. The engine sound follows them exactly.
- Coasting in gear, the engine sound keeps some load, so it is louder: `coast_sound`, 0 for the
  game's own sound. All of this can be tuned live under **Feel** in the F8 panel.
- Neutral is a forward gear with the clutch held open, the usual approach for RAGE games.
  It needs the `clutch` field mapped.

## Layout

```
src/trans/gearbox.*     the gearbox state machine (pure, unit tested)
src/trans/launch.hpp    engine and clutch while pulling away, stalling
src/config.*            mt.ini load/save
src/re/scanner.*        value scanner used to map fields
src/game/natives.*      native calls by hash + per-frame game-thread hook
src/game/entity.*       vehicle resolver and ECS component lookup
src/game/drivetrain.*   read/write mapped fields, memory snapshots
src/input/*             keyboard + XInput, edge detection, clutch ramp
src/hud/overlay.*       transparent D3D11/ImGui overlay window and its thread
src/hud/gauge.*         driving HUD: tachometer, gear, speed, clutch, notices
src/hud/panel.*         F8 setup panel and auto-map checklist
src/hud/theme.*         shared colours, fonts and ImGui style
tools/hud_preview.cpp   renders the HUD and panel to PNG without the game (dev only)
src/mod.*               glue: tick, commands, published state
src/injector/main.cpp   mt-inject
tests/                  unit tests (ctest)
```

Credits and licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
