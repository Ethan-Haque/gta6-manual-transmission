"""Films scripted drives and cuts them. Only the game's window and the game's sound are recorded, never the desktop.

  take <name> <script> [--device controller|keyboard]    drives the script and films it, into out/videos/takes/
  roll <name> <seconds>                                  films without driving
  cut <shotlist.json>                                    puts takes together, into out/videos/

A shot list: {"out": "blip.mp4", "height": 1080, "fps": 30, "shots": [{"take": "blip", "from": "lift-0.5", "to": "coast+0.8",
"speed": 0.5, "caption": "Blip the gas"}]}. `from` and `to` are the start of a step of the script, or seconds into the take.
`crop` [x, y, size], each a share of the picture, goes closer; `title` is large and in the middle; `fade` darkens the last seconds.
Needs ffmpeg, and the target capture_audio built.
"""
import argparse
import json
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import analyze  # noqa: E402
import mt_drive  # noqa: E402

ROOT = mt_drive.ROOT
VIDEOS = ROOT / "out" / "videos"
TAKES = VIDEOS / "takes"
WIDTH, HEIGHT = 2560, 1440  # of the takes; another shape gets black bars
AUDIO = ROOT / "build" / "Release" / "capture_audio.exe"
FONT = "assets/fonts/BarlowSemiCondensed-Medium.ttf"  # from ROOT, which spares the escaping of a drive letter


class Recorder:
    """The picture of one window and the sound of its program, each with the time of its beginning."""

    def __init__(self, name, window, pid, longest, fps=60):
        TAKES.mkdir(parents=True, exist_ok=True)
        self.video, self.sound, self.meta = (TAKES / f"{name}{end}" for end in (".mkv", ".wav", ".json"))
        if not AUDIO.is_file():
            raise mt_drive.Trouble("Build capture_audio first: cmake --build build --config Release --target capture_audio")
        self.audio = subprocess.Popen([AUDIO, str(pid), self.sound, str(longest)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        # The clock of each frame, then a timeline from 0; the first one is read from the log.
        source = (f"gfxcapture=hwnd={int(window)}:capture_cursor=0:max_framerate={fps}:width={WIDTH}:height={HEIGHT}:resize_mode=scale_aspect:scale_mode=bicubic,settb=1/1000000,setpts=RTCTIME,"
                  "showinfo=checksum=0,setpts=PTS-STARTPTS,hwdownload,format=bgra,format=yuv420p")
        self.ffmpeg = subprocess.Popen(
            ["ffmpeg", "-hide_banner", "-y", "-filter_complex", source, "-t", str(longest), "-fps_mode", "vfr",
             # On the processor: AMD's encoder gets 26 frames a second beside the game, this one 45.
             "-c:v", "libx264", "-preset", "ultrafast", "-crf", "14", "-threads", "6", self.video],
            stdin=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
        self.first, self.frames, self.log = None, 0, []
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()
        self.sound_began = float(self.audio.stdout.readline() or 0)
        end = time.monotonic() + 8
        while self.first is None and time.monotonic() < end and self.ffmpeg.poll() is None:
            time.sleep(0.02)
        if self.first is None or not self.sound_began:
            self.stop()
            raise mt_drive.Trouble("The recording did not start:\n" + "\n".join(self.log[-8:]))

    def _read(self):
        for line in self.ffmpeg.stderr:
            found = re.search(r"\bn:\s*\d+ pts:\s*(\d+)", line)
            if found:
                self.frames += 1
                self.last = int(found[1]) / 1e6
                self.first = self.first or self.last
            else:
                self.log = self.log[-40:] + [line.rstrip()]

    def stop(self, **more):
        for recorder in (self.ffmpeg, self.audio):
            try:
                recorder.stdin.write("q\n")
                recorder.stdin.flush()
            except OSError:
                pass  # it has ended by itself
        stuck = []
        for recorder in (self.ffmpeg, self.audio):
            try:
                recorder.wait(20)
            except subprocess.TimeoutExpired:
                recorder.kill()
                stuck.append(Path(recorder.args[0]).stem)
        self.reader.join(5)
        if stuck:
            raise mt_drive.Trouble(f"Did not stop, so the take is lost: {', '.join(stuck)}. Did the window's picture stand still?")
        if self.first:
            meta = {"video_began": self.first, "sound_began": self.sound_began, "seconds": self.last - self.first, "frames": self.frames, **more}
            self.meta.write_text(json.dumps(meta, indent=1), encoding="utf-8")
            print(f"{self.video.name}: {meta['seconds']:.1f} s, {self.frames / max(meta['seconds'], 0.1):.0f} frames a second")


def take(name, script, device):
    text = mt_drive.script_text(script, device) + "\ncard off\n"
    longest = 15 + sum(float(m) for m in re.findall(r"max\s+([\d.]+)\s*(?:[;#].*)?$", text, re.M))
    mt_drive.bring_to_front()
    recorder = Recorder(name, *mt_drive.picture_window(), longest)
    status = {}
    try:
        status, _ = mt_drive.drive(text)
        time.sleep(0.5)
    finally:
        recorder.stop(drive=status.get("file", ""), state=status.get("state", "failed"))
    print(f"{status['state']} {status['message']}")


def roll(name, seconds):
    mt_drive.bring_to_front()
    recorder = Recorder(name, *mt_drive.picture_window(), seconds + 1)
    time.sleep(seconds)
    recorder.stop()


def moment(where, meta, rows):
    """Seconds into the take."""
    if isinstance(where, (int, float)):
        return float(where)
    name, sign, shift = re.fullmatch(r"([\w-]*?\w)(?:([+-])(\d*\.?\d+))?", where).groups()
    row = next((r for r in rows if r["step"] == name), None)
    if row is None:
        raise mt_drive.Trouble(f"There is no step {name} in the drive.")
    return row["clock"] - meta["video_began"] + (float(shift) * (-1 if sign == "-" else 1) if shift else 0.0)


def ffmpeg(*arguments):
    done = subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *map(str, arguments)], cwd=ROOT, capture_output=True, text=True)
    if done.returncode:
        raise mt_drive.Trouble(done.stderr.strip()[-1500:])


def cut(path):
    plan = json.loads(Path(path).read_text(encoding="utf-8"))
    height = plan.get("height", 1080)
    parts = []
    work = VIDEOS / "parts"
    work.mkdir(parents=True, exist_ok=True)
    for n, shot in enumerate(plan["shots"]):
        meta = json.loads((TAKES / f"{shot['take']}.json").read_text(encoding="utf-8"))
        rows = analyze.load(mt_drive.DATA / meta["drive"]) if meta.get("drive") else []
        start, end = (moment(shot[k], meta, rows) for k in ("from", "to"))
        start, end = max(0.0, start), min(end, meta["seconds"])
        if end - start < 0.1:
            raise mt_drive.Trouble(f"Shot {n + 1} is empty.")
        speed = shot.get("speed", 1.0)
        sound_start = start + meta["video_began"] - meta["sound_began"]
        length = (end - start) / speed
        x, y, size = shot.get("crop", (0, 0, 1))
        picture = (f"[0:v]setpts=(PTS-STARTPTS)/{speed},fps={plan.get('fps', 60)},crop=iw*{size}:ih*{size}:iw*{x}:ih*{y},"
                   f"scale=-2:{height}:flags=lanczos")
        if shot.get("title"):
            text = work / f"title{n}.txt"
            text.write_text(shot["title"], encoding="utf-8")
            picture += (f",drawtext=fontfile={FONT}:textfile={text.relative_to(ROOT).as_posix()}:expansion=none:fontsize=h/9:fontcolor=white:"
                        "shadowcolor=black@0.6:shadowx=3:shadowy=3:x=(w-tw)/2:y=h*0.2:alpha='min(1,t/0.4)'")
        if shot.get("caption"):
            text = work / f"caption{n}.txt"  # from a file: no escaping of what it says
            text.write_text(shot["caption"], encoding="utf-8")
            picture += (f",drawtext=fontfile={FONT}:textfile={text.relative_to(ROOT).as_posix()}:expansion=none:fontsize=h/18:fontcolor=white:"
                        "borderw=0:shadowcolor=black@0.6:shadowx=2:shadowy=2:x=w*0.05:y=h*0.07:alpha='min(1,t/0.3)'")
        tempo = ",".join(["atempo=0.5"] * 2 + [f"atempo={speed * 4}"]) if speed < 0.5 else f"atempo={speed}"
        dark = f"fade=t=out:st={length - shot['fade']:.3f}:d={shot['fade']}" if shot.get("fade") else ""
        picture += f",{dark}" if dark else ""
        quiet = f",a{dark}" if dark else ""
        part = work / f"part{n}.mkv"
        ffmpeg("-ss", f"{start:.3f}", "-t", f"{end - start:.3f}", "-i", TAKES / f"{shot['take']}.mkv",
               "-ss", f"{max(0.0, sound_start):.3f}", "-t", f"{end - start:.3f}", "-i", TAKES / f"{shot['take']}.wav",
               "-filter_complex", f"{picture},format=yuv420p[v];[1:a]{tempo},afade=t=in:d=0.03,apad=whole_dur={length:.3f}{quiet}[a]",
               "-map", "[v]", "-map", "[a]", "-t", f"{length:.3f}", "-c:v", "h264_amf", "-quality", "quality", "-rc", "cqp",
               "-qp_i", "16", "-qp_p", "18", "-c:a", "pcm_s16le", "-ar", "48000", part)
        parts.append(part)
    listing = work / "parts.txt"
    listing.write_text("".join(f"file '{p.name}'\n" for p in parts), encoding="utf-8")
    out = VIDEOS / plan["out"]
    ffmpeg("-f", "concat", "-safe", "0", "-i", listing, "-c:v", "libx264", "-preset", "medium", "-crf", "19", "-pix_fmt", "yuv420p",
           "-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart", out)
    print(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    p = commands.add_parser("take")
    p.add_argument("name")
    p.add_argument("script")
    p.add_argument("--device", choices=("controller", "keyboard"))
    p = commands.add_parser("roll")
    p.add_argument("name")
    p.add_argument("seconds", type=float)
    commands.add_parser("cut").add_argument("shotlist")
    a = parser.parse_args()
    if a.command == "take":
        take(a.name, a.script, a.device)
    elif a.command == "roll":
        roll(a.name, a.seconds)
    else:
        cut(a.shotlist)


if __name__ == "__main__":
    try:
        main()
    except mt_drive.Trouble as trouble:
        sys.exit(str(trouble))
