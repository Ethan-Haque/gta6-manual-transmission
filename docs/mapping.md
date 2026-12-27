# Mapping the game

How to find the game's gearbox again after an update of the game. Players do not need this: what the mod needs for Scarlett 1.0.2.1 is built in.
What is known about these fields and the code around them is in [Reverse engineering](reverse-engineering.md).

1. [After an update](#after-an-update): what to change first
2. [Auto-map](#auto-map): finds the fields while you drive
3. [By hand](#by-hand), if auto-map fails
4. [Known fields](#known-fields): please add what you find

## After an update

The resolver and native lookups use byte patterns and work across builds where the code is
unchanged. But `[game] image_timestamp`/`image_size` must match the new image, and the
component-table RVAs (`component_*_rva`) come from GTA6Master's analysis of 1.0.2.1 only. If
`mt.log` keeps saying `Waiting for the game`, or shows `ECS component types: 0`, those need updating. Map
the drivetrain fields again too, since offsets often move between builds.

To try values, set them in `mt.ini`. Its sections `[drivetrain]`, `[game]` and `[natives]` show the defaults as comments:
remove the `;` in front of a line to change it. Only changed values are saved, so an update of the mod can bring new
addresses. Once they are found, make them the defaults in `src/config.hpp`.

## Before you map

The mod shifts gears by writing the game's own gearbox fields every frame. Without the **gear** field manual mode does nothing and the gauge
says `NOT SET UP`.

Set `developer_tools = true` in [`mt.ini`](settings.md#where-the-files-are), open the in-game menu and pick **Developer**, or hold View and press
Menu on a controller, in a car. Everything happens in the game, and what you find is saved to `mt.ini`. Use a normal road car (not a bike) with
an automatic gearbox and 5 or more gears.

## Auto-map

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

In 1.0.2.1 auto-map found these in 80 s (gear score 0.80, 38 changes, top gear 6 seen).
Gear and next gear are 4 bytes apart, so they may really be i32 fields; u8 writes to their
low byte work the same.

## By hand

### How the scanner works

Each scan copies the player vehicle's entity object (`scan_entity_bytes`, default 8 KB) and
**every ECS component** the vehicle has (up to `scan_component_bytes` each). GTA 6 keeps
vehicle state in an entity-component table (component 18 is the engine/hotwire record, for
example). The gearbox lives in one of these components, or in the entity object. Candidates
are written as `e+0xOFFSET:type` (entity) or `cN+0xOFFSET:type` (component N).

Filters compare the new copy against the previous one:
`Changed`, `Unchanged`, `Increased`, `Decreased`, `Equal to A`, `Between A and B`. **Step** sets how much left and right
change A, B and a frozen value.

You can drive with the menu open: only the D-pad, A, B, X and Y (or the arrow keys) belong to it.

### 1. Gear (required)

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

### 2. RPM (recommended: drives the HUD and shift light)

1. Stop the car in neutral or park. Type `f32`, then **New scan**.
2. Rev the engine (throttle while braking), then **Increased**. Let go, then **Decreased**.
   Repeat 3–4 times.
3. Idle: **Between** with `A = 0.1`, `B = 0.35` (RAGE idle is about 0.2 of redline).
4. Open it and pick **Use as RPM**. If the value goes past 1 (real RPM, such as 800–7000), set
   `rpm_scale = 1/redline`, for example `0.000143` for 7000 RPM.

### 3. Clutch (recommended: needed for neutral and clutch control)

The automatic box opens the clutch briefly on every shift.
1. Cruise in gear: type `f32`, then **New scan**, then **Between** with `A = 0.95`, `B = 1.0`.
2. Keep cruising: **Unchanged** a few times.
3. Take candidates you're unsure of to the Freeze test. Freeze at 0: throttle revs the engine
   but the car coasts. That's the clutch. Open the candidate and pick **Use as Clutch**.

### 4. Top gear (optional)

Constant for each car. Type `u8`, **New scan**, then **Equal to A** with the car's gear count.
Switch to a car with a different count (**New scan** again, since regions reset when you change
vehicle). This is the least important field. Without it, `default_top_gear` is used.

### 5. Reverse value

With gear mapped, stop the car, reverse, and read the gear's live value in the
**Drivetrain fields** table. Put it in `reverse_gear_value` (0 is most likely).

## Known fields

Please add the fields you find, with the build, so that others do not have to scan:

| Build | gear | next_gear | rpm | clutch | top_gear | reverse |
|---|---|---|---|---|---|---|
| Scarlett 1.0.2.1 | `c16+0xE0:u8` | `c16+0xDC:u8` | [found by hooks](reverse-engineering.md#clutch) | [found by hooks](reverse-engineering.md#clutch) | — | 0 in cars, none on [bikes](reverse-engineering.md#bikes) |
