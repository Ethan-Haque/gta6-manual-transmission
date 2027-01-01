# Reverse engineering

What is known about the drivetrain of Scarlett 1.0.2.1, and why the mod does things the way it does. For finding the game's fields again after
an update, see [Mapping the game](mapping.md).

**How to read it**
- Addresses such as `0x519D530` are relative to the game image.
- `c16+0xE0` is offset `0xE0` in component 16 of the vehicle, `e+0x70` an offset in the vehicle object itself.
- A plain offset such as `+0x34` belongs to the object that the section is about. The *vehicle simulation* is what the physics steps work on.
- "Recorded" means measured in the game, with the mod's own recordings.

**Where to find it**
- **Drivetrain**: [Clutch](#clutch) · [Engine](#engine) · [Pulling away and idle](#pulling-away-and-idle) · [The game's rev matching](#the-games-rev-matching) · [Clutch and wheels off the gas](#clutch-and-wheels-off-the-gas)
- **Wheels and body**: [Tyres](#tyres) · [Wheels](#wheels) · [Standing still](#standing-still) · [Handbrake](#handbrake) · [Steering](#steering)
- **Kinds of vehicles**: [Trucks](#trucks) · [Bikes](#bikes) · [Vehicles without a clutch step](#vehicles-without-a-clutch-step)
- **Dials, sound and lights**: [The dials in the cabin](#the-dials-in-the-cabin) · [Engine sound](#engine-sound) · [Indicators](#indicators)
- **Input**: [Controller](#controller) · [Other runners](#other-runners)
- **State of the game**: [Who is at the wheel](#who-is-at-the-wheel) · [Cars that have to be stolen](#cars-that-have-to-be-stolen) · [Menus](#menus) · [Texts and calls](#texts-and-calls) · [Natives and the loading screen](#natives-and-the-loading-screen) · [Moving a car far away](#moving-a-car-far-away)

## Drivetrain

### Clutch

`c16+0x70` looks like the rpm, but is the clutch's target engagement
(`c16+0x64` raw, `c16+0x68` smoothed). The physics steps rewrite all three, so the mod sets them, and
reads the real engine speed, in hooks (`src/game/physics_hook.cpp`).

While it slips (byte `c16+0x7C`), the clutch passes the smoothed engagement x a handling factor x the
engine's peak torque (`c16+0x78`). Measured on one car: 305 Nm at full engagement, for a peak of 386 Nm. At
full throttle it therefore never catches, so the mod sets an engagement of up to 2.5 while it slips.

Once engine and wheels turn alike it can still slip for a while. An engagement of 2.5 then passes 2.5 times the engine's torque out of nothing:
an upshift took a car from 17 to 25 m/s in half a second. `SlipClutch` stays at 1.3 from there on.

It cannot hold a standing car against a dead engine. At 0 rpm and full engagement it keeps slipping, and its torque changes sign from step to
step (+13836 and -13836 Nm, recorded in reverse on the flat): the car went on at up to 0.6 m/s with its wheels locked. So once the
car has all but stopped the mod opens the clutch and holds it with the handbrake input (`DeadHold` in `src/trans/clutch.hpp`).

### Engine

The engine is a separate object, at vehicle simulation `+0x2A0` (the gearbox is at `+0x2A8`):

| Offset | Value |
|---|---|
| `+0x30` | throttle |
| `+0x34` | speed, rad/s |
| `+0x3C` | torque |
| `+0x70`, `+0x74` | maximum and idle speed, rad/s |

Off the gas its torque is -0.0042 Nm per rpm, in every gear (recorded in one supercar with 575 Nm: -33 Nm at 8000 rpm). With the clutch closed the
torque for the wheels, the first float of the vehicle simulation, is exactly that times the ratio (without its sign).

Changing that float after the engine step does nothing: the car slowed as if it was not there (recorded, 1300 Nm). A step runs in this order, in
both solvers (`0x5190AC6` and `0x26FA7A` on): drivetrain (`0x519B420`, with the clutch step inside), brakes (`0x5192470`), wheel integrator
(`0x4EC7420`), engine (`0x5198890`). The drivetrain already hands the torque out: each entry of the wheels' torque list gets `+0x2C` += torque x its
share (`+0x08`), and the integrator gives it the sign of the ratio. So the mod adds its engine braking there, in the brake hook
(`brake_with_engine` in `src/game/physics_hook.cpp`; `engine_brake` in recordings). Recorded there, the car
slows as its mass of about 1.7 t asks for: 2.9 m/s2 in first at 13 m/s, 1.2 before.

The clutch can carry a torque proportional to its smoothed engagement (`0x5199BB0`), which beats the
engine from about half engagement.

### Pulling away and idle

Below idle road speed the engine step holds the engine at idle whatever the clutch takes from it. In first,
one car's clutch passed 3680 Nm to the wheels at any throttle, while the engine made 22 to 258 Nm: the car
drove off by itself. So the mod simulates the engine then (`src/trans/launch.hpp`), sets the engagement that
passes only its torque, and leaves the game's engine at idle or above. Full engagement is taken as 0.85 x peak
torque (gearbox `+0x68`); that was 0.79 to 0.85 in recordings, and depends on the handling factor.

As the wheels come down to idle with the clutch closed, that clutch passes all it can for one step (10600 Nm at the wheels, recorded
on an 18 % hill), which throws the car back above idle: it climbed on for ever. So without Launch Assist the simulated engine
takes over at 1.05 x idle off the gas, and hands back at 1.1.

In first its idle control then aims at 6 km/h instead of idle, though never below 0.7 x idle (it dies at 0.5): at idle a car with a long first gear
rolled along at 8.5 km/h. The game's engine still turns at idle, so its clutch can push such a car but not hold it back: it slows
down by itself, and downhill it stays faster.

With gas, the driven wheels can jump past the engine in every other step, and the clutch then brakes them: +884 and -5063 Nm in turn held a car
at 7 km/h for 2 s on half to three quarters of the gas (recorded). So with gas the launch engine opens the clutch while they are ahead.

### The game's rev matching

While the clutch slips (gearbox `+0x6C`) and the wheels turn faster than idle, the drivetrain step
(`0x519B420`) hands the wheels' speed to the engine throttle function (`0x519CB10`) as a target. That
works the throttle whatever the pedal does: a built-in rev match, blips included. The target comes from
`0x2C6260`, which nothing else calls; -1 turns the matching off.

With the clutch open the game gives the engine only 0.2 to 0.3 throttle at full pedal, and selecting a
lower gear raises its speed by 200 to 300 rpm. The mod therefore sets the speed (`+0x34`) itself then.

### Clutch and wheels off the gas

The clutch step's `wheel_speed` follows the driven wheels under power, but the car's speed off the gas: in one slide
it asked for 1374 rpm while the wheels turned at 6784. The mod uses the faster of the two, which is also `wheel_rpm`
in recordings (older ones have the game's value).

With the clutch closed and no gas, a sliding car's engine and wheels lose 15000 to 20000 rpm/s. The clutch can still
slip when the two speeds are within 3 %; at engagement 1 it then stays that way in a high gear, and the game's rev
matching cuts the throttle to the wheels' speed. The mod keeps the raised engagement until `+0x6C` clears.

The clutch torque (`0x51999D0`) depends on that flag. Set: engagement x peak torque towards the engine's speed. Clear:
only the engine's own torque, whatever the engagement, so an engine speed the mod sets does not reach the wheels.
`0x519C6A0` updates it right after the clutch step: set, it stays set while the speeds differ or the torque is too
much; clear, only too much torque sets it. To hold the wheels (in a slide, or locked by a money shift) at a simulated speed the mod sets it in the clutch step.

After `SET_VEHICLE_ENGINE_ON` the engine stands at 0 rpm while the starter turns it, for about 0.4 s in one recording. A
clutch at full engagement locks the driven wheels in that time, so the mod only lets it drag then.

## Wheels and body

### Tyres

Forward force follows the slip of the driven wheels, (wheel - car) / car, alike in all cars. Recorded, in m/s2:

| Slip | supercar, strong SUV | pickup | muscle car of 1969 | sedan of 1985 | semi |
|---|---|---|---|---|---|
| 3 to 5 % | 4.6 | 4.3 | 1.8 | 1.5 | 1.0 |
| 8 to 12 % | 9 to 11 | 9.6 | 4.3 | 4.3 | 2.6 |
| locked or spinning | 20 | 13 | 7.5 | 5.8 | 4.5 |

The wheels are so light that a clutch stronger than the tyres has them at the engine's speed within 0.1 s. Dragging an engine up it then pushes the car
instead of braking it (off the gas from 14 to 18 m/s), and pulling away it has nothing left to slip against. So `src/trans/tyres.hpp` limits the slip.

### Wheels

The physics step keeps each wheel's state at vehicle simulation `+0x1270 + 8 x i` (`+0x14` rotation in
rad/s, kept for the next step, `+0x18` the one before it). The game draws a driven wheel from
that rotation, but one that is not driven from the car's speed (`0x518DA30`), so only a driven wheel can
visibly stand still.

The torques on the wheels are in a second list at vehicle simulation `+0x6D0 + 0x70 x index` (count `+0x6C4`; index of wheel i
at `+0x1320 + 4 x i`): `+0x14` and `+0x18` rotation before and after the step, `+0x38` brake, `+0x3C` handbrake, `+0x40` a
third one of unknown origin. The integrator (`0x4EC7420`) lets those three together bring a wheel to exactly 0, never past it.
Recordings from before the `wN_drag` column have other values under brake and handbrake.

A driven wheel that stands still stays at 0 until the car does 0.5 m/s, even with all three torques at 0; the car slides on it,
on gentle slopes at a steady speed (0.055 m/s on 0.7 %, 0.24 m/s on 6.4 %). Once it turns it keeps rolling, down to about
0.05 m/s. So the mod sets a wheel that lags behind to the road's speed, in the engine step, which runs after the wheels are done,
and holds a car that stands on less than 5 % (`src/trans/parking.hpp`).

### Standing still

A standing car creeps while its body is awake in the physics, on locked wheels and with next to no velocity: 80 mm/s, recorded in a truck.
Each frame moved it by 1.760 or 2.184 mm, which fits whole float steps of 0.49 mm (a coordinate of 4 to 8 km), so the game's own rounding is
the likely cause. Asleep it does not move. Two things wake it: any pedal the game gets, also when the simulation gets only 0.001 of it (the
touch for the reversing lamps too), and an engine above half its range (3400 rpm for 800 to 6000), seen on every rev of a recording. So a
car that stands with the clutch open gets no pedal (`src/trans/pedals.cpp`), and its engine (`+0x34`) stays at idle for the game while the
mod keeps the real revs for the gauge, the sound and the clutch (`g_resting` in `src/game/physics_hook.cpp`).
The slip is there while driving too (60 to 130 mm/s along the car, either way), where nobody sees it, and it lasts until a stopped car falls
asleep: 1.0 s with the clutch open, no pedal and the hold on, in which a car moved 6 mm (recorded).

`SET_ENTITY_DYNAMIC` (`0x09931CBB0403BB8C`, from VISE's list) with `false` puts it to sleep at once, but **do not use that**. In about every other
wake the first step (25 ms) then runs without wheels: the brake function gets 0 of them on the ground, the car falls freely (0.245 m/s), drops
15 to 20 mm, and the suspension throws it back up. Who wakes it makes no difference. A car that fell asleep by itself never did that, in over 60 wakes.
With `true` it only wakes. The mod needs that (`trans::Waker` in `src/trans/parking.hpp`): neither the clutch's torque nor the starter wakes a
car, and without a pedal the game even lets one fall asleep in the middle of a stalling engine's lurch.
The position in the vehicle object (`e+0x70` in 1.0.2.1, found by the forward vector) is relative to a cell of the map, 32 m wide:
it jumps by 32 at the edge. `SET_ENTITY_COORDS_NO_OFFSET` wants the one in the world, as `GET_ENTITY_COORDS` gives it. Recordings
have that one since the test driver came (`pos_x` to `pos_z`; older ones the cell's) and the throttle the simulation gets
(`sim_throttle`).

Given far more torque than the engine makes (a stalling engine's lurch on a car with a short first gear), the game's clutch snaps the
driven wheels onto its own engine, which never goes below idle: for one step in three they turn at exactly idle speed, though the car is
slower. So wheel speed alone does not show that a car has got going; the road speed does. The game's stick has a dead zone of 21 %.

The brake function (`0x5192470`) gets the number of wheels that touch something, and gives a car a tiny brake (0.1) only when that is 0. The mod
took it for a flag of special vehicles, so a rolling drag of its own never worked on the road. It is gone: the game's own is 0.3 m/s2 (from
coasting recordings), and with the mod's 0.29 on top a car would hardly roll down a 6 % hill.

### Handbrake

The drive input of the physics step has the handbrake at `+0x1C`. `SET_VEHICLE_HANDBRAKE` does not show there: in recordings it stays at 0 to
0.15 for seconds with the native on. Values of 0.45 to 0.98 follow the slope and are the game's own hold.
The handbrake button gives a fixed value, 0.285 in one car: 1758 Nm on each rear wheel, where first gear pushes with 4000. The value does not
tell whose handbrake it is; the mod goes by the button (`pulled`) and then writes 1 as well. So the mod writes 1 there while its
handbrake is on (`src/trans/handbrake.hpp`, `parked` in `src/trans/drive_input.hpp`), and also calls the native.

### Steering

The vehicle's controls (component 12) hold the steering under the hash `0x74D5E091`, left positive, and the player's stick or keys under
`0x2F9D3562`. The drive input of the physics step gets a copy at `+0x20`, less the steering assist of the step before (`+0xF0` of the
simulation), at `+0x24` the stick, or the steering again when no player drives, and at `+0x34` a mode.

`0x5135CA0` turns the wheels, for both solvers. It gets the simulation (its vehicle at `+0x08`), the steering, the rear steering, the
assist, the mode and the wheels' velocities. A wheel goes to steering plus assist, times the lock (`0x4FE3520`). The assist (`0x5138AF0`)
countersteers. In mode 0 the wheels turn the way the car moves, like casters. The mode was 2 with the player driving, 1 while they climbed out,
and 0 in most of the log once they were out.
A wheel's angle in radians is at its `+0x12BC`; bit 8 at `+0x1198` is set for those that steer.

The game goes on to steer a car the player gets out of. Recorded: pedals off and the handbrake at 0.585 as they start to climb out, then the
steering grew to 0.87 within a second and turned the car by 25 degrees, 1.7 s before `0xE5D157829F6B52FE` said they were out. After that it was
at 1.0 or -1.0 for seconds. From the first of these moments on the mod gives `0x5135CA0` its own steering, which goes to 0, and no assist
(`src/trans/left_steering.hpp`). Two things did not keep the car straight: 0 in the drive input, and the native `0x1611B03C7B2551EE`
(vehicle, float), which writes the control. In mode 0 the wheels ignore both. What turned them in mode 1, while climbing out, is not known: the
assist was not logged then, and was 0.01 at most in the four exits logged since. With the hook the wheels stayed at 0.00 rad in all four.

## Kinds of vehicles

### Trucks

A semi in 1.0.2.1: 650 to 2200 rpm, 1850 Nm, 7 gears, first 13.8 and reverse 22 in all, about 13 t by its recorded launches.
At full pedal with the clutch biting, its engine made only 7 to 27 % of its torque on average: the game's throttle does not
follow the pedal then. `launch.hpp` therefore takes the pedal as the least the engine gives.

### Bikes

A bike in 1.0.2.1 (1000 to 6000 rpm, 97 Nm) has 4 gears and no reverse: the index of reverse (`c16+0xF4`) is -1, and first gear is index 0. In cars
reverse is 0 and first 1. So forward gear n is index reverse + n (`src/trans/gear_hold.hpp`). Only its first two wheels exist.

### Vehicles without a clutch step

For a crane the clutch step (`0x519D530`) never ran with the gearbox of its component 16, in three minutes of driving; a normal car's runs within
30 ms. The mod drove it all the same, and in one gear its speed kept climbing. There is no recording of it, so the cause is not known. Suspects: the gear
written into component 16 every tick, `apply_intent` turning a brake of the game into gas, and an engine speed left over from the car before. The mod now
does none of these until the clutch step has run for the vehicle (`limited()` in `src/mod.cpp`, `stepped()` in `src/game/physics_hook.cpp`).

Recorded since: class 10, on tracks, 2 gears in all (17.57 and -17.57), estimated top speed 6.8 m/s; it reached 6.0. Its steering drives the tracks: in
neutral, without any gas from the mod, it turned 130 degrees and did 1.4 m/s. The mod therefore leaves one-gear vehicles without a clutch step to
the game (`one_speed()`).

The top speed for the gears of the others comes from `GET_VEHICLE_ESTIMATED_MAX_SPEED` (`0x6EAD60F401AD0CBB`, m/s). The log has it for every vehicle the player
gets into, with `GET_VEHICLE_CLASS` (`0xB9A1D69F41F0839E`), the gear count and the index of reverse. Both natives are from VISE's list.

The class numbers are those of GTA V as far as seen: 1 sedan, 2 SUV, 3 coupe, 6 sports, 8 motorcycle, 10 industrial, 11 utility (a tractor), 12 van,
20 commercial. 29 is new and was seen on ordinary cars (5000 to 6400 rpm). The gauge's Auto style uses them (`src/hud/look.hpp`),
and guesses the age of ordinary cars from their number of gears.

A plane is class 16 (7 gears in all, estimated top speed 85.8 m/s), and its clutch is not stepped either. With limited manual the mod came and went in
the air, probably because `game_state::paused()` takes a world without any clutch step for a pause, and there is one only near traffic. The mod
leaves planes to the game, and with them classes 14 and 15, boats and helicopters in GTA V
(`src/trans/not_driven.hpp`). 14 has been seen since, on a vehicle with 2 gears in all; 15 has not.

## Dials, sound and lights

### The dials in the cabin

The tachometer in the cabin shows the engine's real revs: 3489 and 5612 rpm in the '85 Futo, 6334 in the Growler, all where the dial has them. While the
mod leaves the engine of a standing car at idle (see [Standing still](#standing-still)), so does the needle, whatever the gauge shows.

Its red has nothing to do with the most the engine can turn:

| Car | Red from | Engine's maximum |
|---|---|---|
| '85 Futo | 5500 | 7100 |
| Growler | 6000 | 8000 |
| Banshee | 6000 | 5700 |
| '07 Buffalo | 7500 | 5750 |

No place in memory fits even three of these: searched were the vehicle object, all its components, the vehicle simulation, and what those point at (one
pointer away, two for the simulation, the object and component 16), as rpm, hundreds and thousands of rpm, rad/s and a share of the maximum
(`tools/drive/find_redline.py`). So it is most likely only painted on the dial. The '85 Emperor has no tachometer.

Of the 185 models in `src/trans/car_catalog.cpp`, 124 have a known red, and in 41 the engine reaches it. In the other 83 it begins at or beyond the
engine's maximum. The rest have no red or no tachometer, are electric, are bikes or trucks, or hide it behind the wheel.

Cars share dials, and the same dial has its red in the same place. Where the wheel hides the start, the value comes from another car with that dial:

| Dial | Red from |
|---|---|
| Digital, yellow gear digit and "RACE" | 6500 |
| White numbers to 7, thin outer arc | 5500 |
| Red 6 and 7 with a red arc | 6000 |
| Red 7 and 8 with a red arc | 7000 |
| White 7 and 8 with a short red arc | 7500 |
| Hundreds of rpm, 0 to 70, thin red line | 6200 |
| Hundreds of rpm, 0 to 80, red block | 7000 |
| Red 5 and 6, to 6 | 5000 |
| Blue wedge at the bottom of the range | 6500 (red marks from 5000, solid red from 6500) |

### Engine sound

The engine sound does not read the engine's throttle or torque, nor `c18+0x128`: raising them was not
audible. `0x83E8E0` collects its inputs into a struct: `+0x00` revs (0 idle, 1 maximum), `+0x08` and
`+0x0C` throttle (from component 12), `+0x10` maximum torque, `+0x14` brake, `+0x18` gear count,
`+0x25` engine on. The mod changes the throttle there, which nothing but the sound uses.
The sound then smooths revs and throttle; setting bit 1 of `+0x3AC` and `+0x3C0` in the sound object skips
that once, as the game does itself in places.

### Indicators

A tap on D-pad left or right works them; holding the button opens a menu. `0x72108D977846C5D0` (vehicle, side; 1 left, 0 right) tells whether
that indicator is switched on. It has no known name; ViceHook's list describes it from the game's code, and it has not been checked in the game
yet. The log has every change (`Indicators: left on, right off.`). The hazard lights are a third light of their own, and no native that reads
them is known.

## Input

### Controller

Under VODKA the controller's motors do not answer to `XInputSetState` (no controller in any slot), only to the game's own
GameInput: `IGameInputReading` slot 6 gives the device, whose slot 10 is `SetRumbleState`. The mod hooks that slot, as it
hooks `GetGamepadState`, and passes on the stronger of the game's rumble and its own. On PengVIn it
calls `input_more.rumble` instead, which does the same and ends by itself after the time it is given.

The game passes its controller effects (trigger resistance and vibration, light bar) as a list to a function at RVA `0xC16250`, which it reaches
through a pointer at `0x65F1CF0`. An effect is an object whose second table entry tells its kind; at +8 is the target (0 and 1 the motors, 2 and 3
the left and right trigger, 4 the light bar), at +16 the values. Kinds: 2 off, 3 resistance, 4 weapon, 5 vibration (start 0..9, amplitude 0..8, Hz),
7 resistance by zone, 8 slope, 9 vibration by zone. This function only handles kinds 0, 2 and 10 for the motors and skips everything for the triggers. PengVIn puts its
own function in the pointer and sends the triggers' effects to the controller; the mod goes in front of that one and adds its effect to the
end of the list, where it counts. The game calls only when it has something to send, from about 50 times a second down to once, so the mod also calls PengVIn's
function itself. PengVIn drops the trigger values of `SetRumbleState`.

A vibration moves the trigger, and the controller reports that as gas. Recorded at 12 Hz: from one frame to the next the gas jumped by 0.04 to 0.05 at
amplitude 2 and 0.15 at 6, in peaks 83 ms apart, and a gas held at 0.36 read 0.13 to 0.31. Amplitude 1 at 30 Hz (0.01 to 0.02) is no more than
a free trigger, and the motors in the grips do not move it. So while the car pulls away the mod stays at 1.

VODKA reports the keyboard as pad buttons (its `bindings.ini`), and lets go of such a button some frames after the key. In a
car Shift and Tab become no button, E is D-pad right, Q RB, X X and R B. The game reads the pad with `GetGamepadState` only:
in a recorded drive no other reading method was called, and a hidden LB never reached it. The mouse, wheel included, comes
through `GetRawInputData`.

A button must be hidden at the reading that brings its press. The menu's first combo, RB + D-pad up, was only hidden from the next
tick on: the game saw it for about 20 ms, and the phone came out 30 ms later. `view_layer.hpp` therefore decides on the thread that
reads the pad.

PengVIn splits a DualSense's Create from View once it can read the touchpad: the click is View, and a press of Create asks the game's
view update for a camera change (`create_and_touchpad` in its `evdev.rs`). The pad a mod gets then has no Create; only
`input_more.pad_extras` tells. The camera change is left out only for a pad whose whole reading is blocked, so `on_gamepad` returns
`UINT32_MAX` for the one reading with the press. Sticks and triggers are blank in it too. A View press on the pad
opens the map as well, so for a tap of Create the mod does not send it but injects PengVIn's camera key V for 60 ms, which asks for the
same camera change.

### Other runners

LMB 0.8.1 was driven with a controller and the keyboard: every hook installs, reloads and detaches, and hidden buttons do not reach the game. The same goes for
LARP, and for VIctory Bogdy 2.7 with the keyboard, next to its BogdyMenu and ViceHook. LARP (larp-amd 4.6.1) and LMB 0.8.1 log the same game image
(`b99f876b...`) and answer `GameInputCreate` themselves, as VODKA does. The bindings built into VIctory Bogdy 2.7 are the same
as VODKA's; LARP's `bindings.ini` is a part of them (no X, E, C, Mouse4 or Mouse5),
but it has built-in keys too: E is RB there. `runner_keys.hpp` joins them all. In LMB, Shift, Space, E, Q, F
and Esc become the same buttons as in VODKA, X none. Its wheel also becomes a D-pad left or right press of 25 to 50 ms, about 40 ms
after the raw input and even when that hides the wheel (`wheel::echo`). W and S are gas and brake only with its **Keyboard driving**
on; without it they are the mouse buttons. It also looks for a `truekeys` keyboard mod.
LMB 0.8.1 loads every `.dll` in `mods` beside its launcher, `bin\mods` and `%LOCALAPPDATA%\larp\mods` once the game image is ready; of
files with the same name only the first is loaded. `LARP_NO_MODS=1` turns that off.
On a screen wider than 16:9 LMB leaves the phone and the D-pad menus in the middle 16:9, where the other runners have them in the corner of the screen; its
**HUD Placement** moves only the radar, going by its description. The mod knows LMB by the `lmb.toml` beside its launcher (`platform::centred_menus`).

### Darner

Read from its source (v2026.12.26.01) and driven by hand with a DualSense and the keyboard. `darner.exe` starts `native\darner.exe`, which is the game's own program with
`darner_native.dll` added; it shows mods the original's headers. It loads `.dll` and `.asi` files from `mods` beside `darner.exe`, one folder up, in
`%LOCALAPPDATA%\darner` and in `native`, before the game runs. `DARNER_NO_MODS=1` turns that off.

- It replaces the engine's functions that read pads and keyboard, and takes out the game's only call of `GetGameInput` (`+0x59258A0`, at `+0x43A0EC4`),
  so the object at `+0x9AB15E8` is never made. That function makes it when it is missing, so the mod calls it. It leads to a stand-in library of
  Darner's, and from then on the pad **and the keys** of every frame go through that one's method tables to the game: `GetGamepadState` (22),
  `GetKeyCount` (14) and `GetKeyState` (15). Its `SetRumbleState` reads as if it did nothing, but the
  mod's rumble is felt in the game.
- It hooks the script update (`+0x4F677A0`) first, with a near jump over the first 12 bytes. The mod's hook goes in front of it.
- Its default controls, TrueKeys, take the keys from the engine's key table, so W and S are no triggers. `key_route.hpp` tells that by a pad that
  rests while W is held at the wheel; in LMB without its keyboard driving W is the stick, so the whole pad counts. With the controls set to
  **Darner** in F1 the keys are a pad.
- Create is a modifier of Darner's own and not View; the touchpad's click is View. `DARNER_PS_CREATE_SELECT=1` makes Create View too. Darner reads that
  at the first press of Create, so the mod sets it when it is loaded, unless it is set already. Reloading the mod later does not help.
- View comes up to 120 ms late (`chord_gate.rs`), and by the source a button pressed in that time reaches the game first. In a
  drive, Create and Triangle pressed together opened the menu all the same. View + Menu opens Darner's F1 menu and
  never arrives, so the developer pages need a key there.

Vodka Continued 1.1.2 goes on from VODKA 0.9.2: `vodka-continued.exe`, with `mods` beside it. Driven by hand: every hook
installs as in VODKA, and Create is View without help. Its native renderer is experimental.

### Tequila's native mode

Read from its source (v0.8.2 to v1.1.0), and 1.1.0 driven by hand with a DualSense, keyboard and mouse. `tequila.exe` is then the game's own program with Tequila's code added. It replaces the engine's
functions that read pads and keyboard, and has a stand-in GameInput library for mods (`gameinput_shim.rs`).

- **The game's import of `GameInputCreate` must stay as it is.** With another address in it Tequila takes the mod for one with a mouse look of its
  own and turns its own off: the mouse still shoots, but no longer turns the view. The mod did that from 0.1.3 to 0.1.6.
- Since 1.0.0 it notices a changed method table instead (`shim_wrapped`), and leaves the mouse look on. Each frame it puts the pad, with what
  keyboard and mouse press on it, through `GetGamepadState` (22), and takes the answer if it differs. Up to 0.8.2 only the import made it ask.
- Create held gives nothing: it becomes a View of 60 ms once it is let go (`create_tap.rs`). `LARP_PS_CREATE_SELECT=1` makes it View for as long as it
  is held. Tequila reads that when its input starts, 1.5 s after it loads the mods, so the mod sets it when it is loaded, unless it is set already.
- The game's header has the size of the whole program in it, which is larger than the original's. Up to 1.0.0 it shows the original's only while the
  mods load, so a mod that looks for that size finds the game or not by chance (`src/core/image_match.hpp`).

## State of the game

### Who is at the wheel

`0x011502588BA7C4E6` is `GET_LAST_PED_IN_VEHICLE_SEAT`, though some lists call it `GET_PED_IN_VEHICLE_SEAT`: it names who left the seat last,
nobody in a car that spawned with its driver, the victim in a stolen one. The mod once took it for the driver, and let the player drive a taxi from
the back seat. Who sits there now is `0x8F49AC9944BF22DD` (vehicle, seat; -1 is the driver's). `0xE5D157829F6B52FE` names the vehicle also while
the player climbs in or out, when the seat is empty; `src/trans/at_wheel.hpp` decides then by the seat the player uses
(`GET_SEAT_PED_IS_USING`, `0xDDD5FF1AB18934A8`). The names are from VISE's list.

Getting out takes 1.3 to 1.9 s by that, and the engine stops early in it (logged). `IS_PED_EXITING_TRANSPORT` (`0x9FEA8FB799F9C643`; ped, vehicle; from
VISE's list) tells from the start: it said yes 0.17 s after the button (logged once). `src/trans/getting_out.hpp` believes its yes once it has said no in
the same car. Its no overrules what the car's controls look like: with the clutch in, a car that rolls to a stop gets no pedals and a handbrake of
0.24, as when the driver climbs out. The mod then gave L1 back to the game while the player stayed. The log has every change (`Getting out: ...`).

PengVIn calls `on_key` for the repeats of a held key too. A mod that takes a repeat takes the key from the game until it is let go.

### Cars that have to be stolen

Whether a car has to be stolen first is in the flags at `c18+0x10`: bit 12 never unlocks, bit 13 needs keys, set by the natives
`0xEF7185CF3B34C7C6` and `0xE0EF4FFB6A7C23C7` (`_SET_VEHICLE_NEVER_UNLOCKS` and `_SET_VEHICLE_NEEDS_KEYS` in VISE's list). `0x4ED3FB8C7EAA94AF`
(vehicle) tells whether either is set; it has no known name. The function at `0x57F6890` clears bit 13. Bit 2 is the running engine
(`GET_IS_VEHICLE_ENGINE_RUNNING`, `0xD33613CFE552CF8A`). Read from the game's code; in two
hotwired cars the native said yes for 2.3 and 2.7 s, then no, and the engine ran 0.3 s later. `SET_VEHICLE_ENGINE_ON` starts such a car all the
same, and it then drove without steering, so `src/trans/theft.hpp` keeps the mod off it until the game is done.

### Menus

No native for the pause menu is known in this build. While the pause menu is open the script update and
the pad reads go on, but no vehicle's clutch step (`0x519D530`) runs, so that is how the mod tells
(`src/game/pause_gate.hpp`). In a frame hitch the scripts stand still too. The clutch step runs only while
some vehicle is simulated: on foot with no traffic near, the world looks paused.

In a mod shop the physics goes on, and the mod's pedals go around the game's lock of the car: it could be driven about in the shop. Seen on three
visits: driving in and out, neither `IS_GAMEPLAY_CAM_RENDERING` nor `IS_CINEMATIC_CAM_RENDERING` is true. In its menu the ordinary camera is back, and
the game's own drive input has no throttle, no brake and a fixed handbrake (0.54 in a supercar), whatever is pressed. It holds a car on a slope in much
the same way, and in a garage while the player gets in, for 3 to 5 s with the engine off, or out. So `src/game/control_gate.hpp` only counts it inside a
building (`GET_INTERIOR_FROM_ENTITY`, 0 outside) and right after a scripted camera.

A Pay 'n' Spray brakes the car instead. Seen on two visits; rolling in was recorded once, in reverse: about 0.1 s after the interior is known the game's drive input has no
throttle, even with R2 fully pressed, and a brake of 0.0045 while the car rolls in for 3 s. Then the brake is 1, and the handbrake 0.54 a moment later.
The ordinary camera shows until the car is painted. So inside a building, a brake that the player does not press is the game's. The gas
counts as that pedal while the car rolls against its gear, since the game then brakes with it. At a garage door the
game brakes the car, too, for 0.33 s, so it counts after 0.6 s. In a Pay 'n' Spray it lasts 2.6 s and more.

The slow shot of a crash is the cinematic camera with slow time, down to 0.19 of `GET_FRAME_TIME` over the real time. The log has every change (`Control: ...`).

`_GET_SCRIPT_TIME_SCALE` was exactly 0.10 for seconds at a time in several logs, in cars and on foot, and 1.00 otherwise, apart from 0.20 and 0.25 in
scenes and crash shots. The mod takes 0.10 for an open radio or weapon wheel (`ControlGate::wheel_open`) and gives the buttons back. With that the
radio's tabs could be scrolled in PengVIn. Whether focus mode sets it too is not known. The log has it as `wheel open`.

Of no use for this: `0xBF3072E0CFFAE89E`, called `IS_PLAYER_CONTROL_ON` in VISE's list, only tells whether some object exists, and says no while driving
too. `_IS_ENTITY_FROZEN`, `_GET_IS_VEHICLE_SCRIPT_CONTROLLED` and `_IS_IN_SCRIPTED_ACTION` stay false in the shop.

Beside a parked electric car with nothing else near, nothing is simulated, which looks like a pause (`src/game/pause_gate.hpp`).

### Menus in the bottom right corner

`IS_CONTROL_PRESSED` (`0x6A8DA5B50C5DE432`; 0, the action's joaat; from VISE's list) tells what the game was told to do, whatever key or button it was.
PengVIn merges its keys into the pad after the mods have seen it, so the D-pad of `on_gamepad` does not show them. Recorded in a car on PengVIn, the same with
its default keys and a controller:

| Menu | Action | Seen |
|---|---|---|
| Radio | `INPUT_PLAYER_MENU` | from the press until its wheel opens 0.23 s later. `INPUT_VEH_RADIO_WHEEL` stays off |
| Characters | `INPUT_SHOW_SWITCH_CHARACTER` | as long as the panel shows, also when PengVIn keeps it open after a tap of Alt |
| HUD view | `INPUT_SELECT_RADAR_MODE` | as long as it is held. `INPUT_REVEAL_HUD` stays off |
| Phone | `INPUT_PHONE` | for 0.03 s, then the phone's own natives tell |
| Weapon wheel | `INPUT_OPEN_WHEEL_MENU` | until 0.02 s after it opens |

The radio, the characters and the weapon wheel all set the script time scale to 0.10. A key can open the radio without `INPUT_PLAYER_MENU`: PengVIn's X
did once the two radio actions had been given to R, as it is still `PAD_DPAD_LEFT`. So every wheel but the characters' counts, and the gauge makes the
radio's room for it (`src/input/corner_signals.hpp`). How much the weapons' takes has not been measured.
The Windows runners have not been checked; the log has every change (`Menus: ...`).

### Texts and calls

An incoming text or call covers 473 x 109 in the bottom right corner, for a screen 1080 high, with the button beside it. Nothing found so far tells when
a text is there. In one recorded session these did not:

- The HUD's message manager (`+0x9E249B0`, a pointer) has 14 channels, each with the last message shown (`+0x288`) and the last one over (`+0x250`), and
  the length of its queue (`+0x1458`). `_GET_MESSAGE_REQUEST_STATUS` and `_IS_UI_MESSAGE_QUEUE_EMPTY` in VISE's list read them. Only channel 4 was
  used, once after loading. No text or call came through it.
- The message history (`+0x9E24DC8`, a pointer; its length at `+0x718`) got an entry about a second after a text was seen, of the same kind as during calls.
- The number `_GET_TEXT_MESSAGE_DATA_VERSION` returns never changed.

The phone's state (`_GET_MOBILE_PHONE_STATE_FOR_PED`) is 0 while it dials and 4 while they talk, 9 and 5 with its screen in the hand
(`src/input/phone_use.hpp`). B ends a call: with LB + B held to shift, it was over 14 ms after the game got the press. Whether anything tells that it rings was not seen.

### Natives and the loading screen

Every native takes one global lock (`+0xAAD44E0`, taken by `0x4B40`, freed by `0x4D9DAB0`) and frees it at
its end. A native that faults inside `natives::call_guarded` keeps it, and the game can then wait forever.
`_IS_CUTSCENE_PLAYING` (`0x5729033625EDA6F2`) does this: with no cutscene set up it looks up the running script,
and reads through null (`+0x1D7B3B0`) if there is none, as while loading. It stopped two starts at a black
screen, so the mod does not call it. VODKA's `launcher.log` has the backtrace of such faults.

### Moving a car far away

Moving a car far away, tried over 7 km: freeze it with `FREEZE_ENTITY_POSITION`, then `SET_FOCUS_POS_AND_VEL` and `LOAD_SCENE_START_SPHERE`
there, `REQUEST_COLLISION_AT_COORD` every frame until `IS_LOAD_SCENE_LOADED` and `HAS_COLLISION_LOADED_AROUND_POSITION` say so, then
the coordinates, heading (radians) and `SET_VEHICLE_ON_GROUND_PROPERLY`, and at last `LOAD_SCENE_STOP`, `CLEAR_FOCUS` and unfreeze
(`src/dev/session.cpp` has the hashes). A frozen car's physics stands still, which `game_state::paused()` takes for a pause.
