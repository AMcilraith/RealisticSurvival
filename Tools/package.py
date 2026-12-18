#!/usr/bin/env python3
"""Build the Nexus/GitHub release zips listed in release.json.

Usage:
  python Tools/package.py [--out dist] [--sdf-dll path/to/main.dll]
  python Tools/package.py --changelog <key|all>   # print a changelog section

Each zip holds the mod's Packaged/<mod>/ tree with the game root (Subnautica2/) at the top.
Backups, parked recipes and packages that replace vanilla assets are never shipped.
"""
import argparse
import json
import re
import shutil
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SKIP_DIR = re.compile(r"^(\.bak-|_parked)")
SKIP_FILE = {".gitkeep", "Thumbs.db", "Desktop.ini"}
# These replaced vanilla CraftingRecipes / string tables / ItemTypes and break on UE 5.7.
VANILLA_PAK = re.compile(r"^(RealisticCraft_P|Descriptions_P|ExtraItems_P)\.(pak|ucas|utoc)$")


def load_config():
    return json.loads((ROOT / "release.json").read_text(encoding="utf-8"))


def changelog_section(heading):
    """Return the body under '## <heading> <version>' in CHANGELOG.md."""
    text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    parts = re.split(r"(?m)^## ", text)
    for part in parts[1:]:
        title, _, body = part.partition("\n")
        if re.fullmatch(re.escape(heading) + r"( \S+)?", title.strip()):
            return body.strip()
    raise SystemExit(f"CHANGELOG.md has no '## {heading}' section")


def build_zip(mod, out_dir, built_dlls):
    src = ROOT / mod["source"]
    if not (src / "Subnautica2").is_dir():
        raise SystemExit(f"{mod['key']}: {src} has no Subnautica2/ tree")
    zip_path = out_dir / mod["zip"]
    count = 0
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for path in sorted(src.rglob("*")):
            rel = path.relative_to(src)
            if any(SKIP_DIR.match(p) for p in rel.parts[:-1]) or not path.is_file():
                continue
            if path.name in SKIP_FILE or VANILLA_PAK.match(path.name):
                continue
            arc = rel.as_posix()
            if mod.get("dll") == arc and mod["key"] in built_dlls:
                zf.write(built_dlls[mod["key"]], arc)
            else:
                zf.write(path, arc)
            count += 1
    if mod.get("dll") and mod["dll"] not in zipfile.ZipFile(zip_path).namelist():
        raise SystemExit(f"{mod['zip']} is missing {mod['dll']}")
    print(f"{zip_path.name}: {count} files, {zip_path.stat().st_size} bytes")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="dist")
    ap.add_argument("--dll", action="append", default=[], metavar="KEY=PATH",
                    help="ship a freshly built DLL for mod KEY instead of the pinned one")
    ap.add_argument("--changelog", help="print the changelog for a mod key, or 'all'")
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    cfg = load_config()

    if args.changelog:
        if args.changelog == "all":
            print((ROOT / "CHANGELOG.md").read_text(encoding="utf-8"))
            return
        mod = next((m for m in cfg["mods"] if m["key"] == args.changelog), None)
        if not mod:
            raise SystemExit(f"unknown mod key {args.changelog}")
        print(changelog_section(mod["changelog_heading"]))
        return

    built_dlls = dict(item.split("=", 1) for item in args.dll)
    out_dir = ROOT / args.out
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)
    for mod in cfg["mods"]:
        changelog_section(mod["changelog_heading"])  # fail early if a section is missing
        build_zip(mod, out_dir, built_dlls)
    shutil.copy(ROOT / "CHANGELOG.md", out_dir / "CHANGELOG.md")


if __name__ == "__main__":
    sys.exit(main())
