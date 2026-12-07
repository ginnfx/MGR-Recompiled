#!/usr/bin/env python3
"""Convert a PC mod into a MGR-Recompiled mod folder.

usage: mgr_modconv.py <input> [out_dir] [--game-media DIR] [--pc-game DIR] [--json] [--force]
       mgr_modconv.py --self-test

input         a mod folder, a .zip, a single .dat/.dtt, a TexMod .tpf or a PC save
out_dir       where the converted mod or save import tree goes (default: the app's mods folder /
              input name for mods, MGR-360 beside a PC save)
--game-media  folder with the 360 data000.cpk/data001.cpk (default: the installed game; not needed
              for save conversion)
--pc-game     PC GameData folder (default: the Steam install, when present). Used to tell which
              files a mod changed; unchanged files reuse the 360 originals
--json        print the report as JSON instead of text
--force       convert into an out_dir that already holds files (refused otherwise)
Writes the converted files plus modconv-report.json into out_dir. Nothing is copied through
unconverted: anything that cannot be converted is listed with a reason. Exit code 1 when a
file was not converted, 2 when the input or game data cannot be read, 3 on an unexpected error.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from modconv.inputs import InputError  # noqa: E402
from modconv.run import run  # noqa: E402
from modconv.sources import DEFAULT_MEDIA, SourceError, default_pc_dir  # noqa: E402


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    parser.add_argument("input", nargs="?")
    parser.add_argument("out_dir", nargs="?")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--game-media", default=DEFAULT_MEDIA)
    parser.add_argument("--pc-game", default=default_pc_dir())
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args(argv)
    if args.self_test:
        from modconv import selftest
        problem = selftest.run()
        print(f"mgr_modconv: self-test {'passed' if problem is None else 'failed: ' + problem}")
        return 0 if problem is None else 3
    if not args.input:
        parser.error("the following arguments are required: input")
    try:
        report, out_dir = run(args.input, args.out_dir, args.game_media, args.pc_game, force=args.force)
    except (InputError, SourceError) as err:
        print(f"mgr_modconv: {err}", file=sys.stderr)
        return 2
    except Exception as err:  # not a file problem: say so instead of a traceback that looks like one
        print(f"mgr_modconv: unexpected {type(err).__name__}: {err}", file=sys.stderr)
        return 3
    if args.json:
        print(json.dumps({**report.to_json(), "out_dir": out_dir}, indent=1))
    else:
        print(report.summary())
        print(f"written to {out_dir}")
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
