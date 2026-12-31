"""Releases a version everywhere: GitHub, PengVIn's Mod Browser through catalog.json, and PengVIn's community catalog.

    python tools/release.py 0.1.6 notes.md --tested "Tested live in the title on PengVIn 0.3.3."
    python tools/release.py 0.1.6 notes.md --dry-run      only looks, and tells what it would do

notes.md says what changed, for players; the download and install lines are added to it. Start on develop with everything committed.

  1. sets the version in CMakeLists.txt, commits and pushes develop
  2. opens the pull request to main, or takes the open one, waits for its checks and merges it
  3. tags the merge; the workflow builds, publishes the release and writes catalog.json
  4. puts the notes into the release
  5. checks the published zip, updates our entry in the community catalog and opens the pull request there. Its maintainers merge it.

It stops at the first problem. Run it again with the same arguments: what is done already is skipped.

Step 5 needs a GTAHub token that may read and write repositories: from GTAHUB_TOKEN, from the system's keyring, or typed in when asked. To
put it into the keyring, once:

    secret-tool store --label="GTAHub releases" service gtahub account haque243

Without one the entry is only committed in out/community-mods, with the commands to go on by hand. Needs git, gh (logged in) and objdump.
"""
import argparse
import getpass
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import tomllib
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REPO = "Ethan-Haque/gta6-manual-transmission"
HUB = "https://git.gtahub.st"
COMMUNITY = "pengvin-community/pengvin-community-mods"
FORK = "haque243/pengvin-community-mods"
ENTRY = "manual-transmission"
CLONE = ROOT / "out" / "community-mods"
MAX_GLIBC = 38  # 2.38, the community catalog's limit
CHECKS_TIMEOUT = 45 * 60

# Below the notes of every release.
FOOTER = """**Download**
- **Windows**: `GTA6-Manual-Transmission.dll` is all you need; replace the old one. The Windows zip adds the docs.
- **Linux (PengVIn)**: the zip ending in `pengvin-linux.zip`, or install it through PengVIn's launcher.

The [install steps](https://github.com/{repo}#install) are in the README. **Needs** game build Scarlett 1.0.2.1 and a \
[supported runner](https://github.com/{repo}#compatibility).

**Single player only.** Do not use it online. Unofficial, and not affiliated with Rockstar Games or Take-Two Interactive.

**Full changelog**: https://github.com/{repo}/compare/v{previous}...v{version}
"""


def run(*command, cwd=ROOT, text=None, env=None, check=True) -> str:
    done = subprocess.run(command, cwd=cwd, input=text, env=env, capture_output=True, encoding="utf-8")
    if check and done.returncode:
        raise SystemExit(f"Stopped: {' '.join(command[:4])} failed.\n{(done.stderr or done.stdout).strip()}")
    return done.stdout.strip() if done.returncode == 0 else ""


def gh_json(*command):
    return json.loads(run("gh", *command))


def say(text: str) -> None:
    print(text, flush=True)


def number(version: str) -> tuple:
    return tuple(int(part) for part in version.split("."))


# --- GitHub ---

def cmake_version() -> str:
    return re.search(r"^project\(.* VERSION ([0-9.]+) ", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"), re.M)[1]


def tag_on_github(version: str) -> bool:
    return bool(run("git", "ls-remote", "--tags", "origin", f"refs/tags/v{version}"))


def previous_version(version: str) -> str:
    tags = [tag[1:] for tag in run("git", "tag", "--list", "v*").split() if re.fullmatch(r"v\d+\.\d+\.\d+", tag)]
    return max((tag for tag in tags if number(tag) < number(version)), key=number)


def check_start(version: str) -> None:
    if run("git", "branch", "--show-current") != "develop":
        raise SystemExit("Stopped: switch to develop first.")
    if run("git", "status", "--porcelain"):
        raise SystemExit("Stopped: there are uncommitted changes.")
    if run("git", "rev-list", "HEAD..origin/develop"):
        raise SystemExit("Stopped: origin/develop has commits that are not here. Pull first.")
    if number(version) < number(cmake_version()):
        raise SystemExit(f"Stopped: {version} is older than {cmake_version()} in CMakeLists.txt.")


def set_version(version: str) -> None:
    if cmake_version() != version:
        path = ROOT / "CMakeLists.txt"
        data = path.read_bytes().decode("utf-8")
        path.write_bytes(re.sub(r"^(project\(.* VERSION )[0-9.]+", rf"\g<1>{version}", data, count=1, flags=re.M).encode("utf-8"))
        run("git", "commit", "-m", f"Set the version to {version}", "--", "CMakeLists.txt")
    if run("git", "rev-list", "origin/develop..HEAD"):
        run("git", "push", "origin", "develop")
    say(f"develop has version {version}.")


def wait_for_checks(pr: int, head: str) -> None:
    say(f"Waiting for the checks of pull request #{pr} ...")
    deadline = time.monotonic() + CHECKS_TIMEOUT
    while time.monotonic() < deadline:
        state = gh_json("pr", "view", str(pr), "--json", "headRefOid,statusCheckRollup")
        checks = state["statusCheckRollup"]
        failed = [c["name"] for c in checks if c["status"] == "COMPLETED" and c["conclusion"] not in ("SUCCESS", "SKIPPED", "NEUTRAL")]
        if state["headRefOid"] == head and failed:
            raise SystemExit(f"Stopped: {', '.join(failed)} failed. See https://github.com/{REPO}/pull/{pr}/checks")
        passed = {c["name"] for c in checks if c["conclusion"] == "SUCCESS"}
        if state["headRefOid"] == head and {"build", "linux"} <= passed and all(c["status"] == "COMPLETED" for c in checks):
            return
        time.sleep(20)
    raise SystemExit("Stopped: the checks took too long. Run this again later.")


def merge(version: str, notes: str, title: str) -> str:
    """Merges develop into main, and returns the merge commit."""
    head = run("git", "rev-parse", "HEAD")

    def pull_requests():
        return gh_json("pr", "list", "--state", "all", "--head", "develop", "--base", "main", "--limit", "20",
                       "--json", "number,state,headRefOid,mergeCommit")

    found = pull_requests()
    merged = next((pr for pr in found if pr["state"] == "MERGED" and pr["headRefOid"] == head), None)
    if not merged:
        if not any(pr["state"] == "OPEN" for pr in found):
            run("gh", "pr", "create", "--base", "main", "--head", "develop", "--title", title, "--body-file", "-", text=notes)
            found = pull_requests()
        pr = next(pr["number"] for pr in found if pr["state"] == "OPEN")
        wait_for_checks(pr, head)
        run("gh", "pr", "merge", str(pr), "--merge", "--match-head-commit", head)
        merged = next(p for p in pull_requests() if p["number"] == pr)
    say(f"Pull request #{merged['number']} is merged.")
    return merged["mergeCommit"]["oid"]


def tag(version: str, commit: str) -> None:
    run("git", "fetch", "origin")
    if not run("git", "tag", "--list", f"v{version}"):
        run("git", "tag", f"v{version}", commit)
    if run("git", "rev-parse", f"v{version}^{{commit}}") != commit:
        raise SystemExit(f"Stopped: there is a local tag v{version} on another commit.")
    run("git", "push", "origin", f"refs/tags/v{version}")
    say(f"Tagged v{version}.")


def wait_for_release(version: str) -> None:
    say(f"Waiting for the release of v{version} ...")
    deadline = time.monotonic() + CHECKS_TIMEOUT
    while time.monotonic() < deadline:
        runs = gh_json("run", "list", "--workflow", "build.yml", "--branch", f"v{version}", "--event", "push", "--limit", "1",
                       "--json", "status,conclusion,url")
        if runs and runs[0]["status"] == "completed":
            if runs[0]["conclusion"] != "success":
                raise SystemExit(f"Stopped: the release workflow failed. See {runs[0]['url']}")
            return
        time.sleep(20)
    raise SystemExit("Stopped: the release took too long. Run this again later.")


def release_notes(version: str, notes: str) -> str:
    return notes.strip() + "\n\n" + FOOTER.format(repo=REPO, version=version, previous=previous_version(version))


def publish_notes(version: str, body: str) -> None:
    if gh_json("release", "view", f"v{version}", "--json", "body")["body"].replace("\r\n", "\n").strip() != body.strip():
        run("gh", "release", "edit", f"v{version}", "--notes-file", "-", text=body)
    say(f"Released: https://github.com/{REPO}/releases/tag/v{version}")


# --- PengVIn's community catalog ---

def published_package(version: str) -> dict:
    """The new values for a catalog entry, after a look into the zip that players download."""
    asset = f"gta6-manual-transmission-v{version}-pengvin-linux.zip"
    with tempfile.TemporaryDirectory() as folder:
        run("gh", "release", "download", f"v{version}", "--pattern", asset, "--dir", folder)
        package = Path(folder) / asset
        data = package.read_bytes()
        sha256 = hashlib.sha256(data).hexdigest()
        with zipfile.ZipFile(package) as archive:
            mod = tomllib.loads(archive.read("gta6-manual-transmission/mod.toml").decode())
            archive.getinfo("gta6-manual-transmission/LICENSE")
            library = Path(folder) / "library.so"
            library.write_bytes(archive.read(f"gta6-manual-transmission/{mod['library']}"))
        headers = run("objdump", "-p", str(library))
    if mod["version"] != version:
        raise SystemExit(f"Stopped: the published zip has version {mod['version']}.")
    needed = set(re.findall(r"NEEDED\s+(\S+)", headers))
    if needed - {"libc.so.6", "libm.so.6", "ld-linux-x86-64.so.2"}:
        raise SystemExit(f"Stopped: the library needs {', '.join(sorted(needed))}.")
    glibc = max(int(minor) for minor in re.findall(r"GLIBC_2\.(\d+)", headers))
    if glibc > MAX_GLIBC:
        raise SystemExit(f"Stopped: the library needs GLIBC 2.{glibc}; the community catalog allows 2.{MAX_GLIBC}.")

    run("git", "fetch", "origin")
    ours = json.loads(run("git", "show", "origin/main:catalog.json"))["mods"][0]
    if (ours["version"], ours["prebuilt"]["sha256"]) != (version, sha256):
        raise SystemExit("Stopped: catalog.json on main does not match the published zip.")
    published = gh_json("release", "view", f"v{version}", "--json", "publishedAt")["publishedAt"]
    return {"version": version, "updated": published, "tag": f"v{version}", "asset": asset, "sha256": sha256, "size": len(data), "glibc": glibc}


def entry_of(text: str) -> dict:
    return next(mod for mod in json.loads(text)["mods"] if mod["id"] == ENTRY)


def updated_catalog(text: str, new: dict) -> str:
    """Changes only our entry, and nothing in how the file is written."""
    start = text.index(f'"id": "{ENTRY}"')
    end = text.find('"id": ', start + 6)
    end = len(text) if end < 0 else end
    block = text[start:end]
    for key in ("version", "updated", "tag", "asset", "sha256", "size"):
        block, count = re.subn(rf'("{key}": )("[^"]*"|\d+)', lambda m: m[1] + json.dumps(new[key]), block)
        if count != 1:
            raise SystemExit(f"Stopped: the community entry has {count} times \"{key}\". Its form has changed; update it by hand.")
    result = text[:start] + block + text[end:]
    before, after = json.loads(text), json.loads(result)
    for catalog in (before, after):
        catalog["mods"] = [mod for mod in catalog["mods"] if mod["id"] != ENTRY]
    if before != after:
        raise SystemExit("Stopped: the update would change other entries.")
    return result


def hub(path: str, token: str = "", method: str = "GET", body: dict | None = None):
    headers = {"Accept": "application/json", "Content-Type": "application/json", "User-Agent": "release-script"}
    if token:
        headers["Authorization"] = f"token {token}"
    request = urllib.request.Request(f"{HUB}/api/v1/{path}", method=method, headers=headers, data=json.dumps(body).encode() if body else None)
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            return json.load(response)
    except urllib.error.HTTPError as error:
        raise SystemExit(f"Stopped: GTAHub answered {error.code} to {method} {path}.\n{error.read().decode(errors='replace')[:500]}") from None
    except urllib.error.URLError as error:
        raise SystemExit(f"Stopped: GTAHub is out of reach: {error.reason}") from None


def hub_token() -> str:
    token = os.environ.get("GTAHUB_TOKEN", "").strip()
    if not token and shutil.which("secret-tool"):
        token = run("secret-tool", "lookup", "service", "gtahub", "account", FORK.split("/")[0], check=False)
    if not token and sys.stdin.isatty():
        token = getpass.getpass("GTAHub token (Enter to go on by hand): ").strip()
    return token


def our_pull_request() -> dict | None:
    """An update of ours that still waits there. The new version then goes into it."""
    for page in range(1, 20):
        found = hub(f"repos/{COMMUNITY}/pulls?state=open&limit=50&page={page}")
        for pr in found:
            head = pr["head"]
            if ((head.get("repo") or {}).get("full_name") or "").lower() == FORK.lower() and head["ref"].startswith(ENTRY):
                return pr
        if not found:
            break
    return None


def community_text(old: str, new: dict, notes: str, tested: str) -> str:
    # "#11" would be an issue of theirs.
    notes = re.sub(r"(?<![\w/&])#(\d+)\b", rf"https://github.com/{REPO}/issues/\1", notes.strip())
    return f"""## Summary
Updates Manual Transmission from {old} to {new['version']}, using the official upstream prebuilt. I am the mod's author.

{notes}

Upstream: https://github.com/{REPO}/releases/tag/v{new['version']}

## Type of change
- [x] Update or bug fix to an existing mod

## Checklist
- [x] `catalog.json` is valid JSON; only this entry changed
- [x] Version matches the `mod.toml` in the release
- [x] The library needs only libc and libm, at most GLIBC 2.{new['glibc']}
- [x] New release tag; SHA-256 and size are those of the public download
- [x] Upstream `LICENSE` included

## Testing done
{tested or "Not tested live in the title."} The upstream release build passed its automated tests, including loading the library into a stand-in host.
"""


def update_community(version: str, notes: str, tested: str, dry: bool) -> None:
    new = published_package(version)
    if not (CLONE / ".git").exists():
        CLONE.parent.mkdir(exist_ok=True)
        run("git", "clone", "--filter=blob:none", "--sparse", f"{HUB}/{COMMUNITY}.git", str(CLONE))
        run("git", "remote", "add", "fork", f"{HUB}/{FORK}.git", cwd=CLONE)
    run("git", "fetch", "origin", "main", cwd=CLONE)
    run("git", "fetch", "fork", "--prune", cwd=CLONE)

    listed = entry_of(run("git", "show", "origin/main:catalog.json", cwd=CLONE))["version"]
    if number(listed) >= number(version):
        say(f"The community catalog has {listed} already.")
        return
    waiting = our_pull_request()
    branch = waiting["head"]["ref"] if waiting else f"{ENTRY}-{version}"
    pushed = run("git", "rev-parse", "--verify", "--quiet", f"refs/remotes/fork/{branch}", cwd=CLONE, check=False)
    run("git", "checkout", "--force", "-B", branch, pushed or "origin/main", cwd=CLONE)

    path = CLONE / "catalog.json"
    path.write_bytes(updated_catalog(path.read_bytes().decode("utf-8"), new).encode("utf-8"))
    run("git", "diff", "--check", cwd=CLONE)
    changes = run("git", "diff", "--unified=0", cwd=CLONE)
    title, body = f"{ENTRY}: update to {version}", community_text(listed, new, notes, tested)
    if dry:
        where = f"pull request #{waiting['number']}" if waiting else "a new pull request"
        say(f"Would update the community catalog from {listed} to {version} in {where}, branch {branch}:\n{changes or '(pushed already)'}\n\n{body}")
        run("git", "checkout", "--force", cwd=CLONE)
        return
    if changes:
        # Their rules: no title of the game and no attribution lines in commits.
        run("git", "commit", "-m", title, "--", "catalog.json", cwd=CLONE)

    changed = run("git", "diff", "--stat", f"v{listed}", f"v{version}", "--", "src/config.cpp", "src/config.hpp", check=False)
    if changed:
        say(f"The settings or bindings changed since {listed}. See whether `hotkeys` and `notes` in the community entry still hold.")

    token = hub_token()
    compare = f"{HUB}/{COMMUNITY}/compare/main...{FORK.split('/')[0]}:{branch}"
    if not token:
        where = f"{HUB}/{COMMUNITY}/pulls/{waiting['number']}" if waiting else compare
        say(f"To go on by hand:\n\n  git -C {CLONE} push fork {branch}\n\nThen open {where}\nTitle: {title}\n\n{body}")
        return
    # Git gets the token through the environment, so that it is in no command line and no file.
    helper = f"!f() {{ echo username={FORK.split('/')[0]}; echo \"password=$GTAHUB_TOKEN\"; }}; f"
    run("git", "-c", "credential.helper=", "-c", f"credential.helper={helper}", "push", "fork", branch, cwd=CLONE,
        env={**os.environ, "GTAHUB_TOKEN": token, "GIT_TERMINAL_PROMPT": "0", "GIT_ASKPASS": "", "SSH_ASKPASS": ""})
    if waiting:
        pr = hub(f"repos/{COMMUNITY}/pulls/{waiting['number']}", token, "PATCH", {"title": title, "body": body})
    else:
        pr = hub(f"repos/{COMMUNITY}/pulls", token, "POST",
                 {"base": "main", "head": f"{FORK.split('/')[0]}:{branch}", "title": title, "body": body})
        hub(f"repos/{COMMUNITY}/pulls/{pr['number']}", token, "PATCH", {"allow_maintainer_edit": True})
    say(f"Community catalog: {pr['html_url']} waits for its maintainers.")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", help="such as 0.1.6")
    parser.add_argument("notes", type=Path, help="what changed, as Markdown")
    parser.add_argument("--title", help="of the pull request to main")
    parser.add_argument("--tested", default="", help="a sentence for the community catalog on what you tried in the game")
    parser.add_argument("--dry-run", action="store_true", help="change nothing on GitHub, GTAHub or in this repository")
    parser.add_argument("--yes", action="store_true", help="do not ask before starting")
    args = parser.parse_args()
    version, notes = args.version.removeprefix("v"), args.notes.read_text(encoding="utf-8")
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        parser.error("the version has to be like 0.1.6")
    if not notes.strip():
        parser.error("the notes are empty")

    run("gh", "auth", "status")
    run("git", "fetch", "origin", "--tags")
    released = tag_on_github(version)
    if not released:
        check_start(version)
    body = release_notes(version, notes)

    if args.dry_run:
        if not released:
            commits = run("git", "log", "--oneline", "--no-merges", "origin/main..HEAD")
            say(f"Would release v{version} from develop, with these commits:\n{commits}\n\nNotes:\n\n{body}")
            say("The community catalog follows once the zip is published.")
            return
        say(f"v{version} is tagged already. Its notes would be:\n\n{body}")
        update_community(version, notes, args.tested, dry=True)
        return

    if not args.yes:
        what = "is tagged already; finish its release" if released else "will be merged to main, tagged and published"
        if input(f"v{version} {what}, and its update sent to the community catalog. Go on? [y/N] ").strip().lower() != "y":
            raise SystemExit("Nothing was done.")
    if not released:
        set_version(version)
        tag(version, merge(version, notes, args.title or f"Release v{version}"))
    wait_for_release(version)
    publish_notes(version, body)
    update_community(version, notes, args.tested, dry=False)


if __name__ == "__main__":
    main()
