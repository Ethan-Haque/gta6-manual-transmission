"""Drives the game through the mod's test driver (src/dev), and measures. Needs developer_tools = true in mt.ini.

  status                                is the mod there, and could it drive now?
  try coords|heading|ground|fixed|density|velocity     one of the natives that move a car
  mark <place>                          keeps where the car stands, as a start for scripts
  go <place> | go <x> <y> <z> <heading>   takes the car there, however far (heading in radians, 0 north, to the left)
  spawn <car>                           makes a car and puts the player into it, at the place "straight" (go there first)
  cars [<class or name>]                the cars it can make
  near                                  lists the cars around the player in mt.log
  clear                                 puts the cars that spawn made behind the start
  seat <high> <low>                     puts the player into a car, by its GUID in mt.log
  path <name>                           records the way you drive until Enter is pressed
  run <script> [--repeat N] [--label L] [--device controller|keyboard]
  suite [--repeat N] [--label L] [--device D] [--only a,b]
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


class Trouble(Exception):
    pass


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


def clear():
    """Puts the cars this tool made behind the start, except the one the player sits in."""
    log = (DATA / "mt.log").read_text(encoding="utf-8", errors="replace")
    for car in dict.fromkeys(re.findall(r"Test driver: made ([0-9A-F]{16}:[0-9A-F]{16})", log)):
        status = ask("aside " + car.replace(":", " "))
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


def run_script(name, repeat, label, device):
    text = script_text(name, device)
    name = Path(name).stem
    runs, files, starts = [], [], []
    for n in range(repeat):
        status, rows = drive(text)
        files.append(status["file"])
        note = f"  {status['message']}" if status["message"] else ""
        print(f"{name} {n + 1}/{repeat}: {status['state']}{note}  {status['file']}")
        if status["state"] in ("stopped", "crashed") or not rows:
            raise Trouble("Not measured any further.")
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
        if not key.startswith("step_"):
            print(f"  {key:28} {v['median']:10.2f}  +-{v['spread'] / 2:.2f}")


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
    for name in ("try", "mark", "path"):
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
    p = commands.add_parser("compare")
    p.add_argument("before")
    p.add_argument("after")
    a = parser.parse_args()

    if a.command == "compare":
        compare(a.before, a.after)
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
