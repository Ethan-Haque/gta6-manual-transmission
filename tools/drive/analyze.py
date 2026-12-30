"""Figures from the mod's telemetry files: shifts, launches, stalls, jolts. Standard library only.

  python analyze.py <file.csv> [...]     a report for each file
"""
import csv
import math
import statistics
import sys

CLEAN_MATCH = 0.08     # of the engine's range, as kCleanMatch in src/trans/downshift.hpp
STANDSTILL = 0.3       # m/s
JOLT_WINDOW = 0.05     # seconds the acceleration is averaged over
SLEPT = 0.01           # seconds at exactly 0 m/s: tapping the clutch wakes a car right after it fell asleep
FREE_FALL = -0.12      # m/s


def load(path):
    """Rows as dicts of floats; text stays text. Rows cut short by a crash are left out."""
    with open(path, newline="", encoding="utf-8") as f:
        reader = csv.reader(f)
        names = next(reader)
        rows = []
        for values in reader:
            if len(values) != len(names):
                continue
            row = {}
            for name, value in zip(names, values):
                try:
                    row[name] = float(value)
                except ValueError:
                    row[name] = value
            rows.append(row)
    add_acceleration(rows)
    return rows


def add_acceleration(rows):
    """Along the car, m/s2: the slope of its forward speed over JOLT_WINDOW."""
    first = 0
    for i, row in enumerate(rows):
        while row["t"] - rows[first]["t"] > JOLT_WINDOW and first < i - 1:
            first += 1
        dt = row["t"] - rows[first]["t"]
        row["acc"] = (row["rel_y"] - rows[first]["rel_y"]) / dt if dt > 0 else 0.0


def until(rows, start, seconds):
    end = start
    while end < len(rows) and rows[end]["t"] - rows[start]["t"] <= seconds:
        end += 1
    return rows[start:end]


def shifts(rows):
    """Every change from one forward gear to another, also through neutral, with the clutch coming up afterwards."""
    found = []
    last_gear, left_at = None, None
    for i, row in enumerate(rows):
        gear = int(row["mod_gear"])
        if gear > 0:
            if last_gear and gear != last_gear and row["engine_live"]:
                found.append(shift(rows, left_at if left_at is not None else i, i, last_gear, gear))
            last_gear, left_at = gear, None
        elif gear < 0:
            last_gear = left_at = None
        elif left_at is None:
            left_at = i
    return [s for s in found if s]


def shift(rows, left, i, old, new):
    after = until(rows, i, 2.0)
    for n, row in enumerate(after):
        if int(row["mod_gear"]) != new:
            after = after[:n]
            break
    grip = next((n for n, r in enumerate(after) if r["engagement"] > 0.0), None)
    if grip is None:
        return None
    limit = after[0]["max_rpm"] * 0.03
    bite = after[grip]
    met = next((r for r in after[grip:] if abs(r["engine_rpm"] - r["wheel_rpm"]) < limit), None)
    # Against the car rolling with the clutch open: against the drive before it, lifting off alone would count as a jolt.
    base = statistics.fmean(r["acc"] for r in rows[max(0, i + grip - 4):i + grip + 1])
    window = until(rows, i + grip, 0.6)
    lowest, gained = bite["speed"], 0.0
    for r in window:
        if r["player_throttle"] > 0.05:
            break
        lowest = min(lowest, r["speed"])
        gained = max(gained, r["speed"] - lowest)
    later = [r["acc"] for r in until(rows, i + grip, 1.3) if r["t"] - bite["t"] > 0.8 and r["mod_gear"] == new and r["engagement"] > 0.9]
    low, high = min(r["acc"] for r in window), max(r["acc"] for r in window)
    return {
        "t": rows[i]["t"], "from": old, "to": new, "up": new > old, "speed": rows[i]["speed"],
        "miss_rpm": bite["engine_rpm"] - bite["wheel_rpm"],
        "miss": (bite["engine_rpm"] - bite["wheel_rpm"]) / bite["max_rpm"],
        "gap_s": bite["t"] - rows[left]["t"],
        "sync_s": met["t"] - bite["t"] if met else None,
        "jolt_back": min(0.0, low - base), "jolt_ahead": max(0.0, high - base),
        "gained": gained, # speed out of nothing, off the gas
        "surge": high - statistics.fmean(later) if new > old and later else None, # over what the engine gives by itself
        "money": rows[min(i + 30, len(rows) - 1)].get("money_shifts", 0) > rows[i].get("money_shifts", 0),
    }


def stalls(rows):
    times = []
    for a, b in zip(rows, rows[1:]):
        if b["engine_live"] and a["engine_live"] and b["died"] and not a["died"]:
            times.append(b["t"])
    return times


def road_rpm(row):
    """Engine speed the road asks for in this gear, whatever the wheels do."""
    radius = next((row[f"w{w}_radius"] for w in range(4) if row[f"w{w}_driven"] > 0 and row[f"w{w}_radius"] > 0), 0.0)
    return row["speed"] / radius * abs(row["ratio"]) * 9.5493 if radius else row["wheel_rpm"]


def spinning(row):
    """How much faster than the road the fastest driven wheel turns, m/s."""
    return max((abs(row[f"w{w}_speed"]) * row[f"w{w}_radius"] for w in range(4) if row[f"w{w}_driven"] > 0), default=0.0) - row["speed"]


def pull(rows, moving):
    """The clutch while pulling away, from where it bites."""
    start = moving
    while start > 0 and rows[start - 1]["engagement"] > 0.15:
        start -= 1
    run = [r for r in until(rows, start, 6.0) if r["mod_gear"] == rows[moving]["mod_gear"]]
    end = next((r for r in run if r["engagement"] > 0.95 and abs(r["engine_rpm"] - road_rpm(r)) < 0.05 * r["max_rpm"]
        and r["engine_rpm"] >= 0.95 * r["idle_rpm"]), None)
    first = [r for r in run if r["t"] - run[0]["t"] <= 1.5]
    reach = lambda v: next((r["t"] - run[0]["t"] for r in run if r["speed"] >= v), None)
    return {
        "slip_s": end["t"] - run[0]["t"] if end else None,
        "spin_s": sum(b["t"] - a["t"] for a, b in zip(run, run[1:]) if spinning(a) > 1.0),
        "low_idle": min(r["engine_rpm"] for r in first) / run[0]["idle_rpm"],
        "g": max(r["acc"] for r in first) / 9.81, "to_3_s": reach(3.0), "to_9_s": reach(8.9),
    }


def launches(rows):
    """From standing until the engine and the wheels turn together."""
    found = []
    i = 1
    while i < len(rows):
        if rows[i - 1]["speed"] < STANDSTILL <= rows[i]["speed"] and rows[i]["mod_gear"] not in (0, 0.0):
            run = until(rows, i, 8.0)
            together = next((r for r in run if r["engagement"] > 0.95 and abs(r["engine_rpm"] - r["wheel_rpm"]) < 0.03 * r["max_rpm"]), None)
            part = [r for r in run if together is None or r["t"] <= together["t"]]
            speeds = {f"to_{int(v * 3.6 + 0.5)}_s": next((r["t"] - rows[i]["t"] for r in run if r["speed"] >= v), None) for v in (50 / 3.6, 100 / 3.6)}
            found.append({"t": rows[i]["t"], "gear": int(rows[i]["mod_gear"]), "lowest_rpm": min(r["engine_rpm"] for r in part),
                "together_s": together["t"] - rows[i]["t"] if together else None, "strongest": max(r["acc"] for r in part), **speeds, **pull(rows, i)})
            i += len(part)
        i += 1
    return found


def wheelspin(rows):
    """How much faster than the road the fastest driven wheel turns, m/s."""
    worst = 0.0
    for r in rows:
        for w in range(4):
            if r[f"w{w}_driven"] > 0 and r[f"w{w}_radius"] > 0:
                worst = max(worst, abs(r[f"w{w}_speed"]) * r[f"w{w}_radius"] - r["speed"])
    return worst


def full_gas(rows):
    """Seconds at full gas with the pedal up, and what went wrong in them: the game cutting the throttle short of the limiter, the engine
    stuck near idle, and the clutch jumping between open and closed from one row to the next."""
    out = {"full_gas_s": 0.0, "gas_cut_s": 0.0, "near_idle_s": 0.0, "clutch_jumps": 0}
    for before, r in zip(rows, rows[1:]):
        if not (r["mod_gear"] > 0 and r["player_throttle"] > 0.95 and r["engagement"] > 0.99 and r["engine_live"]):
            continue
        dt = r["t"] - before["t"]
        out["full_gas_s"] += dt
        if r["engine_throttle"] < 0.05 and r["engine_rpm"] < 0.93 * r["max_rpm"]:
            out["gas_cut_s"] += dt
        if r["engine_rpm"] < 1.15 * r["idle_rpm"]:
            out["near_idle_s"] += dt
        out["clutch_jumps"] += abs(r["clutch_used"] - before["clutch_used"]) > 0.7
    return out


def slide_angle(rows):
    angles = [abs(math.degrees(math.atan2(r["rel_x"], abs(r["rel_y"])))) for r in rows if r["speed"] > 4]
    return max(angles, default=0.0)


def creep(rows):
    """Metres the car wandered in the longest stretch with less than STANDSTILL on the clock."""
    best, start = 0.0, None
    for i, r in enumerate(rows + [None]):
        if r is not None and r["speed"] < STANDSTILL:
            start = i if start is None else start
        elif start is not None:
            a, b = rows[start], rows[i - 1]
            if b["t"] - a["t"] > 1.0 and a.get("pos_x", -99) != -99:
                # The first half second still belongs to stopping.
                a = next(x for x in rows[start:i] if x["t"] - a["t"] > 0.5)
                best = max(best, math.hypot(b["pos_x"] - a["pos_x"], b["pos_y"] - a["pos_y"]))
            start = None
    return best


def wakes(rows):
    """Each time the car starts to move after its physics slept: (time, slept in s, lowest vertical speed, dip in mm). One that has lost its wheels for
    a step falls freely, about 0.245 m/s after 25 ms."""
    found, since = [], None
    for i, row in enumerate(rows):
        if row["speed"] == 0:
            since = row["t"] if since is None else since
            continue
        if since is not None and row["t"] - since >= SLEPT:
            after = until(rows, i, 0.3)
            dip = (rows[i - 1]["pos_z"] - min(r["pos_z"] for r in after)) * 1000 if row.get("pos_z", -99) != -99 else 0.0
            found.append((row["t"], row["t"] - since, min(r["vel_z"] for r in after[:3]), dip))
        since = None
    return found


def segments(rows):
    """(name, rows) for each step of a scripted drive; the whole file as one otherwise."""
    if not rows or "step" not in rows[0]:
        return [("drive", rows)]
    parts = []
    for row in rows:
        if not parts or parts[-1][0] != row["step"]:
            parts.append((row["step"], []))
        parts[-1][1].append(row)
    return parts


def figures(rows):
    """One flat table of numbers for a run, to compare with other runs of the same script."""
    out = {"seconds": rows[-1]["t"] - rows[0]["t"], "stalls": len(stalls(rows)), "top_speed": max(r["speed"] for r in rows),
           "wheelspin": wheelspin(rows), "slide_deg": slide_angle(rows), "creep_m": creep(rows), **full_gas(rows)}
    woken = wakes(rows)
    out["wakes"] = len(woken)
    out["wake_drops"] = sum(w[2] < FREE_FALL for w in woken)
    out["wake_dip_mm"] = max((w[3] for w in woken), default=0.0)
    for n, s in enumerate(shifts(rows), 1):
        key = f"shift{n}_{s['from']}{s['to']}_"
        for name in ("miss_rpm", "gap_s", "sync_s", "jolt_back", "jolt_ahead", "gained", "surge"):
            out[key + name] = s[name]
        out[key + "money"] = int(s["money"])
    for n, l in enumerate(launches(rows), 1):
        for name in ("lowest_rpm", "together_s", "strongest", "to_50_s", "to_100_s", "slip_s", "spin_s", "low_idle", "g", "to_3_s", "to_9_s"):
            out[f"launch{n}_{name}"] = l[name]
    for name, part in segments(rows):
        if name == "idle" and len(part) > 1: # without the first second, which still slows down
            calm = [r["acc"] for r in part if r["t"] - part[0]["t"] > 1.0]
            out["idle_jerk"] = max(calm) - min(calm) if calm else None
        if name != "drive" and len(part) > 1:
            out[f"step_{name}_s"] = part[-1]["t"] - part[0]["t"]
            out[f"step_{name}_acc_min"] = min(r["acc"] for r in part)
            out[f"step_{name}_acc_max"] = max(r["acc"] for r in part)
            out[f"step_{name}_rpm_max"] = max(r["engine_rpm"] for r in part)
            out[f"step_{name}_speed_end"] = part[-1]["speed"]
    return out


def show(value, digits=2):
    return "-" if value is None else f"{value:.{digits}f}"


def report(path):
    rows = load(path)
    if len(rows) < 10:
        print(f"{path}: too short")
        return
    f = figures(rows)
    print(f"{path}\n  {f['seconds']:.1f} s, {len(rows)} rows, {len(rows) / f['seconds']:.0f} a second, top {f['top_speed']:.1f} m/s, "
          f"stalls {f['stalls']}, wheelspin {f['wheelspin']:.1f} m/s, slide {f['slide_deg']:.0f} deg, creep {f['creep_m']:.3f} m")
    print(f"  full gas {f['full_gas_s']:.1f} s: throttle cut {f['gas_cut_s']:.2f} s, near idle {f['near_idle_s']:.2f} s, "
          f"clutch jumps {f['clutch_jumps']}")
    print(f"  wakes {f['wakes']}, of them without wheels {f['wake_drops']}, deepest dip {f['wake_dip_mm']:.1f} mm")
    for l in launches(rows):
        print(f"  {l['t']:6.2f}  launch in {l['gear']}: together after {show(l['together_s'])} s, lowest {l['lowest_rpm']:.0f} rpm, "
              f"strongest {l['strongest']:.1f} m/s2, 50 km/h {show(l['to_50_s'])} s")
    for s in shifts(rows):
        print(f"  {s['t']:6.2f}  {s['from']} -> {s['to']} at {s['speed']:4.1f} m/s: {s['miss_rpm']:+5.0f} rpm ({s['miss']:+.0%}), "
              f"together after {show(s['sync_s'])} s, jolt {s['jolt_back']:+.1f} / {s['jolt_ahead']:+.1f} m/s2{'  MONEY SHIFT' if s['money'] else ''}")
    for t in stalls(rows):
        print(f"  {t:6.2f}  stalled")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for name in sys.argv[1:]:
        report(name)
