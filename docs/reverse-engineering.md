# Reverse engineering

How the mod finds the game's gearbox, and what is known about the engine, clutch and wheels of Scarlett 1.0.2.1. Addresses such as
`0x519D530` are relative to the game image.

**Finding the fields**: [auto-map](#easiest-auto-map) · [the scanner](#how-the-scanner-works) ·
[after an update](#after-a-game-or-runner-update) · [known fields](#share-what-you-find)

**Findings**: [clutch](#clutch) · [tyres](#tyres) · [wheels](#wheels) · [standing still](#standing-still) · [handbrake](#handbrake) ·
[off the gas](#clutch-and-wheels-off-the-gas) · [engine](#engine) · [pulling away](#pulling-away-and-idle) ·
[rev matching](#the-games-rev-matching) · [sound](#engine-sound) · [mapping notes](#notes-on-the-mapping) · [controller](#controller) ·
[other runners](#other-runners) · [trucks](#trucks) · [bikes](#bikes) · [no clutch step](#vehicles-without-a-clutch-step) · [menus](#menus) ·
[natives](#natives-and-the-loading-screen)

## Mapping the drivetrain fields

The mod shifts gears by writing the game's own gearbox fields every frame. The fields for Scarlett
1.0.2.1 are built in, so players need none of this. After a game update they may have moved: set
`developer_tools = true` in `mt.ini`, open the in-game menu and pick **Developer**, or hold View
and press Menu on a controller, in a car. What you find is saved to `mt.ini`. Without the **gear** field
manual mode does nothing and the gauge says `NOT SET UP`.

Everything here happens in game, with the mod loaded. Use a normal road car (not a bike)
with an automatic gearbox and 5 or more gears.

## Easiest: auto-map

**Developer > Auto-Map > Start**. The menu closes; follow the on-screen checklist:
idle a few seconds, drive up through 3+ gears, stop, and go again. (No need to rev in place:
brake + throttle is a burnout in GTA 6.)
The mapper records every byte and float of the car about 30 times a second and keeps:
- **gear**: a byte in 0..10 that steps by ±1, sits at 0/1 when stopped, and averages
  higher speeds at higher values
- **next_gear**: a byte that changes to the same value up to 0.8 s *before* the gear
- **gear copies**: bytes that change in the same frame as the gear. All are written, since
  watching can't show which one the gearbox reads
- **rpm**: a float that idles at 0.08–0.45 and drops right after each upshift
- **throttle**: a float that follows your throttle input (W / RT). Used to cut drive when no
  clutch field is found
- **clutch**: a float that stays ≥0.95 while driving and dips around gear changes

**Apply** on the same page saves them to `mt.ini`. If shifting then misbehaves, use the manual steps below to
check or replace a field. The throttle the mapper sees comes from the `throttle` bindings
(W / RT by default), so keep those matched to your in-game throttle.

## How the scanner works

Each scan copies the player vehicle's entity object (`scan_entity_bytes`, default 8 KB) and
**every ECS component** the vehicle has (up to `scan_component_bytes` each). GTA 6 keeps
vehicle state in an entity-component table (component 18 is the engine/hotwire record, for
example). The gearbox lives in one of these components, or in the entity object. Candidates
are written as `e+0xOFFSET:type` (entity) or `cN+0xOFFSET:type` (component N).

Filters compare the new copy against the previous one:
`Changed`, `Unchanged`, `Increased`, `Decreased`, `Equal to A`, `Between A and B`. **Step** sets how much left and right
change A, B and a frozen value.

You can drive with the menu open: only the D-pad, A, B, X and Y (or the arrow keys) belong to it.

## 1. Gear (required)

1. Stop the car. Type `u8`, then **New scan**.
2. Stopped in 1st: `A = 1`, then **Equal to A**.
3. Drive until the automatic shifts to 2nd and hold that speed. `A = 2`, then **Equal to A**.
4. Go up to 3rd, then **Equal to A** with `A = 3`. Brake back to 1st, then **Equal to A** with `A = 1`.
5. If it narrows to nothing, start again with `i8` or `i32`. RAGE titles have also
   stored reverse as 0, so a gear byte can read 0 while reversing.
6. Check a candidate: **Freeze** it at 2 and pull away. If the car stays in 2nd
   (slow launch, RPM pinned), that's the gear. Unfreeze it.
7. Open the candidate and pick **Use as Gear**. It's saved to `mt.ini` straight away.

Usually there is a second byte next to it with the same value, which changes a moment
*before* the gear does, while a shift is in progress: **next_gear**. If two candidates stay
locked together, try each one with Freeze. The one that stops shifting completely when
frozen is the one to map as `gear`. Map the other as `next_gear`. With only `gear` mapped,
the automatic box can still try to shift between frames.

## 2. RPM (recommended: drives the HUD and shift light)

1. Stop the car in neutral or park. Type `f32`, then **New scan**.
2. Rev the engine (throttle while braking), then **Increased**. Let go, then **Decreased**.
   Repeat 3–4 times.
3. Idle: **Between** with `A = 0.1`, `B = 0.35` (RAGE idle is about 0.2 of redline).
4. Open it and pick **Use as RPM**. If the value goes past 1 (real RPM, such as 800–7000), set
   `rpm_scale = 1/redline`, for example `0.000143` for 7000 RPM.

## 3. Clutch (recommended: needed for neutral and clutch control)

The automatic box opens the clutch briefly on every shift.
1. Cruise in gear: type `f32`, then **New scan**, then **Between** with `A = 0.95`, `B = 1.0`.
2. Keep cruising: **Unchanged** a few times.
3. Take candidates you're unsure of to the Freeze test. Freeze at 0: throttle revs the engine
   but the car coasts. That's the clutch. Open the candidate and pick **Use as Clutch**.

## 4. Top gear (optional)

Constant for each car. Type `u8`, **New scan**, then **Equal to A** with the car's gear count.
Switch to a car with a different count (**New scan** again, since regions reset when you change
vehicle). This is the least important field. Without it, `default_top_gear` is used.

## 5. Reverse value

With gear mapped, stop the car, reverse, and read the gear's live value in the
**Drivetrain fields** table. Put it in `reverse_gear_value` (0 is most likely).

## After a game or runner update

The resolver and native lookups use byte patterns and work across builds where the code is
unchanged. But `[game] image_timestamp`/`image_size` must match the new image, and the
component-table RVAs (`component_*_rva`) come from GTA6Master's analysis of 1.0.2.1 only. If
`mt.log` keeps saying `Waiting for the game`, or shows `ECS component types: 0`, those need updating. Map
the drivetrain fields again too, since offsets often move between builds.

To try values, set them in `mt.ini`. Its sections `[drivetrain]`, `[game]` and `[natives]` show the defaults as comments:
remove the `;` in front of a line to change it. Only changed values are saved, so an update of the mod can bring new
addresses. Once they are found, make them the defaults in `src/config.hpp`.

## Share what you find

Please record mapped fields (and the build) here so others don't have to scan:

| Build | gear | next_gear | rpm | clutch | top_gear | reverse |
|---|---|---|---|---|---|---|
| Scarlett 1.0.2.1 | `c16+0xE0:u8` | `c16+0xDC:u8` | see below | see below | — | 0 in cars, none on [bikes](#bikes) |

## Clutch

Older versions of this table gave `c16+0x70` as the rpm. It is the clutch's target engagement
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

## Tyres

Forward force follows the slip of the driven wheels, (wheel - car) / car, alike in all cars. Recorded, in m/s2:

| Slip | supercar, strong SUV | pickup | muscle car of 1969 | sedan of 1985 | semi |
|---|---|---|---|---|---|
| 3 to 5 % | 4.6 | 4.3 | 1.8 | 1.5 | 1.0 |
| 8 to 12 % | 9 to 11 | 9.6 | 4.3 | 4.3 | 2.6 |
| locked or spinning | 20 | 13 | 7.5 | 5.8 | 4.5 |

The wheels are so light that a clutch stronger than the tyres has them at the engine's speed within 0.1 s. Dragging an engine up it then pushes the car
instead of braking it (off the gas from 14 to 18 m/s), and pulling away it has nothing left to slip against. So `src/trans/tyres.hpp` limits the slip.

## Wheels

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

## Standing still

A standing car creeps while its body is awake in the physics, on locked wheels and with next to no velocity: 80 mm/s, recorded in a truck.
Each frame moved it by 1.760 or 2.184 mm, which fits whole float steps of 0.49 mm (a coordinate of 4 to 8 km), so the game's own rounding is
the likely cause. Asleep it does not move. Two things wake it: any pedal the game gets, also when the simulation gets only 0.001 of it (the
touch for the reversing lamps too), and an engine above half its range (3400 rpm for 800 to 6000), seen on every rev of a recording. So a
car that stands with the clutch open gets no pedal (`src/trans/pedals.cpp`), and its engine (`+0x34`) stays at idle for the game while the
mod keeps the real revs for the gauge, the sound and the clutch (`g_resting` in `src/game/physics_hook.cpp`).
The slip is there while driving too (60 to 130 mm/s along the car, either way), where nobody sees it, and it lasts until a stopped car falls
asleep, 1.6 s in recordings. So a held car that has settled is put to sleep with `SET_ENTITY_DYNAMIC` (`0x09931CBB0403BB8C`, from VISE's
list) and `false`. Recorded over five stops: its speed is 0 in the next frame and it does not move again, at the limiter either; after
`true` it pulls away within 0.15 s.
The position in the vehicle object (`e+0x70` in 1.0.2.1, found by the forward vector) is relative to a cell of the map, 32 m wide:
it jumps by 32 at the edge. `SET_ENTITY_COORDS_NO_OFFSET` wants the one in the world, as `GET_ENTITY_COORDS` gives it. Recordings
have that one since the test driver came (`pos_x` to `pos_z`; older ones the cell's) and the throttle the simulation gets
(`sim_throttle`).

Given far more torque than the engine makes (a stalling engine's lurch on a car with a short first gear), the game's clutch snaps the
driven wheels onto its own engine, which never goes below idle: for one step in three they turn at exactly idle speed, though the car is
slower. So wheel speed alone does not show that a car has got going; the road speed does. The game's stick has a dead zone of 21 %.

Moving a car far away, tried over 7 km: freeze it with `FREEZE_ENTITY_POSITION`, then `SET_FOCUS_POS_AND_VEL` and `LOAD_SCENE_START_SPHERE`
there, `REQUEST_COLLISION_AT_COORD` every frame until `IS_LOAD_SCENE_LOADED` and `HAS_COLLISION_LOADED_AROUND_POSITION` say so, then
the coordinates, heading (radians) and `SET_VEHICLE_ON_GROUND_PROPERLY`, and at last `LOAD_SCENE_STOP`, `CLEAR_FOCUS` and unfreeze
(`src/dev/session.cpp` has the hashes). A frozen car's physics stands still, which `game_state::paused()` takes for a pause.

The brake function (`0x5192470`) gets the number of wheels that touch something, and gives a car a tiny brake (0.1) only when that is 0. The mod
took it for a flag of special vehicles, so a rolling drag of its own never worked on the road. It is gone: the game's own is 0.3 m/s2 (from
coasting recordings), and with the mod's 0.29 on top a car would hardly roll down a 6 % hill.

## Handbrake

The drive input of the physics step has the handbrake at `+0x1C`. `SET_VEHICLE_HANDBRAKE` does not show there: in recordings it stays at 0 to
0.15 for seconds with the native on. Values of 0.45 to 0.98 follow the slope and are the game's own hold.
The handbrake button gives a fixed value, 0.285 in one car: 1758 Nm on each rear wheel, where first gear pushes with 4000. The value does not
tell whose handbrake it is; the mod goes by the button (`pulled`) and then writes 1 as well. So the mod writes 1 there while its
handbrake is on (`src/trans/handbrake.hpp`, `parked` in `src/trans/drive_input.hpp`), and also calls the native.

## Steering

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

## Clutch and wheels off the gas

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

## Engine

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

## The dials in the cabin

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

Beside a parked electric car with nothing else near, nothing is simulated, which looks like a pause (`src/game/pause_gate.hpp`).

## Pulling away and idle

Below idle road speed the engine step holds the engine at idle whatever the clutch takes from it. In first,
one car's clutch passed 3680 Nm to the wheels at any throttle, while the engine made 22 to 258 Nm: the car
drove off by itself. So the mod simulates the engine then (`src/trans/launch.hpp`), sets the engagement that
passes only its torque, and leaves the game's engine at idle or above. Full engagement is taken as 0.85 x peak
torque (gearbox `+0x68`); that was 0.79 to 0.85 in recordings, and depends on the handling factor.

As the wheels come down to idle with the clutch closed, that clutch passes all it can for one step (10600 Nm at the wheels, recorded
on an 18 % hill), which throws the car back above idle: it climbed on for ever. So without Launch Assist the simulated engine
takes over at 1.05 x idle off the gas, and hands back at 1.1.

## The game's rev matching

While the clutch slips (gearbox `+0x6C`) and the wheels turn faster than idle, the drivetrain step
(`0x519B420`) hands the wheels' speed to the engine throttle function (`0x519CB10`) as a target. That
works the throttle whatever the pedal does: a built-in rev match, blips included. The target comes from
`0x2C6260`, which nothing else calls; -1 turns the matching off.

With the clutch open the game gives the engine only 0.2 to 0.3 throttle at full pedal, and selecting a
lower gear raises its speed by 200 to 300 rpm. The mod therefore sets the speed (`+0x34`) itself then.

## Engine sound

The engine sound does not read the engine's throttle or torque, nor `c18+0x128`: raising them was not
audible. `0x83E8E0` collects its inputs into a struct: `+0x00` revs (0 idle, 1 maximum), `+0x08` and
`+0x0C` throttle (from component 12), `+0x10` maximum torque, `+0x14` brake, `+0x18` gear count,
`+0x25` engine on. The mod changes the throttle there, which nothing but the sound uses.
The sound then smooths revs and throttle; setting bit 1 of `+0x3AC` and `+0x3C0` in the sound object skips
that once, as the game does itself in places.

## Notes on the mapping

In 1.0.2.1 auto-map found these in 80 s (gear score 0.80, 38 changes, top gear 6 seen).
Gear and next gear are 4 bytes apart, so they may really be i32 fields; u8 writes to their
low byte work the same.

`0x011502588BA7C4E6` is `GET_LAST_PED_IN_VEHICLE_SEAT`, though some lists call it `GET_PED_IN_VEHICLE_SEAT`: it names who left the seat last,
nobody in a car that spawned with its driver, the victim in a stolen one. The mod once took it for the driver, and let the player drive a taxi from
the back seat. Who sits there now is `0x8F49AC9944BF22DD` (vehicle, seat; -1 is the driver's). `0xE5D157829F6B52FE` names the vehicle also while
the player climbs in or out, when the seat is empty; `src/trans/at_wheel.hpp` decides then by the seat the player uses
(`GET_SEAT_PED_IS_USING`, `0xDDD5FF1AB18934A8`). The names are from VISE's list.

Whether a car has to be stolen first is in the flags at `c18+0x10`: bit 12 never unlocks, bit 13 needs keys, set by the natives
`0xEF7185CF3B34C7C6` and `0xE0EF4FFB6A7C23C7` (`_SET_VEHICLE_NEVER_UNLOCKS` and `_SET_VEHICLE_NEEDS_KEYS` in VISE's list). `0x4ED3FB8C7EAA94AF`
(vehicle) tells whether either is set; it has no known name. The function at `0x57F6890` clears bit 13. Bit 2 is the running engine
(`GET_IS_VEHICLE_ENGINE_RUNNING`, `0xD33613CFE552CF8A`). Read from the game's code; in two
hotwired cars the native said yes for 2.3 and 2.7 s, then no, and the engine ran 0.3 s later. `SET_VEHICLE_ENGINE_ON` starts such a car all the
same, and it then drove without steering, so `src/trans/theft.hpp` keeps the mod off it until the game is done.

## Controller

Under VODKA the controller's motors do not answer to `XInputSetState` (no controller in any slot), only to the game's own
GameInput: `IGameInputReading` slot 6 gives the device, whose slot 10 is `SetRumbleState`. The mod hooks that slot, as it
hooks `GetGamepadState`, and passes on the stronger of the game's rumble and its own.

The game passes its controller effects (trigger resistance and vibration, light bar) as a list to a function at RVA `0xC16250`, which it reaches
through a pointer at `0x65F1CF0`. An effect is an object whose second table entry tells its kind; at +8 is the target (0 and 1 the motors, 2 and 3
the left and right trigger, 4 the light bar), at +16 the values. Kinds: 2 off, 3 resistance, 4 weapon, 5 vibration (start 0..9, amplitude 0..8, Hz),
7 resistance by zone, 8 slope, 9 vibration by zone. This function only handles kinds 0, 2 and 10 for the motors and skips everything for the triggers. PengVIn puts its
own function in the pointer and sends the triggers' effects to the controller; the mod goes in front of that one and adds its effect to the
end of the list, where it counts. The game calls only when it has something to send, from about 50 times a second down to once, so the mod also calls PengVIn's
function itself. PengVIn drops the trigger values of `SetRumbleState`.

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

## Other runners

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

## Trucks

A semi in 1.0.2.1: 650 to 2200 rpm, 1850 Nm, 7 gears, first 13.8 and reverse 22 in all, about 13 t by its recorded launches.
At full pedal with the clutch biting, its engine made only 7 to 27 % of its torque on average: the game's throttle does not
follow the pedal then. `launch.hpp` therefore takes the pedal as the least the engine gives.

## Bikes

A bike in 1.0.2.1 (1000 to 6000 rpm, 97 Nm) has 4 gears and no reverse: the index of reverse (`c16+0xF4`) is -1, and first gear is index 0. In cars
reverse is 0 and first 1. So forward gear n is index reverse + n (`src/trans/gear_hold.hpp`). Only its first two wheels exist.

## Vehicles without a clutch step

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

## Indicators

A tap on D-pad left or right works them; holding the button opens a menu. `0x72108D977846C5D0` (vehicle, side; 1 left, 0 right) tells whether
that indicator is switched on. It has no known name; ViceHook's list describes it from the game's code, and it has not been checked in the game
yet. The log has every change (`Indicators: left on, right off.`). The hazard lights are a third light of their own, and no native that reads
them is known.

## Menus

No native for the pause menu is known in this build. While the pause menu is open the script update and
the pad reads go on, but no vehicle's clutch step (`0x519D530`) runs, so that is how the mod tells
(`src/game/pause_gate.hpp`). In a frame hitch the scripts stand still too. The clutch step runs only while
some vehicle is simulated: on foot with no traffic near, the world looks paused.

In a mod shop the physics goes on, and the mod's pedals go around the game's lock of the car: it could be driven about in the shop. Seen on three
visits: driving in and out, neither `IS_GAMEPLAY_CAM_RENDERING` nor `IS_CINEMATIC_CAM_RENDERING` is true. In its menu the ordinary camera is back, and
the game's own drive input has no throttle, no brake and a fixed handbrake (0.54 in a supercar), whatever is pressed. It holds a car on a slope in much
the same way, so `src/game/control_gate.hpp` only counts it inside a building (`GET_INTERIOR_FROM_ENTITY`, 0 outside). The slow shot of a crash is
the cinematic camera with slow time, down to 0.19 of `GET_FRAME_TIME` over the real time. The log has every change (`Control: ...`).

Of no use for this: `0xBF3072E0CFFAE89E`, called `IS_PLAYER_CONTROL_ON` in VISE's list, only tells whether some object exists, and says no while driving
too. `_IS_ENTITY_FROZEN`, `_GET_IS_VEHICLE_SCRIPT_CONTROLLED` and `_IS_IN_SCRIPTED_ACTION` stay false in the shop.

## Natives and the loading screen

Every native takes one global lock (`+0xAAD44E0`, taken by `0x4B40`, freed by `0x4D9DAB0`) and frees it at
its end. A native that faults inside `natives::call_guarded` keeps it, and the game can then wait forever.
`_IS_CUTSCENE_PLAYING` (`0x5729033625EDA6F2`) does this: with no cutscene set up it looks up the running script,
and reads through null (`+0x1D7B3B0`) if there is none, as while loading. It stopped two starts at a black
screen, so the mod does not call it. VODKA's `launcher.log` has the backtrace of such faults.
