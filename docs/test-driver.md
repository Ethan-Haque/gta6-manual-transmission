# Test driver

The mod can drive the car itself, the same way every time, and measure it. That shows what a change did better than two drives by hand. It works
the controller where the game reads it, so clutch, shifts and pedals take the same way through the mod as a player's. Only for the Windows
runners, and only with `developer_tools = true`. The releases are built without it (`-DMT_TEST_DRIVER=OFF`), a build of your own has it.
The tools need Python 3; films also need ffmpeg.

[Quick start](#quick-start) · [Cars and the strip](#cars-and-the-strip) · [Scripts](#scripts) · [Tuning the feel](#tuning-the-feel) ·
[Redlines](#redlines) · [Films](#films)

## Quick start

1. Save the game. Sit in a car with manual mode on.
2. `python tools/drive/mt_drive.py go straight` takes the car to the drag strip of Gellhorn Raceway, where the scripts start: flat, straight and
   walled off, the same for every car. The car is repaired and put back there before each run. The place is past the start line, as standing before
   it starts the game's time trial.
3. `python tools/drive/mt_drive.py suite --label before`
4. Change the mod, `cmake --build build --config Release --target reload`, and `suite --label after`.
5. `python tools/drive/mt_drive.py compare before after` lists what changed by more than the runs differ among themselves.

**Touch the stick, a pedal or a driving key and the car is yours again.** It also stops when the game is paused or not in front.

Results go to `out/drive/`, the recordings beside `mt.ini`. Other commands:

| Command | What it does |
|---|---|
| `mt_drive.py run <script>` | drives one script |
| `mt_drive.py path <name>` | records a way to follow |
| `mt_drive.py mark <name>` | keeps a place of your own; `go <name>` takes the car to it from anywhere |
| `tools/drive/analyze.py <file>` | reads any telemetry file |

## Cars and the strip

`mt_drive.py spawn <car>` makes a car at the strip and puts you into it, `mt_drive.py cars [<class or name>]` lists them (`tools/drive/cars.txt`).
The car you came in is set aside behind the start, in the other lane. The game deletes none of them on request; it clears them itself
once you are far away. `mt_drive.py clear` puts all of them behind the start, and `spawn` takes one from there if it can.
A run at a place starts only when no vehicle stands in the lane, and ends as `crashed` once the car hits something or the
police are after you: they drive into the lane. During a set of runs they ignore you, until a minute after the last one.

## Scripts

Scripts are in `tools/drive/scripts/`:

```
name upshift
place straight            ; optional: where to start
hold heading              ; or: hold nothing, or: follow <path>
device controller         ; or keyboard: with the settings of that one (its keys themselves are not tested)
step first: clutch out, gas 1 until wheel > 85% max 12
step to2:   gas 0, clutch in, up until gear = 2 max 1
```

| Part | Words |
|---|---|
| Actions | `gas 0..1`, `gas match` (revs as the road asks for), `gas match 88%` (missed on purpose), `revs 3000` or `revs 45%`, `speed <m/s>`, `speed path`, `brake 0..1`, `clutch in`/`out`, `up`, `down`, `gear R`/`N`/`1`.., `start`, `handbrake on`/`off`, `steer -1..1`, `steer auto`, `look -1..1` (camera, down to up) |
| Conditions | `time`, `rpm`, `wheel` (revs the road asks for), `speed`, `gear`, `stalled`, `clutch` (pedal 0..1), `done` (of the path), with `>`, `<` or `=`, joined by `and` |

What a step does not mention stays as it was. A step whose condition is not met within `max` seconds ends the run as failed.

## Tuning the feel

`mt_drive.py fleet [<car>,...] --set feel --label before` drives a set of scripts in each of eight very different cars.
`--resume` leaves out what the label has already. `mt_drive.py table before-emperor after-emperor` puts what tells about the feel side by side:
how long the clutch slips, the lowest revs as a share of idle, the hardest pull in g, jolts against a car that rolls freely, speed gained off
the gas, and the surge after an upshift. The sets are in `SETS`, the figures in `TABLE`. `mt_drive.py measure <label>` works them out again from
kept recordings after a change to `analyze.py`.

The game makes about 100 cars this way, then refuses more (`the game refused the car`): they stay until it is started anew.

High-end cars (`TRACKED`) come last and briefly: their trackers call the police about 35 s after they were made, and only the player can lose
them. With a wanted level nothing is driven.

## Redlines

In first person, `tools/drive/find_redline.py look <car>,...` puts pictures of the dials of each car into `out/redline/look/`, with the engine's
maximum in `engines.json`. For dials that sit too low for it, the script `look-lower` tilts the camera further. The red is read by eye and goes into the last column of `src/trans/car_catalog.cpp`; it may be more than the engine reaches.
`collect` and `search` look for such a number in the car's memory instead (`mt_drive.py dump <name>`); there was none, see
[the dials](reverse-engineering.md#the-dials-in-the-cabin).

## Films

`tools/drive/film.py` films such a drive, only the game's window and the game's sound, and cuts the takes by the names of the steps. It needs
`cmake --build build --config Release --target capture_audio`.
