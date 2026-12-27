"""Drives the game through the mod's test driver (src/dev), and measures. Needs developer_tools = true in mt.ini.

  status                                is the mod there, and could it drive now?
  try coords|heading|ground|fixed|density|velocity     one of the natives that move a car
  mark <place>                          keeps where the car stands, as a start for scripts
  go <place> | go <x> <y> <z> <heading>   takes the car there, however far (heading in radians, 0 north, to the left)
  spawn <car>                           makes a car and puts the player into it, at the place "straight" (go there first)
  cars [<class or name>]                the cars it can make
  dump <name>                           copies the car's data to drive/<name>.dump, for find_redline.py
  near                                  lists the cars around the player in mt.log
  clear                                 puts the cars that spawn made behind the start
  seat <high> <low>                     puts the player into a car, by its GUID in mt.log
  path <name>                           records the way you drive until Enter is pressed
  run <script> [--repeat N] [--label L] [--device controller|keyboard]
  suite [--repeat N] [--label L] [--device D] [--only a,b]
  fleet [<car>,...] [--set S] [--repeat N] [--label L] [--device D]     the set in each of the cars, kept as <label>-<car>
  measure <label>                       works the figures of kept runs out again, from their recordings
  table <label> [<label> ...]           the figures that tell about the feel, side by side
  compare <label> <label>
"""
import argparse
import ctypes
import json
import os
import re
import statistics
import sys
import time
import uuid
from ctypes import wintypes
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import analyze  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = Path(__file__).parent / "scripts"
RESULTS = ROOT / "out" / "drive"
DATA = Path(os.environ["LOCALAPPDATA"]) / "gta6-mt"
DRIVE = DATA / "drive"
RUNNERS = {"vodka.exe", "larp.exe", "larp-znver5.exe", "victory-amd.exe"}  # as src/injector/runners.hpp
SUITE = ["launch-clean", "launch-no-gas", "upshifts", "downshift-blip", "downshift-no-blip", "clutchless", "money-shift", "stop-hold", "reverse"]


# What the feel is tuned with, see docs/development.md.
SETS = {
    "launches": ["launch-light", "launch-clean", "launch-full", "launch-no-gas"],
    "shifts": ["upshifts", "upshift-easy", "downshift-blip", "downshift-short", "downshift-over", "downshift-no-blip"],
    "rest": ["idle-along", "money-shift", "stop-hold", "stall-rest", "reverse", "clutchless"],
}
SETS["feel"] = SETS["launches"] + SETS["shifts"] + ["idle-along"]
SETS["all"] = SETS["launches"] + SETS["shifts"] + SETS["rest"]
FLEET = ["caracara4x4", "gauntlet5", "emperor", "futo", "carbonrs", "hauler", "toros", "tempesta"]
# Their trackers call the police about 35 s after they were made, and at once in one driven before: made anew, driven last, and only through what matters most.
TRACKED = ["toros", "tempesta"]
TRACKED_SET = ["upshifts", "downshift-no-blip"]
TABLE = {
    "launch-light": ["launch1_slip_s", "launch1_low_idle", "launch1_g", "launch1_to_3_s", "stalls"],
    "launch-clean": ["launch1_slip_s", "launch1_spin_s", "launch1_low_idle", "launch1_g", "launch1_to_9_s", "stalls"],
    "launch-full": ["launch1_spin_s", "launch1_g", "launch1_to_9_s", "wheelspin", "stalls"],
    "launch-no-gas": ["stalls", "top_speed", "step_drop_s", "step_drop_acc_max"],
    "upshifts": ["shift1_12_sync_s", "shift1_12_surge", "shift2_23_sync_s", "shift2_23_surge", "top_speed"],
    "upshift-easy": ["shift1_12_miss_rpm", "shift1_12_sync_s", "shift1_12_surge", "shift1_12_jolt_back"],
    "downshift-blip": ["shift3_32_miss_rpm", "shift3_32_jolt_back", "shift3_32_jolt_ahead"],
    "downshift-no-blip": ["shift3_32_sync_s", "shift3_32_jolt_back", "shift3_32_gained"],
    "downshift-short": ["shift3_32_miss_rpm", "shift3_32_jolt_back"],
    "downshift-over": ["shift3_32_miss_rpm", "shift3_32_jolt_ahead"],
    "money-shift": ["stalls", "step_drop_acc_min"],
    "idle-along": ["idle_jerk", "stalls", "step_idle_speed_end"],
    "stop-hold": ["creep_m"],
    "stall-rest": ["stalls", "creep_m"],
    "clutchless": ["shift1_12_sync_s", "shift1_12_jolt_back"],
    "reverse": ["launch1_g", "stalls"],
}


class Trouble(Exception):
    pass


class Wanted(Trouble):
    """It passes by itself once they lose the player."""


# --- the game's window ---

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.OpenProcess.restype = wintypes.HANDLE
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
kernel32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
user32.GetForegroundWindow.restype = wintypes.HWND
for name in ("SetForegroundWindow", "BringWindowToTop", "IsIconic", "IsWindowVisible"):
    getattr(user32, name).argtypes = [wintypes.HWND]


def program_of(pid):
    process = kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not process:
        return ""
    size = wintypes.DWORD(1024)
    path = ctypes.create_unicode_buffer(size.value)
    ok = kernel32.QueryFullProcessImageNameW(process, 0, path, ctypes.byref(size))
    kernel32.CloseHandle(process)
    return os.path.basename(path.value).lower() if ok else ""


def game_window():
    """(window, process id) of the largest window of a runner."""
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def look(window, _):
        if user32.IsWindowVisible(window):
            pid = wintypes.DWORD()
            user32.GetWindowThreadProcessId(window, ctypes.byref(pid))
            if program_of(pid.value) in RUNNERS:
                rect = wintypes.RECT()
                user32.GetWindowRect(window, ctypes.byref(rect))
                found.append(((rect.right - rect.left) * (rect.bottom - rect.top), window, pid.value))
        return True

    user32.EnumWindows(look, 0)
    if not found:
        raise Trouble("The game is not running.")
    return max(found)[1:]


def picture_window():
    """(window, process id) of what the game draws in: a runner may lay a larger, still window behind it for the black bars."""
    backdrop, pid = game_window()
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def look(window, _):
        owner, name = wintypes.DWORD(), ctypes.create_unicode_buffer(64)
        user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
        user32.GetClassNameW(wintypes.HWND(window), name, 64)
        if owner.value == pid and name.value == "sgaWindowClass" and user32.IsWindowVisible(window):
            found.append(window)
        return True

    user32.EnumWindows(look, 0)
    return (found[0] if found else backdrop), pid


def bring_to_front():
    window, _ = game_window()
    if user32.GetForegroundWindow() == window:
        return
    if user32.IsIconic(window):
        user32.ShowWindow(window, 9)  # SW_RESTORE
    # Windows only lets the program in front hand the front on, so join its input for a moment.
    front = user32.GetWindowThreadProcessId(user32.GetForegroundWindow(), None)
    me = kernel32.GetCurrentThreadId()
    joined = front and user32.AttachThreadInput(me, front, True)
    user32.BringWindowToTop(window)
    user32.SetForegroundWindow(window)
    if joined:
        user32.AttachThreadInput(me, front, False)
    time.sleep(0.7)  # the game takes a moment to go on
    if user32.GetForegroundWindow() != window:
        raise Trouble("Windows did not let the game come to the front: click on it, then try again within a few seconds.")


# --- requests ---

def read_status():
    try:
        return json.loads((DRIVE / "status.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def cars():
    lines = (Path(__file__).parent / "cars.txt").read_text(encoding="utf-8").splitlines()
    return [line.split(" | ") for line in lines if not line.startswith("#")]


def model_of(name):
    for model, _, _, code in cars():
        if model == name:
            return code
    raise Trouble(f"No car is called {name}. 'cars' lists them.")


def clear(away=False, done=None):
    """Puts the cars this tool made behind the start, or far away, except the one the player sits in. `done`: a set of those that are dealt with."""
    # The log begins anew when it has grown large and the mod is loaded again; the cars are still there.
    logs = [DATA / "mt.old.log", DATA / "mt.log"]
    log = "".join(path.read_text(encoding="utf-8", errors="replace") for path in logs if path.exists())
    for car in dict.fromkeys(re.findall(r"Test driver: made ([0-9A-F]{16}:[0-9A-F]{16})", log)):
        if done is not None and car in done:
            continue
        status = ask("aside " + car.replace(":", " ") + (" away" if away else ""))
        if done is not None and status["message"] in ("gone", "moved away"):
            done.add(car)
        if status["message"] != "gone":
            print(f"{car}: {status['message'] or status['state']}")


def bring_places():
    """The places that come with the scripts, unless the player kept one of that name."""
    DRIVE.mkdir(parents=True, exist_ok=True)
    for place in (Path(__file__).parent / "places").glob("*.place"):
        if not (DRIVE / place.name).exists():
            (DRIVE / place.name).write_bytes(place.read_bytes())


def ask(command, body="", wait_answer=4.0):
    """Sends a request and returns the first answer to it."""
    bring_places()
    DRIVE.mkdir(parents=True, exist_ok=True)
    request = DRIVE / "request.txt"
    ident = uuid.uuid4().hex[:12]
    fresh = DRIVE / "request.tmp"
    fresh.write_text(f"{ident} {command}\n{body}", encoding="utf-8", newline="\n")
    os.replace(fresh, request)
    end = time.monotonic() + wait_answer
    while time.monotonic() < end:
        status = read_status()
        if status.get("id") == ident:
            return status
        time.sleep(0.05)
    request.unlink(missing_ok=True)  # it must not come true later
    raise Trouble("No answer from the mod. Is the game loaded and not paused, the mod in it, and developer_tools = true in mt.ini?")


def wait_for_end(ident, longest):
    end = time.monotonic() + longest
    while time.monotonic() < end:
        status = read_status()
        if status.get("id") == ident and status["state"] != "running":
            return status
        time.sleep(0.05)
    raise Trouble("The drive did not end in time.")


def script_text(name, device=None):
    path = Path(name) if name.endswith(".txt") else SCRIPTS / f"{name}.txt"
    if not path.is_file():
        raise Trouble(f"There is no script {path}.")
    text = path.read_text(encoding="utf-8")
    return f"{text}\ndevice {device}\n" if device else text


def drive(text):
    """One run. Returns (status, rows)."""
    longest = 25 + sum(float(m) for m in re.findall(r"max\s+([\d.]+)\s*(?:[;#].*)?$", text, re.M))
    bring_to_front()
    status = ask("run", text)
    if status["state"] == "running":
        status = wait_for_end(status["id"], longest)
    rows = analyze.load(DATA / status["file"]) if status["file"] else []
    return status, rows


# --- results ---

def spread(values):
    return max(values) - min(values)


def merge(runs):
    """Median and spread of each figure over the runs that have it."""
    out = {}
    for name in dict.fromkeys(n for run in runs for n in run):
        values = [run[name] for run in runs if run.get(name) is not None]
        if values:
            out[name] = {"median": statistics.median(values), "spread": spread(values), "runs": len(values)}
    return out


def run_script(name, repeat, label, device, quiet=False):
    text = script_text(name, device)
    name = Path(name).stem
    runs, files, starts = [], [], []
    for n in range(repeat):
        status, rows = drive(text)
        files.append(status["file"])
        note = f"  {status['message']}" if status["message"] else ""
        print(f"{name} {n + 1}/{repeat}: {status['state']}{note}  {status['file']}", flush=True)
        if "police" in status["message"]:
            raise Wanted("Not measured: the police are after the player.")
        if any(words in status["message"] for words in ("not in front", "paused", "no car that", "too far away")):
            raise Trouble(f"Stopped: {status['message']}.")
        if status["state"] in ("stopped", "crashed") or not rows:
            raise Trouble(f"Not measured any further: {status['state']}.")
        f = analyze.figures(rows)
        f["done"] = int(status["state"] == "finished")
        runs.append(f)
        starts.append(rows[0])
    result = {"script": name, "device": device or "as written", "files": files, "figures": merge(runs)}
    if repeat > 1:
        away = max(((s["pos_x"] - starts[0]["pos_x"]) ** 2 + (s["pos_y"] - starts[0]["pos_y"]) ** 2) ** 0.5 for s in starts)
        print(f"  starts within {away:.2f} m of each other")
    folder = RESULTS / label
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{name}{'-' + device if device else ''}.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
    for key, v in result["figures"].items():
        if not quiet and not key.startswith("step_"):
            print(f"  {key:28} {v['median']:10.2f}  +-{v['spread'] / 2:.2f}")


def go_to(command, *where):
    bring_to_front()
    status = ask(" ".join([command, *where]))
    if status["state"] == "running":
        status = wait_for_end(status["id"], 30)
    print(f"{status['state']}: {status['message']}", flush=True)
    return status["state"] == "finished"


def stay_seated():
    """A motorbike sometimes tips over as the player is put on it: up again, on the one made last."""
    for _ in range(3):
        time.sleep(1.5)
        if "no car" not in ask("status")["message"]:
            return True
        made = re.findall(r"Test driver: made ([0-9A-F]{16}):([0-9A-F]{16})", (DATA / "mt.log").read_text(encoding="utf-8", errors="replace"))
        print("Not in the car any more: back into it.", flush=True)
        go_to("seat", *made[-1])
    return False


def measured(label, script, repeat, device):
    for path in (RESULTS / label).glob(f"{script}*.json"):
        if path.stem in (script, f"{script}-{device}"):
            return len(json.loads(path.read_text(encoding="utf-8"))["files"]) >= repeat
    return False


def fleet(names, scripts, repeat, label, device, resume=False):
    lost = []
    for car in sorted(names, key=lambda name: name in TRACKED):
        todo = [n for n in TRACKED_SET if n in scripts] if car in TRACKED else scripts
        if resume:
            todo = [n for n in todo if not measured(f"{label}-{car}", n, repeat, device)]
        if not todo:
            continue
        print(f"=== {car}", flush=True)
        clear(away=car in TRACKED) # one may stand on the start, and new ones need room
        if not (go_to("go", "straight") or go_to("go", "straight")) or not go_to("spawn", model_of(car), *(["new"] if car in TRACKED else [])): # the car before has left the start
            lost.append(car)
            continue
        if car not in TRACKED and not stay_seated():
            lost.append(car)
            continue
        if car not in TRACKED: # no time to lose, and the car before is out of the way already
            clear()
        for name in todo:
            for patience in (45, 45, 45, 0):
                try:
                    run_script(name, repeat, f"{label}-{car}", device, quiet=True)
                    break
                except Wanted:
                    if not patience:
                        raise
                    print(f"The police: waiting {patience} s.", flush=True)
                    go_to("go", "straight") # from here on they ignore the player
                    time.sleep(patience)
                    go_to("go", "straight")
                except Trouble as trouble:
                    if "Not measured" not in str(trouble):
                        raise
                    if "stopped" in str(trouble): # the player has taken over: that is for all of it
                        raise
                    lost.append(f"{car} {name}")
                    break
    if lost:
        print("Not measured: " + ", ".join(lost))


def measure(label):
    for path in sorted((RESULTS / label).glob("*.json")):
        result = json.loads(path.read_text(encoding="utf-8"))
        kept = [analyze.load(DATA / f) for f in result["files"] if (DATA / f).is_file()]
        if kept:
            result["figures"] = {**{k: v for k, v in result["figures"].items() if k == "done"}, **merge([analyze.figures(r) for r in kept])}
            path.write_text(json.dumps(result, indent=1), encoding="utf-8")


def table(labels):
    print(" " * 34 + "".join(f"{label[-13:]:>14}" for label in labels))
    for script, names in TABLE.items():
        found = {}
        for label in labels:
            for path in (RESULTS / label).glob(f"{script}*.json"):
                if path.stem in (script, f"{script}-keyboard", f"{script}-controller"):
                    found[label] = json.loads(path.read_text(encoding="utf-8"))["figures"]
        for name in names if found else []:
            cells = [found.get(label, {}).get(name) for label in labels]
            print(f"{script + ' ' + name.replace('launch1_', '').replace('shift', ''):34}" +
                "".join(f"{c['median']:14.2f}" if c else f"{'-':>14}" for c in cells))


def compare(before, after):
    for path in sorted((RESULTS / before).glob("*.json")):
        other = RESULTS / after / path.name
        if not other.is_file():
            continue
        a, b = (json.loads(p.read_text(encoding="utf-8"))["figures"] for p in (path, other))
        print(path.stem)
        for key in dict.fromkeys([*a, *b]):
            if key not in a or key not in b:
                print(f"  {key:32} only in {before if key in a else after}")
                continue
            change = b[key]["median"] - a[key]["median"]
            # Smaller than the runs differ among themselves is no change.
            if abs(change) > max(a[key]["spread"], b[key]["spread"], abs(a[key]["median"]) * 0.02, 1e-3):
                print(f"  {key:32} {a[key]['median']:9.2f} -> {b[key]['median']:9.2f}  ({change:+.2f})")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("status")
    for name in ("try", "mark", "path", "dump"):
        commands.add_parser(name).add_argument("name")
    commands.add_parser("near")
    commands.add_parser("clear")
    commands.add_parser("cars").add_argument("name", nargs="?", default="")
    for name in ("go", "seat", "spawn"):
        commands.add_parser(name).add_argument("where", nargs="+")
    for name in ("run", "suite"):
        p = commands.add_parser(name)
        if name == "run":
            p.add_argument("name")
        p.add_argument("--repeat", type=int, default=1 if name == "run" else 3)
        p.add_argument("--label", default="last")
        p.add_argument("--device", choices=("controller", "keyboard"))
        p.add_argument("--only")
    p = commands.add_parser("fleet")
    p.add_argument("cars", nargs="?", default=",".join(FLEET))
    p.add_argument("--set", default="feel", help=", ".join(SETS) + ", or scripts with commas between them")
    p.add_argument("--repeat", type=int, default=2)
    p.add_argument("--label", default="fleet")
    p.add_argument("--resume", action="store_true", help="leave out what this label has already")
    p.add_argument("--device", choices=("controller", "keyboard"))
    commands.add_parser("measure").add_argument("label")
    commands.add_parser("table").add_argument("labels", nargs="+")
    p = commands.add_parser("compare")
    p.add_argument("before")
    p.add_argument("after")
    a = parser.parse_args()

    if a.command == "compare":
        compare(a.before, a.after)
    elif a.command == "fleet":
        fleet(a.cars.split(","), SETS.get(a.set) or a.set.split(","), a.repeat, a.label, a.device, a.resume)
    elif a.command == "measure":
        measure(a.label)
    elif a.command == "table":
        table(a.labels)
    elif a.command == "run":
        run_script(a.name, a.repeat, a.label, a.device)
    elif a.command == "suite":
        for name in a.only.split(",") if a.only else SUITE:
            run_script(name, a.repeat, a.label, a.device)
    elif a.command == "near":
        print(ask("near")["message"])
    elif a.command == "clear":
        bring_to_front()
        clear()
    elif a.command == "cars":
        for car in cars():
            if a.name.lower() in " ".join(car[:3]).lower():
                print(f"{car[0]:16} {car[2]:16} {car[1]}")
    elif a.command in ("go", "seat", "spawn"):
        if a.command == "spawn":
            a.where = [model_of(a.where[0])]
        bring_to_front()
        status = ask(" ".join([a.command, *a.where]))
        if status["state"] == "running":
            status = wait_for_end(status["id"], 30)
        print(f"{status['state']}: {status['message']}")
        return 0 if status["state"] == "finished" else 1
    elif a.command == "path":
        bring_to_front()
        print(ask(f"path {a.name}")["message"])
        input("Press Enter here when you have arrived. ")
        print(ask("stop")["state"])
    else:
        if a.command != "status":  # asking may not take the screen from the player
            bring_to_front()
        status = ask(a.command if a.command == "status" else f"{a.command} {a.name}")
        print(f"{status['state']}: {status['message'] or 'it could drive now'}  (mod built {status['build']})")
        return 0 if status["state"] != "failed" else 1
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Trouble as trouble:
        sys.exit(str(trouble))
