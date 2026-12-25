"""Writes catalog.json, from which PengVIn's Mod Browser installs and updates the mod.

    python tools/pengvin_catalog.py <pengvin-linux zip> <release tag> <owner/repo> <catalog.json>

The release workflow runs this for the zip it has published. PengVIn checks the download against the checksum in here.
"""
import hashlib
import json
import sys
import tomllib
import zipfile
from pathlib import Path


def catalog(package: Path, tag: str, repo: str) -> dict:
    with zipfile.ZipFile(package) as archive:
        manifests = [name for name in archive.namelist() if name.count("/") == 1 and name.endswith("/mod.toml")]
        if len(manifests) != 1:
            raise SystemExit(f"{package}: wanted one folder with a mod.toml, found {manifests}")
        mod_id = manifests[0].split("/")[0]
        mod = tomllib.loads(archive.read(manifests[0]).decode())
        if f"{mod_id}/{mod['library']}" not in archive.namelist():
            raise SystemExit(f"{package}: {mod['library']} is missing")
    if tag != f"v{mod['version']}":
        raise SystemExit(f"The tag is {tag}, but the package has version {mod['version']}")
    data = package.read_bytes()
    return {
        "schema_version": 1,
        "mods": [{
            "id": mod_id,  # the folder's name, so that the settings are the same as after unpacking by hand
            "name": mod["name"],
            "version": mod["version"],
            "author": mod["author"],
            "category": "Gameplay",
            "summary": mod["description"],
            "library": mod["library"],
            "hotkeys": "F4 or View + Y: menu",
            "upstream": f"https://github.com/{repo}",
            "prebuilt": {
                "repo": repo,
                "tag": tag,
                "asset": package.name,
                "sha256": hashlib.sha256(data).hexdigest(),
                "size": len(data),
            },
        }],
    }


if __name__ == "__main__":
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    text = json.dumps(catalog(Path(sys.argv[1]), sys.argv[2], sys.argv[3]), indent=2, ensure_ascii=False)
    Path(sys.argv[4]).write_text(text + "\n", encoding="utf-8", newline="\n")
