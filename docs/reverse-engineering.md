# Mapping the drivetrain fields

The mod shifts gears by writing the game's own gearbox fields every frame. Nobody has
published where GTA 6 keeps them yet, so you find them once with the built-in scanner and
the mod saves them to `mt.ini`. Until the **gear** field is mapped, manual mode stays off
and the HUD says `not mapped: F8`.

Everything here happens in game, with the DLL injected. Use a normal road car (not a bike)
with an automatic gearbox and 5 or more gears.

## Easiest: auto-map

F8, then **Auto-map**, then **Start**. Close the panel and follow the on-screen checklist:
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

**Apply** saves them to `mt.ini`. If shifting then misbehaves, use the manual steps below to
check or replace a field. The throttle the mapper sees comes from the `throttle` bindings
(W / RT by default), so keep those matched to your in-game throttle.

## How the scanner works

Each scan copies the player vehicle's entity object (`scan_entity_bytes`, default 8 KB) and
**every ECS component** the vehicle has (up to `scan_component_bytes` each). GTA 6 keeps
vehicle state in an entity-component table (component 18 is the engine/hotwire record, for
example). The gearbox lives in one of these components, or in the entity object. Candidates
are written as `e+0xOFFSET:type` (entity) or `cN+0xOFFSET:type` (component N).

Filters compare the new copy against the previous one:
`Changed`, `Unchanged`, `Increased`, `Decreased`, `Equal a`, `Between a..b`.

Press **F8** to open the panel. By default it is mouse-only and the game keeps the keyboard,
so you can drive with the panel open. If the game locks the mouse, set
`panel_takes_focus = true` in `mt.ini` and press **Reload mt.ini**.

## 1. Gear (required)

1. Stop the car. Type `u8`, then **New scan**.
2. Stopped in 1st: `a = 1`, then **Equal a**.
3. Drive until the automatic shifts to 2nd and hold that speed. `a = 2`, then **Equal a**.
4. Go up to 3rd, then **Equal a** with `a = 3`. Brake back to 1st, then **Equal a** with `a = 1`.
5. If it narrows to nothing, start again with `i8` or `i32`. RAGE titles have also
   stored reverse as 0, so a gear byte can read 0 while reversing.
6. Check a candidate: **Freeze** it at 2 and pull away. If the car stays in 2nd
   (slow launch, RPM pinned), that's the gear. Unfreeze it.
7. Click **gear** on the row. It's saved to `mt.ini` straight away.

Usually there is a second byte next to it with the same value, which changes a moment
*before* the gear does, while a shift is in progress: **next_gear**. If two candidates stay
locked together, try each one with Freeze. The one that stops shifting completely when
frozen is the one to map as `gear`. Map the other as `next_gear`. With only `gear` mapped,
the automatic box can still try to shift between frames.

## 2. RPM (recommended: drives the HUD and shift light)

1. Stop the car in neutral or park. Type `f32`, then **New scan**.
2. Rev the engine (throttle while braking), then **Increased**. Let go, then **Decreased**.
   Repeat 3–4 times.
3. Idle: **Between** with `a = 0.1`, `b = 0.35` (RAGE idle is about 0.2 of redline).
4. Click **rpm**. If the value goes past 1 (real RPM, such as 800–7000), set
   `rpm_scale = 1/redline`, for example `0.000143` for 7000 RPM.

## 3. Clutch (recommended: needed for neutral and clutch control)

The automatic box opens the clutch briefly on every shift.
1. Cruise in gear: type `f32`, then **New scan**, then **Between** with `a = 0.95`, `b = 1.0`.
2. Keep cruising: **Unchanged** a few times.
3. Take candidates you're unsure of to the Freeze test. Freeze at 0: throttle revs the engine
   but the car coasts. That's the clutch. Click **clutch**.

## 4. Top gear (optional)

Constant for each car. Type `u8`, **New scan**, then **Equal a** with the car's gear count.
Switch to a car with a different count (**New scan** again, since regions reset when you change
vehicle). This is the least important field. Without it, `default_top_gear` is used.

## 5. Reverse value

With gear mapped, stop the car, reverse, and read the gear's live value in the
**Drivetrain fields** table. Put it in `reverse_gear_value` (0 is most likely).

## After a game or VODKA update

The resolver and native lookups use byte patterns and work across builds where the code is
unchanged. But `[game] image_timestamp`/`image_size` must match the new image, and the
component-table RVAs (`component_*_rva`) come from GTA6Master's analysis of 1.0.2.1 only. If
`mt.log` shows `Game image ... not found` or `ECS component types: 0`, those need updating. Map
the drivetrain fields again too, since offsets often move between builds.

## Share what you find

Please record mapped fields (and the build) here so others don't have to scan:

| Build | gear | next_gear | rpm | clutch | top_gear | reverse |
|---|---|---|---|---|---|---|
| Scarlett 1.0.2.1 | `c16+0xE0:u8` | `c16+0xDC:u8` | `c16+0x70:f32` | not found | — | 0 (default, unverified) |

Notes for 1.0.2.1: auto-map found these in 80 s (gear score 0.80, 38 changes, top gear 6 seen).
Gear and next gear are 4 bytes apart, so they may really be i32 fields; u8 writes to their
low byte work the same. `GET_PED_IN_VEHICLE_SEAT` returns no ped for any seat in this build,
so the mod treats the player in a car as its driver.
