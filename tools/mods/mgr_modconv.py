#!/usr/bin/env python3
"""Convert a PC mod (loose GameData files) into a MGR-Recompiled mod folder.

usage: mgr_modconv.py <pc_mod_dir> <out_mod_dir> [--game-media DIR] [--pc-game DIR]

--game-media  folder with the 360 data000.cpk/data001.cpk (default: the installed game)
--pc-game     PC GameData folder (default: the Steam install, when present). Used to tell which
              files a mod changed; unchanged files reuse the 360 originals.
Converts DAT/DTT archives, WTA/WTP/WTB textures, WMB models, MOT animations and SOP files.
Writes the converted files plus modconv-report.json (one typed status per file) into out_mod_dir.
Nothing is copied through unconverted: anything that cannot be converted is listed with a reason.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from modconv import cpk, dat  # noqa: E402
from modconv.convert import Converter, Result, SAME_FORMAT_EXTS, UNSUPPORTED_KINDS  # noqa: E402

DATA_ROOT = os.path.expanduser("~/Library/Application Support/MGR-Recompiled")
DEFAULT_MEDIA = os.path.join(DATA_ROOT, "game", "media")
DEFAULT_PC = os.path.expanduser("~/Library/Application Support/Steam/steamapps/common/"
                                "METAL GEAR RISING REVENGEANCE/GameData")
CPK_NAMES = ("data000.cpk", "data001.cpk")
PC_CPK_NAMES = CPK_NAMES + ("data002.cpk", "data003.cpk", "data004.cpk", "data005.cpk", "data006.cpk")
CODE_EXTS = {"asi", "dll", "exe"}
REPORT_NAME = "modconv-report.json"
PROBLEMS_NAME = "modconv-problems.txt"  # one reason per line, read by the app's Mods page
FAILED = ("unsupported", "unknown_format", "partial")
SKIP_NAMES = {".ds_store", "thumbs.db", "desktop.ini"}


def mod_files(root):
    """{cpk-style path: absolute path}; a top-level GameData/ folder is stripped."""
    out = {}
    for folder, _, files in os.walk(root):
        for name in files:
            if name.lower() in SKIP_NAMES:
                continue
            full = os.path.join(folder, name)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            if rel.lower().startswith("gamedata/"):
                rel = rel[len("gamedata/"):]
            out[rel] = full
    return out


def classify(rel, data):
    ext = rel.rsplit(".", 1)[-1].lower() if "." in rel else ""
    if ext in CODE_EXTS:
        return Result(rel, "unsupported", "code_mod",
                      f"{rel}: x86 code mods cannot run here; the change needs a port to the app")
    if ext in UNSUPPORTED_KINDS:
        kind, reason = UNSUPPORTED_KINDS[ext]
        return Result(rel, "unsupported", kind, f"{rel}: {reason}")
    if ext in SAME_FORMAT_EXTS:
        return Result(rel, "converted", reason="same format on both platforms")
    if rel.lower().endswith((".ini", ".txt", ".md", ".png", ".jpg")):
        return Result(rel, "skipped", reason="readme or preview, not game data")
    return Result(rel, "unknown_format", reason=f"{rel}: unknown file type, not converted")


def convert(pc_mod_dir, out_dir, media_dir, pc_dir):
    x360 = cpk.CpkSet([os.path.join(media_dir, n) for n in CPK_NAMES])
    if not x360.archives:
        raise SystemExit(f"no 360 game data in {media_dir} (pass --game-media)")
    pc = cpk.CpkSet([os.path.join(pc_dir, n) for n in PC_CPK_NAMES]) if pc_dir else None
    if pc is not None and not pc.archives:
        pc = None
    files = mod_files(pc_mod_dir)
    archives, results, outputs = {}, [], {}
    for rel, full in sorted(files.items()):
        with open(full, "rb") as f:
            data = f.read()
        if dat.is_dat(data):
            archives[rel] = data
            continue
        result = classify(rel, data)
        results.append(result)
        if result.status == "converted":
            outputs[rel] = data
    converted, archive_results = Converter(x360, pc).convert_archives(archives)
    outputs.update(converted)
    results.extend(archive_results)
    for rel, data in outputs.items():
        dest = os.path.join(out_dir, rel)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(data)
    report = {"source": os.path.basename(os.path.normpath(pc_mod_dir)),
              "pc_vanilla": pc is not None,
              "files": [r.to_json() for r in sorted(results, key=lambda r: r.path)]}
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, REPORT_NAME), "w") as f:
        json.dump(report, f, indent=1)
    with open(os.path.join(out_dir, PROBLEMS_NAME), "w") as f:
        f.writelines(line + "\n" for line in problem_lines(report))
    return report


def problem_lines(report):
    lines = []
    for item in report["files"]:
        children = [c for c in item.get("children", []) if c["status"] == "unsupported"]
        if item["status"] in FAILED and not children:
            lines.append(item.get("reason") or f"{item['path']}: {item['status']}")
        lines.extend(c["reason"] for c in children)
    return lines


def summarize(report):
    lines = []
    for item in report["files"]:
        line = f"{item['status']:16s} {item['path']}"
        if item.get("reason"):
            line += f"  ({item['reason']})"
        lines.append(line)
        for child in item.get("children", []):
            if child["status"] in ("unsupported", "converted") and child.get("reason") != "same format on both platforms":
                lines.append(f"    {child['status']:12s} {child['path']}  {child.get('reason', '')}".rstrip())
    return "\n".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("pc_mod_dir")
    parser.add_argument("out_mod_dir")
    parser.add_argument("--game-media", default=DEFAULT_MEDIA)
    parser.add_argument("--pc-game", default=DEFAULT_PC if os.path.isdir(DEFAULT_PC) else None)
    args = parser.parse_args(argv)
    report = convert(args.pc_mod_dir, args.out_mod_dir, args.game_media, args.pc_game)
    print(summarize(report))
    failed = [f for f in report["files"] if f["status"] in FAILED]
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
