# Settings

Almost everything is in the in-game menu: **F4**, or **View + Y** in a car (**Create + Triangle** on a PlayStation controller). Changes work at once
and are saved. The line at the bottom of the menu shows what works on the selected row:

| | Keyboard | Xbox | PlayStation |
|---|---|---|---|
| Move, change a value | arrows | D-pad | D-pad |
| Select | Enter | A | Cross |
| Back to the default; on a key or button: clear it | Delete | X | Square |
| Back | Backspace | B | Circle |


- [Where the files are](#where-the-files-are)
- [In the menu](#in-the-menu): [main page](#main-page) · [Assists](#assists) · [Driving Feel](#driving-feel) ·
  [Cars and Engine](#cars-and-engine) · [Gauge](#gauge) · [Controls](#controls) · [Updates and Feedback](#updates-and-feedback)
- [Only in mt.ini](#only-in-mtini)
- [Names of keys and buttons](#names-of-keys-and-buttons)

## Where the files are

| | Settings `mt.ini` and log `mt.log` |
|---|---|
| Windows | `%LOCALAPPDATA%\gta6-mt\` |
| Linux | `.pengvin/data/gta6-manual-transmission/` in PengVIn's mods folder |

Edit `mt.ini` with the game closed, since the menu writes the whole file. To start over, delete it. A long log is moved to `mt.old.log`.

**Keyboard and controller** each have their own preset and the settings marked † below. The last device you drove with decides which apply, and the
menu changes those of the device you use it with. In `mt.ini` the controller's are in the section named here, the keyboard's in `[keyboard]`.

## In the menu

### Main page

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Manual Mode | `[general] enabled` | on | off: the game's automatic gearbox |
| Difficulty † | | Easy | the [presets](driving.md#difficulty): Easy or Hardcore. They set Assists and Driving Feel, except for Stalling, Start with Gas, Ignore Extra Tap, Reverse to 1st and Clutch Release Time |
| Clutch † | `[gearbox] auto_clutch` | manual (`false`) | [automatic](driving.md#automatic-clutch): you only shift |
| How to Drive > Driving Lesson | `[general] lesson` | on | turns itself off at the end |

### Assists

The defaults here and in Driving Feel are those of Easy.

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Stalling † | `[gearbox] stalling` | on | the engine dies without enough gas |
| Start with Gas † | `[gearbox] start_with_gas` | on | gas [starts a stalled engine](driving.md#starting-the-engine), in any gear with the clutch held, or in neutral |
| Launch Assist † | `[engine] launch_assist` | on | slips the clutch for you as you [pull away](driving.md#pulling-away-and-stalling) |
| Clutchless Shifts † | `[gearbox] clutchless_shifts` | off | [shift without the clutch](driving.md#shifting) once the revs match |
| Rushed Shifts Grind † | `[gearbox] lever_grind` | off | let the clutch out too early and the gear waits |
| Straight to 1st † | `[gearbox] straight_to_first` | on | nearly standing, one shift down goes [straight to 1st](driving.md#shifting) |
| Ignore Extra Tap † | `[gearbox] ignore_extra_tap` | on | one more quick shift down after that does nothing; off: it goes to neutral |
| Reverse to 1st † | `[gearbox] reverse_to_first` | off | with the clutch in, a shift up from reverse goes [straight to 1st](driving.md#shifting) |

### Driving Feel

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Clutch Release Time † | `[general] clutch_button_time` | 0.1 s | for a clutch key or button to come up; raise it to feather launches |
| Clutch Grab Time † | `[engine] clutch_sync_time` | 0.2 s | to pull engine and wheels together; lower is harsher |
| Stall Lurch † | `[engine] stall_lurch` | 2 | how hard the car jumps when it stalls, 1 to 5 |
| Engine Weight † | `[engine] engine_inertia` | 0.3 | heavier: a longer lurch, harder to stall |
| Downshift Kick † | `[engine] flywheel` | 1 | how hard a downshift without a blip hits, 1 to 5 |
| Downshift Drag Time † | `[engine] downshift_time` | 0.15 s | how long that lasts |

### Cars and Engine

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Cars Feel Different | `[engine] per_car_engine` | on | engine, clutch and lever [like the real car's](driving.md#every-car-is-different) |
| Real Gear Ratios | `[engine] real_gears` | on | the gears of a real manual gearbox instead of the game's |
| Engine Braking | `[engine] engine_braking` | 1 | how hard the engine slows the car off the gas, up to 2; 0: the game's own |
| Drift Momentum | `[engine] drift_momentum` | 0.5 | how long wheelspin lasts [off the gas in a drift](driving.md#rolling-hills-and-drifts); 0: the game's own |
| Rev Rise Time | `[engine] rev_rise_time` | 0.5 s | from idle to the limiter in neutral |
| Rev Fall Time | `[engine] rev_fall_time` | 0.9 s | and back to idle |
| Coasting Sound | `[engine] coast_sound` | 0.5 | how loud the engine stays off the gas in gear; 0: the game's own |

### Gauge

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Show Gauge | `[hud] enabled` | on | |
| Style | `[hud] style` | `auto` | one of the [looks](driving.md#the-gauge) for every vehicle |
| Size | `[hud] scale` | 1 | |
| Position | `[hud] x`, `y` | 0.86, 0.78 | shares of the window; any other place only in `mt.ini`. Bottom right (0.86, 0.78) stays above the game's texts and calls at every size |
| Game Menus | `[hud] game_menus` | `auto` | on a screen wider than 16:9, where the game shows the phone and D-pad menus, which [the gauge makes room for](driving.md#the-gauge): `edge` of the screen, or `centred` in its middle 16:9. Auto is `centred` in LMB and `edge` in other runners |
| Speed Unit | `[hud] mph` | km/h (`false`) | |
| Show Inputs | `[hud] inputs` | off | your [pedals and shift buttons](driving.md#the-gauge) beside the gauge, for videos |
| Shift Feedback | `[hud] shift_notice` | on | lights up after a shift: how well the revs matched |

### Controls

Pick an action and press the new key or button. The page shows those of the device you use the menu with. In `mt.ini` they are in `[controls]`, separated by commas.

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Shift Up | `shift_up` | `E, WHEEL_UP, PAD_B` | on Linux without `E` |
| Shift Down | `shift_down` | `Q, WHEEL_DOWN, PAD_X` | on Linux without `Q` |
| Clutch | `clutch` | `LSHIFT, PAD_LB` | a trigger (`PAD_LT`) works as an analog pedal |
| Neutral | `neutral` | `Z` | |
| Start Engine | `engine_start` | `X, PAD_RIGHT` | |
| Handbrake | `handbrake` | `SPACE, PAD_A` | any button works; `SPACE` and `PAD_A` stay the [game's own handbrake](driving.md#handbrake) too |
| Gear Keys | `gear_reverse`, `gear_1` to `gear_6` | empty | straight into a gear |
| Controller Options > Rumble | `[general] rumble` | 0.3 | 0: off, 1: strongest |
| Controller Options > Trigger Effects (Linux) | `[general] trigger_effects` | 1 | a DualSense's gas trigger; 0: the game's |
| Controller Options > Tyre Slip Effect (Linux) | `[general] trigger_tyres` | 0 | how strongly it shakes when the tyres spin or the car drifts; 0: not at all |
| Controller Options > Button Names | `[general] button_names` | `auto` | `auto`, `xbox` or `playstation` |

### Updates and Feedback

| Menu | `mt.ini` | Default | |
|---|---|---|---|
| Check for Updates | | | asks now; with a new version it becomes **Get Version** and opens the download page |
| Check Automatically | `[general] check_updates` | on | asks once each time you start the game, and tells you once about each new version |
| Report a Problem, Suggest an Idea | | | open a form on GitHub in your browser, for which you need an account there |
| Open Log Folder | | | the folder with `mt.log` and `mt.ini` |

The mod never installs anything itself. To look for a new version it asks GitHub for the latest release; the request says only that it comes from this
mod, and which version of it. With **Check Automatically** off the mod does not go online until you pick **Check for Updates**.

## Only in mt.ini

| `mt.ini` | Default | |
|---|---|---|
| `[controls] open_menu` | `F4` | any of these keys opens the menu |
| `[controls] open_menu_pad` | `PAD_BACK, PAD_Y` | held together |
| `[controls] game_buttons` | `PAD_BACK` | while held, the other buttons are [the game's](driving.md#the-games-own-buttons); empty: off |
| `[controls] toggle_mod` | empty | a key that switches manual mode |
| `[controls] throttle` | `W, PAD_RT` | has to match the button that gives gas in the game |
| `[general] use_controller` | `true` | |
| `[general] trigger_deadzone` | 0.08 | |
| `[general] menu_hint_shown` | `false` | the mod has told you how to open the menu |
| `[general] update_told` | empty | the new version it has told you about |
| `[gearbox] launch_throttle` | 0.06 | with up to this much gas pulling away can stall; full help from twice this |
| `[gearbox] reverse_max_speed` | 11 | m/s forwards: reverse goes in below this |
| `[gearbox] shift_light_rpm` | 0.9 | share of the highest revs; another value counts for all cars instead of [their own redline](driving.md#every-car-is-different) |
| `[gearbox] clutch_shift_threshold` | 0.6 | how far the clutch has to be pressed to shift |
| `[gearbox] auto_clutch_time` | 0.25 | seconds the automatic clutch stays down after a shift |
| `[engine] clutch_bite` | 0.15 | how far the pedal moves before the clutch grips |
| `[engine] slip_clutch` | `true` | `false`: the game matches the revs for you |
| `[engine] direct_clutch` | `true` | `false`: the game may slip the clutch further |
| `[engine] rollback` | `true` | roll on hills in neutral or with the clutch in; `false`: the game's automatic parking brake |
| `[engine] burnout` | `true` | full brake and gas while standing |
| `[engine] hold_gear` | `true` | leaves out the game's automatic shifts |
| `[engine] key_throttle_ramp` | `true` | eases a gas key in and out |
| `[hud] hdr_nits` | 150 | brightness of white with HDR on |
| `[pengvin] stage` | 4 | Linux only: turns [parts of the mod](pengvin.md#if-something-goes-wrong) off |

**Leave these alone** unless you develop the mod:

- `[controls] layout` is the version of the default keys.
- `[gearbox] default_top_gear`, `top_speed_estimate`, `idle_rpm`, `stall_engagement`, `stall_rpm` and `stall_time` are for when the mod knows too little
  about the engine.
- `[general] developer_tools`, `[controls] toggle_panel` and `open_dev_pad` are for the [developer pages](development.md#developer-pages).
- `[drivetrain]`, `[game]` and `[natives]` tell [where things are in the game](mapping.md).

## Names of keys and buttons

| | |
|---|---|
| Keys | `A` to `Z`, `0` to `9`, `F1` to `F24`, `LSHIFT`, `RSHIFT`, `LCTRL`, `RCTRL`, `LALT`, `RALT`, `SPACE`, `ENTER`, `TAB`, `UP`, `DOWN`, `LEFT`, `RIGHT`, `NUMPAD0` to `NUMPAD9`, `HOME`, `END`, `INSERT`, `DELETE`, `PAGEUP`, `PAGEDOWN` |
| Mouse | `WHEEL_UP`, `WHEEL_DOWN`, `MOUSE3` (middle), `MOUSE4`, `MOUSE5`; a wheel cannot be the clutch |
| Controller | `PAD_A`, `PAD_B`, `PAD_X`, `PAD_Y`, `PAD_LB`, `PAD_RB`, `PAD_LT`, `PAD_RT`, `PAD_LS`, `PAD_RS`, `PAD_UP`, `PAD_DOWN`, `PAD_LEFT`, `PAD_RIGHT`, `PAD_START` (Menu), `PAD_BACK` (View) |

`mt.ini` always uses the Xbox names. On a PlayStation controller A is Cross, B Circle, X Square, Y Triangle, LB L1, RB R1, LT L2, RT R2, View Create and
Menu Options. USB gear levers are not supported.
