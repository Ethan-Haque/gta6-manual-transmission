# Driving and settings

How the manual gearbox behaves, and what you can change. The basics are in the [README](../README.md).

- [Settings and logs](#settings-and-logs)
- [Presets](#presets)
- [Automatic clutch](#automatic-clutch)
- [Pulling away and stalling](#pulling-away-and-stalling)
- [Shifting](#shifting)
- [Every car is different](#every-car-is-different)
- [Rolling, hills and drifts](#rolling-hills-and-drifts)
- [Handbrake](#handbrake)
- [Vehicles without engine data](#vehicles-without-engine-data)
- [Engine, sound and rumble](#engine-sound-and-rumble)
- [Controls in detail](#controls-in-detail)

## Settings and logs

Almost everything is in the in-game menu (**F4**, or hold **View** and press **Y**). Changes work at once and are saved. Arrows, Enter and
Backspace work the menu on the keyboard; D-pad, A and B on a controller.

The settings file is `%LOCALAPPDATA%\gta6-mt\mt.ini`, with the log `mt.log` beside it ([on Linux](pengvin.md) both are elsewhere). Names such
as `launch_throttle` below are entries in `mt.ini`, which has a comment on most of them.

An `mt.ini` from an older version keeps manual mode as it was. If you have used the mod before, the driving lesson does not start by itself
there; it waits in the menu.

**The gauge** looks different in each kind of vehicle. **Gauge > Style** in the menu (`style` in `[hud]`) is on **Auto**; pick a look there to have
it in every vehicle.

| Look | Auto uses it for |
|---|---|
| Modern | newer cars and vans, with six gears or more |
| 90s (`90s`) | cars and vans with five gears |
| 80s (`80s`) | cars and vans with three or four gears |
| Sport | sports cars and supercars |
| Muscle | muscle cars |
| Classic | classic sports cars |
| Off-road (`offroad`) | SUVs and off-road cars |
| Truck | trucks, tractors, and other vehicles with a slow diesel |
| Bike | motorcycles |
| Race, a digital dash | only when picked |
| Minimal, no background | only when picked |

The green arrows flash while an indicator is on; tap D-pad left or right for them. They keep their own beat, not that of the car's lamps.

The gauge and menu are part of the game's own picture. In the pause menu, the map, loading screens and fades they disappear, and all buttons
go back to the game. The same goes for whenever the game takes the controls while you sit in the car, as in a mod shop or a scene, and for the
slow-motion shot of a crash. After a crash you drive on in the gear you were in, or in neutral if the car
stands; after the rest the car is in neutral.

## Presets

The keyboard and the controller each have their own driving settings, and the last one you used decides which apply: the preset,
**Clutch**, **Stalling**, **Launch Assist**, **Clutchless Shifts** and the clutch and downshift sliders. In the menu you change those of the
device you use it with; both presets are always shown. In `mt.ini` the keyboard's are in `[keyboard]`.

**Driving Feel > Controller Preset** and **Keyboard Preset** set how much is done for you: Easy (the default) or Hardcore. The car is
the same in both. Easy slips the clutch for you as you pull away and smooths out a missed downshift; Hardcore does neither, turns clutchless
shifts on, and lets a rushed shift grind. Anything you change yourself makes it Custom.

Older versions also made the engine lighter and the stall harder on Hardcore. If you had one of the two presets, `mt.ini` gets the new one by
itself; settings of your own stay.

## Automatic clutch

With **Clutch: Automatic** (`auto_clutch = true`) it is a sequential box: you only shift. The engine never stalls, the car waits in gear until
you give gas, and LB and D-pad right stay the game's. Most of what follows is about the manual clutch.

## Pulling away and stalling

- The clutch loads the engine as in a real car. Let it out without gas and the car lurches, the revs drop and the engine **stalls**. With
  gas, the pull follows the pedal; rev first for a harder launch.
- With a little gas, or some revs before letting go, the clutch is slipped for you as softly as the engine needs, so it does not stall
  (`launch_throttle` in `[gearbox]`: how little gas is too little). `launch_assist = false` in `[engine]` turns that help off.
- Up to about two thirds of the gas the clutch passes no more than the tyres can take, so the car hooks up instead of spinning its wheels. Full gas
  or high revs still light them up, if the engine is strong enough.
- `stall_lurch` sets how hard the car jumps when it stalls.
- Stalled in gear, the car rolls out against the dead engine, then stays where it is, on a hill too. Press the clutch and it can roll.
- To restart, press the start key with the clutch in or in neutral. You always start in neutral when you get in a car.
- A parked car starts by itself as you sit down, in neutral or with the clutch in. One that you left stalled waits for the start key.
- A car that needs keys has to be stolen the game's way first, hotwired or with the right tool. Until that is done the mod leaves it alone: no
  gauge, no start key.
- Already rolling, the car keeps rolling at idle without gas, in any gear, and stalls only once it has almost stopped. With Launch Assist off (Hardcore) that takes a flat road or a gentle slope: up a
  steeper hill or in a high gear the revs sink, and the engine dies unless you give gas or press the clutch.
- Braking to a stop in gear without the clutch stalls. A car that is still rolling then slows down against the dead engine, with its
  wheels turning.
- A keyboard or button clutch comes back in over `clutch_button_time` (0.1 s; raise it to feather launches more easily).

## Shifting

- **Into a gear** needs the clutch, or matching revs. Dropping into neutral needs neither. Reverse goes in below about 16 km/h
  (`reverse_max_speed`), also while still rolling forwards.
- **Revs are not matched for you** with the clutch: the game's own rev matching is switched off while the clutch slips and pulls the engine to
  the wheels' speed. `clutch_sync_time` (lower is quicker) and `clutch_bite` tune the clutch; `slip_clutch = false` gives the matching back.
  Shifts made without the pedal (`auto_clutch = true`) are still matched.
- **Blip the throttle on a downshift.** Too few revs and the engine is dragged up slowly while the car is held back; too many shove it forward;
  a near match is forgiven, matched revs go in without a jolt. Gas while the clutch comes back in counts too, and can send the revs past the
  wheels' speed. `flywheel` in `[engine]` sets how hard a miss hits, `downshift_time` how long it lasts. A miss is as hard as the car's tyres are good,
  so it feels alike in a supercar and an old sedan.
- **The gauge lights up** after each downshift: green for a match (brighter when perfect), blue for too few revs, orange for too many
  (**Gauge > Shift Feedback** in the menu, `shift_notice` in `[hud]`). After an upshift, orange means the clutch came in well before the revs
  had fallen; it has no other effect.
- **Money shift**: in a gear far too low for your speed the driven wheels lock and the engine stalls. Press the clutch at once to save it.
  Nothing breaks for good. With the automatic clutch such a gear is refused, and with stalling off the wheels only lock for a moment.
- **Clutchless shifts**: lift off the gas and shift. The car drops into neutral, and the gear goes in once the revs match it (the mark on the
  gauge). Shifting up they fall there by themselves; shifting down, blip. After 0.8 s it is missed: you stay in neutral, and the next shift
  counts from the gear you came from. **Clutchless Shifts** in the menu (`clutchless_shifts` in `[gearbox]`) turns this on; it is off by default.
- With the phone out all buttons are the phone's, and the gear stays as it is.

## Every car is different

The mod knows about 185 of the game's cars and what they are modelled on; the others get a character from their engine, gears and class. It decides:

| | Revs | Gear lever | Gears |
|---|---|---|---|
| Superbikes | almost instant | very quick | the game's |
| Supercars | very quick, sharp clutch | quick | 6, close |
| Sports cars | quick | quick, precise | 6 |
| Light classics, such as the '85 Futo | quick, a light flywheel | crisp | 5, close |
| Sports cars of the sixties | middling, a little lumpy | notchy | 4, close |
| Modern muscle cars | strong and heavy | heavy | 6 |
| Old muscle cars | lazy, a lumpy idle | long throws | 4 |
| Everyday cars | ordinary, a soft clutch | light | 5 |
| Old sedans | lazy | vague and slow | 4 |
| SUVs and big modern cars | smooth and heavy | middling | 6 |
| Old pickups and vans | slow | slow and heavy | 4, a very short first |
| Trucks | slow to rise and to fall | the slowest | the game's |

- **The lever takes time**, from 0.02 s on a superbike to 0.12 s in a truck: an ordinary tap of the clutch is long enough. Let go much too early in a
  slow one and it grinds, and the gear waits: it slips in by itself once the revs match, or when you press the clutch again. **Rushed Shifts Grind** (`lever_grind` in `[gearbox]`) is off on Easy: the gear
  goes in anyway.
- **Real Gear Ratios** (`real_gears` in `[engine]`) gives cars the gears of a real manual gearbox, where the game often has seven or eight of an automatic. Top
  gear stays as long as the game's, and first stays near it.
- **The redline** of the gauge and the shift light is that of the dial in the car's cabin, where the mod knows it: 5500 rpm in the '85 Futo, whose engine
  reaches 7100. Where the dial turns red only beyond what the engine can reach, it is 99 % of that. The gears of such a car sit so that an upshift
  at the redline stays in the engine's strong half. Elsewhere the redline is 90 % of what the engine can turn. Another `shift_light_rpm` in
  `[gearbox]` counts for the gauge and light of all cars.
- **Cars Feel Different** (`per_car_engine`) turns the rest off, so that all cars rev, grab and shift alike. Trucks need it on: with the flywheel of a car they
  stall easily. The sliders still count: each car does what they say in its own way.
- Electric cars have one gear and are left as they are.

## Rolling, hills and drifts

- In neutral or with the clutch in, the car rolls down a slope, but stands still on flat ground and gentle slopes (less than 5 %).
- Rolling backwards, first gear and a dropped clutch on the gas spin the driven wheels forwards until the car comes round. The same goes for
  reverse while rolling forwards. Without gas the engine stalls.
- Off the gas in gear the engine slows the car: hard in a low gear at high revs, hardly at all in top gear. `engine_braking` in `[engine]`, or
  **Engine Braking** in the menu, sets how much; 0 is the game's own, which is barely there. A little gas eases it, the clutch ends it.
- Lifting off in a drift, the revs and the wheelspin fade instead of dying at once, so you have time to catch it or shift. `drift_momentum` in
  `[engine]` sets how long they last, 0 for the game's own. Real gas takes over from it, either brake or the clutch ends it, and driving
  straight is not affected.

## Handbrake

The **P** at the bottom of the gauge is red while the handbrake is on, grey while it is off.

- Tap the handbrake button (Space, A or Cross) while you stand to set or release it. Held, or pressed while driving, it is the game's own
  handbrake for slides. The mod makes it strong enough to lock the rear wheels in any gear. Press the clutch as you pull it: an engine left in
  gear works against it, and can stall.
- It comes off by itself as you pull away: in gear, with gas, when the clutch bites. Drop the clutch without gas and the engine stalls against it.
- Getting out of a standing car sets it, and it is still on when you come back. The mod remembers the last eight cars.
- Jump out of a moving car and nobody sets it. In gear the engine stalls and slows the car; in neutral it rolls on, on a hill perhaps for good. Its
  wheels straighten. If it has stopped by the time you drive another car, its handbrake is set.
- Another car has it on if its engine was off, and off if you took it from somebody.
- `handbrake` in `[controls]` has to match the game's own handbrake button, which the mod does not change.

## Vehicles without engine data

The game does not simulate the clutch of some vehicles, so the mod cannot simulate their engine either. With a single gear, such as a crane on
tracks, there is nothing to shift: the game drives them as usual, without the gauge. The others get a **limited
manual** mode, and the mod says so once you drive: the gears and the clutch still work, but each gear only takes the gas away at its share of the
vehicle's top speed. Top gear goes as fast as the game allows. Such a vehicle does not stall, and hills, brakes, handbrake and reverse are the game's.

Planes, helicopters and boats are the game's altogether: no gauge, no gears, and every button does what it does without the mod. The menu opens only with
its key there.

An engine that does not start after several tries is given back to the game, pedals included. Press the start button to try again.

## Engine, sound and rumble

- How an engine revs and how heavy it is depends on the [car](#every-car-is-different). With gas a truck's clutch always slips a little, even with Launch
  Assist off, or its first gear would spin the tyres.
- In neutral or with the clutch in, only your pedal moves the revs: `rev_rise_time` and `rev_fall_time` in `[engine]` set how fast. The engine
  sound follows them exactly.
- Coasting in gear, the engine sound keeps some load, so it is louder: `coast_sound`, 0 for the game's own sound.
- The game's own rumble stays as it is, so sitting and cruising feel as without the mod. The mod only adds what the game knows nothing of: a light
  buzz where the clutch bites and a shake when the engine struggles below idle, both only while the game's own rumble is still, and short hits
  for a stall, a missed downshift, a refused gear and a money shift. A gear that goes in is a soft click or thunk, and a matched downshift stays
  silent. `rumble` in `[general]` or **Controls** in the menu sets the strength, 0 is off. On PengVIn the mod cannot tell when the game rumbles.
- On PengVIn a DualSense's gas trigger (R2) tells what happens while you press it: a light tremble while the clutch slips, a slow
  shudder when the engine is about to stall and a faint flutter right at the rev limit. Otherwise the trigger is free. The
  brake trigger stays the game's, and so do both on foot and with manual mode off. `trigger_effects` in `[general]` or **Controls** in the
  menu sets the strength, 0 gives the trigger back to the game. PengVIn has to be [allowed to write to the controller](pengvin.md#dualsense-triggers).

## Controls in detail

Change the controls in the menu under **Controls**, or in `[controls]` in `mt.ini`.

**Bindings**
- **Gear Keys** gives each gear its own key or button (`gear_1` to `gear_6`, `gear_reverse`), empty by default. USB gear levers are not supported.
- `toggle_mod` can hold a key that switches manual mode directly; it is empty by default.
- A button can also be a trigger (`PAD_LT`) for an analog clutch.
- The middle and side mouse buttons can be bound too (`MOUSE3` to `MOUSE5`); a wheel cannot be the clutch.

**The game's own buttons**
- In a car, hold **View** and the other buttons are the game's own: hold LB for the weapon chooser, tap B for the headlights, X hits someone
  beside the car. You can let go of View once the other button is down. A tap on View still opens the map, when you let go of it
  ([on PengVIn](pengvin.md#what-differs-from-windows) a DualSense's Create changes the camera instead).
- On foot and with the phone out View is only the game's. `game_buttons` in `mt.ini` picks another button; leave it empty to turn this off.
- While the engine runs, D-pad right is the game's too: a tap works the indicator.
- While you hold the D-pad for one of the game's menus in the bottom right corner, or have the phone out, the gauge makes room for them.
- While the clutch is held, RB (the middle finger, or shooting) does not reach the game. With the clutch out it works as usual.

**PlayStation controllers**
- The menu and the lesson use its names: LB is L1, B Circle, X Square, Y Triangle, Menu Options, and View is Create, the small button left of
  the touchpad. If the wrong ones show, set **Controls > Button Names** (`button_names` in `mt.ini`). `mt.ini` itself always uses the Xbox names.

**Keyboard and mouse**
- The runners turn many keys into controller buttons. While you drive, the mod keeps its own keys and buttons from the game, and does not take
  the game's keys for a controller. It knows the runners' default keys only: if you changed those, a key can do two things at once. Keys the
  runner handles itself, such as N (horn) and H (headlights), cannot be kept from the game.
- One flick of the mouse wheel is one gear. While it shifts, it does not switch weapons, except with Tab held.
