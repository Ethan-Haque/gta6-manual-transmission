"""Looks for the redline of the cabin's dials in the game's memory.

  collect [<car>,...]     with the game in first person: a dump and three pictures of each car, into out/redline/
  look <car>[,...]        only pictures of the dials, parked, looking down, the wheel turned both ways, into out/redline/look/
  search                  compares the dumps with the readings in out/redline/dials.json
  selftest                the search, on made-up dumps

dials.json holds what was read from the pictures: {"futo": {"redline": 7000, "max": 7100}, ...}, both in rpm.
The search uses the first cars of the file; the last three only check what it found.
"""
import json
import math
import mmap
import re
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "out" / "redline"
CARS = ["emperor", "gauntlet5", "caracara4x4", "futo", "aphid", "growler", "banshee", "buffalo", "carbonrs", "hauler"]
NEAR = 0.03  # of the reading: a dial is read to about half a mark
CHECKS = 3


def units(redline, top):
    """(name, how it is stored, expected value) of every form the redline may have."""
    return [("rpm", "f", redline), ("rpm/1000", "f", redline / 1000), ("rad/s", "f", redline * math.pi / 30), ("share of max", "f", redline / top),
            ("rpm", "i", redline), ("rpm", "H", redline), ("rpm/100", "B", redline / 100)]


class Dump:
    def __init__(self, path):
        self.file = open(path, "rb")
        self.data = mmap.mmap(self.file.fileno(), 0, access=mmap.ACCESS_READ)
        self.parts, at = {}, 0
        while at < len(self.data):
            end = self.data.find(b"\n", at)
            key, _, size = self.data[at:end].decode("ascii").split()
            self.parts[key] = (end + 1, int(size))
            at = end + 1 + int(size)

    def value(self, key, offset, kind):
        start, size = self.parts.get(key, (0, 0))
        if offset + struct.calcsize(kind) > size:
            return None
        return struct.unpack_from("<" + kind, self.data, start + offset)[0]


def pattern(kind, low, high):
    """Finds every value in the range by its high bytes; the caller looks at the exact value."""
    if kind == "B":
        return re.compile(b"[" + b"".join(b"\\x%02x" % v for v in range(math.ceil(low), int(high) + 1)) + b"]")
    pack = (lambda v: struct.pack("<f", v)) if kind == "f" else (lambda v: struct.pack("<" + kind, round(v)))
    a, b = pack(low), pack(high)
    skip = len(a) - 2
    tops = range(int.from_bytes(a[-2:], "little"), int.from_bytes(b[-2:], "little") + 1)
    if kind == "i":  # below 65536, so the upper half is 0
        tops, skip = range(1), 2
    each = b"|".join(b"\\x%02x\\x%02x" % (t & 255, t >> 8) for t in tops)
    return re.compile(b"(?s)(?=.{%d}(?:%s))" % (skip, each))


def matches(value, wanted):
    return value is not None and abs(value - wanted) <= NEAR * wanted


def search(folder, dials):
    """[(place, unit, kind, cars of the check that agree, values)], and the cars used to check."""
    names = list(dials)
    checks = names[-CHECKS:]
    # The dump with the fewest bytes to go through first.
    first, *others = sorted(names[:-CHECKS], key=lambda n: (folder / f"{n}.dump").stat().st_size)
    dumps = {name: Dump(folder / f"{name}.dump") for name in names}
    wanted = {name: units(d["redline"], d["max"]) for name, d in dials.items()}
    found = []
    for u, (unit, kind, value) in enumerate(wanted[first]):
        finder, step = pattern(kind, value * (1 - NEAR), value * (1 + NEAR)), struct.calcsize(kind)
        source = dumps[first]
        for key, (start, size) in source.parts.items():
            for hit in finder.finditer(source.data, start, start + size):
                offset = hit.start() - start
                if offset % step or not matches(source.value(key, offset, kind), value):
                    continue
                if all(matches(dumps[n].value(key, offset, kind), wanted[n][u][2]) for n in others):
                    good = [n for n in checks if matches(dumps[n].value(key, offset, kind), wanted[n][u][2])]
                    found.append((f"{key} at 0x{offset:X}", unit, kind, good, {n: dumps[n].value(key, offset, kind) for n in names}))
    return sorted(found, key=lambda f: -len(f[3])), checks


def report(folder):
    dials = json.loads((folder / "dials.json").read_text(encoding="utf-8"))
    if len(dials) < CHECKS + 3:
        sys.exit("Read at least six dials first.")
    for name, d in dials.items():
        print(f"{name:14} redline {d['redline']:6} of {d['max']:6}: {d['redline'] / d['max']:.3f}")
    found, checks = search(folder, dials)
    print(f"{len(found)} places fit the first {len(dials) - CHECKS} cars; checked with {', '.join(checks)}.")
    for place, unit, kind, good, values in found[:40]:
        # The engine's maximum also fits wherever the dial's redline is close to it.
        print(f"  {len(good)}/{CHECKS}  {place} as {unit} ({kind}): " + ", ".join(f"{n} {v:.4g}" for n, v in values.items()))


def collect(names):
    import film
    import mt_drive
    OUT.mkdir(parents=True, exist_ok=True)
    failed = []
    for name in names:
        try:
            mt_drive.clear()  # one may stand on the start
            there = mt_drive.go_to("go", "straight") or mt_drive.go_to("go", "straight")
            if not there or not mt_drive.go_to("spawn", mt_drive.model_of(name)) or not mt_drive.stay_seated():
                raise mt_drive.Trouble("not in the car")
            film.take(f"dial-{name}", "hold-revs", None)
            status = mt_drive.ask(f"dump {name}", wait_answer=15)
            if status["state"] != "finished":
                raise mt_drive.Trouble(status["message"])
            (OUT / f"{name}.dump").write_bytes((mt_drive.DRIVE / f"{name}.dump").read_bytes())
            (mt_drive.DRIVE / f"{name}.dump").unlink()
            meta = json.loads((film.TAKES / f"dial-{name}.json").read_text(encoding="utf-8"))
            rows = film.analyze.load(mt_drive.DATA / meta["drive"])
            for step in ("idle+1", "half+1.8", "high+1.8"):
                at = film.moment(step, meta, rows)
                film.ffmpeg("-ss", f"{at:.2f}", "-i", film.TAKES / f"dial-{name}.mkv", "-frames:v", "1", "-vf", "crop=1200:360:750:706,scale=1800:-1", OUT / f"{name}-{step.split('+')[0]}.png")
                row = min(rows, key=lambda r: abs(r["clock"] - meta["video_began"] - at))
                print(f"{name} {step}: engine {row['engine_rpm']:.0f} of {row['max_rpm']:.0f} rpm")
        except (mt_drive.Trouble, OSError, KeyError) as trouble:
            failed.append(name)
            print(f"{name}: {trouble}")
    if failed:
        sys.exit("Without: " + ", ".join(failed))


def look(names):
    """Resumes: a car that has its pictures is left out. The engine's maximum goes into look/engines.json."""
    import film
    import mt_drive
    folder = OUT / "look"
    folder.mkdir(parents=True, exist_ok=True)
    kept = folder / "engines.json"
    engines = json.loads(kept.read_text(encoding="utf-8")) if kept.exists() else {}
    failed, gone, unmade = [], set(), 0
    for name in (n for n in names if n not in engines):
        try:
            mt_drive.clear(True, gone)
            there = mt_drive.go_to("go", "straight") or mt_drive.go_to("go", "straight")
            if not there or not mt_drive.go_to("spawn", mt_drive.model_of(name)) or not mt_drive.stay_seated():
                raise mt_drive.Trouble("not in the car")
            film.take(f"look-{name}", "look-at-dials", None)
            meta = json.loads((film.TAKES / f"look-{name}.json").read_text(encoding="utf-8"))
            if meta["state"] != "finished":
                raise mt_drive.Trouble(f"the script {meta['state']}")
            rows = film.analyze.load(mt_drive.DATA / meta["drive"])
            shots = [film.moment(step, meta, rows) for step in ("level+0.6", "slight+0.5", "tilt+0.5", "left+1", "right+1.5")]  # in a tall one the first show the most
            inputs = [part for at in shots for part in ("-ss", f"{at:.2f}", "-i", film.TAKES / f"look-{name}.mkv")]
            crop = ";".join(f"[{i}]crop=1300:560:640:506,eq=gamma=2[p{i}]" for i in range(5))
            film.ffmpeg(*inputs, "-filter_complex", crop + ";[p0][p1][p2][p3][p4]vstack=5", "-frames:v", "1", folder / f"{name}.png")
            for end in (".mkv", ".wav", ".json"):  # hundreds of megabytes, and the picture has it all
                (film.TAKES / f"look-{name}{end}").unlink()
            unmade = 0
            engines[name] = max(r["max_rpm"] for r in rows)
            kept.write_text(json.dumps(engines, indent=1), encoding="utf-8")
            print(f"== {name}: {engines[name]:.0f} rpm", flush=True)
        except (mt_drive.Trouble, OSError, KeyError) as trouble:
            failed.append(name)
            unmade += 1  # the police are after the player, or the game makes no more cars
            print(f"== {name}: {trouble}", flush=True)
            # The player has taken over, or the mod takes the game for paused: beside a parked electric car nothing is simulated.
            if any(why in str(trouble) for why in ("stopped", "not running", "No answer")) or unmade >= 3:
                break
    if failed:
        sys.exit("Without: " + ", ".join(failed))


def selftest():
    import random
    random.seed(1)
    dials = {f"car{i}": {"redline": r, "max": m} for i, (r, m) in enumerate(
        [(4500, 4800), (4800, 5250), (6000, 7100), (7500, 8700), (5500, 6200), (6500, 7300), (7000, 8000), (2000, 2200), (6200, 6900)])}
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        folder = Path(folder)
        for name, d in dials.items():
            body = bytearray(random.randbytes(1 << 20))
            struct.pack_into("<f", body, 0x1234, d["redline"] * math.pi / 30)
            struct.pack_into("<i", body, 0x2000, d["redline"])
            struct.pack_into("<f", body, 0x3000, d["max"])  # not the redline
            (folder / f"{name}.dump").write_bytes(b"e 1000 16\n" + bytes(16) + b"c16+18 2000 %d\n" % len(body) + body)
        found, _ = search(folder, dials)
        sure = {(place, unit) for place, unit, kind, good, _ in found if len(good) == CHECKS and kind != "H"}
        assert sure == {("c16+18 at 0x1234", "rad/s"), ("c16+18 at 0x2000", "rpm")}, found
    print("ok")


if __name__ == "__main__":
    command = sys.argv[1] if len(sys.argv) > 1 else ""
    if command == "collect":
        collect(sys.argv[2].split(",") if len(sys.argv) > 2 else CARS)
    elif command == "look" and len(sys.argv) > 2:
        look(sys.argv[2].split(","))
    elif command == "search":
        report(OUT)
    elif command == "selftest":
        selftest()
    else:
        sys.exit(__doc__)
