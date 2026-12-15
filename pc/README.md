# MGR PC

Metal Gear Rising: Revengeance recompiled from the Steam version using [Recomp-Framework](https://github.com/NightSightProductions/Recomp-Framework)
WIP, plays to the VR missions, not in the app yet

No game files included, you need your own Steam copy

## Build

Needs Xcode Command Line Tools, Python 3, Git
Xcode's Metal compiler is optional, without it shaders compile while the game runs

```sh
pc/scripts/build.sh "/path/to/METAL GEAR RISING REVENGEANCE"
```

Without a path it looks in your Steam libraries
Needs this exact exe (SHA-256)
`7174741f46ab4c222304b0f1b9291a2281d53368016347e65d2ea404ff07ad34`

The app ends up in `pc/build/`
Saves are shared with the Windows version (and Steam Cloud) when Steam has a Steam Play folder for it, like with NotProton
Otherwise they go in `~/Library/Application Support/mgr-pc-recomp/MGR/`
The save is backed up at each launch in `save-backups/` there, the last 10 are kept

## Mods

Put each mod in its own folder in `~/Library/Application Support/mgr-pc-recomp/mods`, with the same paths as in `GameData`
(`mods/my-bgm/sound/bgm/BGM.bnk`)
- Works for files inside the CPK archives (models, textures, `pl/`, `ui/`, ...) and for sound, movies and shaders
- A CPK with modded files is cloned (no extra disk space) into `mods/.merged`, so the game folder and the mods folder
  must be on the same disk
- Mods with `.asi` or `.dll` files can't load: they are Windows code
- A mod listed in `mods/.disabled` (comma separated) is skipped. When two mods have the same file the first by name wins
- `MGRPC_NO_MODS=1` turns mods off, `MGRPC_MODS_LOG=1` logs every GameData file the game asks for

## Layout

`framework/` Recomp-Framework (submodule), `patches/` our changes to it
`src/` game settings and our own code
`native.txt`, `patches.txt` game functions and instructions replaced with C
`tools/extract_shaders.py` pulls the shaders out of `GameData` for `make game-shaders`
`scripts/hidden-run.sh` timed test run without taking focus
