Metal Gear Rising: Revengeance recompiled from the Xbox 360 version using [ReXGlue](https://github.com/rexglue/rexglue-sdk)
WIP, most of the game plays but don't expect good performance yet
No Win11 build planned since that one works fine on steam

No game files included, you need your own copy of the Xbox 360 game
Needs an Apple Silicon Mac on macOS 14 or newer

## Play

1. Download the `.dmg` from [releases](https://github.com/ginnfx/MGR-Recompiled/releases)
2. Drag the app to Applications
3. Open it and pick your disc image (`.iso`) or extracted game folder, the app copies it and checks it
4. Optional: add DLC and title update 4 (files or folders)

Supported disc: USA/Europe, title ID `4B4E080A`, media ID `6CC18291`, version 4
Jetstream Sam, Blade Wolf and the VR missions need title update 4
Add DLC later with **Add DLC or Title Update…** in the app menu
Hold Option while opening the app to go through setup again

A controller works best
On keyboard WASD moves and the arrow keys turn the camera
Mouse camera and cheats are in the game's Options menu

Saves, settings and logs: `~/Library/Application Support/MGR-Recompiled/`

## Bugs

[Report a bug here](https://github.com/ginnfx/MGR-Recompiled/issues/new?template=bug.yml), you need a free GitHub account
The form says where to find everything it asks for
**Report a Bug…** in the app menu opens the same form and your logs folder
A damaged DLC package won't install, add a clean copy instead

## Mods

1 folder per mod in `~/Library/Application Support/MGR-Recompiled/mods/`
Same paths as inside the game archives (`pl/pl1010.dat`, `ui/ui_title_us.dtt`)
Turn mods on or off in Options > MODS
Open the folder with **Reveal Mods Folder** in the app menu

Convert PC mods first with **Convert PC Mod…** in the app menu
The first time it downloads the mod tools (about 12 MB), your game, saves and settings stay as they are
Works on a mod folder, a `.zip`, a single `.dat`/`.dtt`, a TexMod `.tpf` pack or a PC `MGR.sav`
Not yet: physics (HKX), audio, movies, `.asi`/`.dll` mods
TexMod textures go in at the 360 size at most, the 360 game has no memory for bigger ones
Highly beta, do NOT expect this to work all the time

From a source checkout (needs Python 3, numpy only for mods, not saves)

```sh
python3 tools/mods/mgr_modconv.py "<PC mod folder or .zip>"
python3 tools/mods/mgr_modconv.py "/path/to/MGR.sav" "/path/to/MGR-360"
```

A converted save goes in `~/Library/Application Support/MGR-Recompiled/user/` (copy `B13EBABEBABEBABE` from `MGR-360`)
Back up your saves first

## Build from source

Needs this exact `default.xex` (SHA-256)
`907c8ebe94f085924f230d815ffa0b89c65ce60adfd00184b047276954ddf443`

### Needed

- Extracted game files in `private/game` (`default.xex` and `media/`)
- Xcode Command Line Tools
- CMake 3.25+, Ninja, Python 3, Git
- ReXGlue SDK `nightly-20261002-bd833a2a` in `tools/sdk/mac-arm64/`

### Setup

```sh
git clone https://github.com/ginnfx/MGR-Recompiled.git
cd MGR-Recompiled
git clone https://github.com/rexglue/rexglue-sdk.git vendor/rexglue-sdk
git -C vendor/rexglue-sdk checkout bd833a2
for p in xenos-gpu-mgr rexglue-macos-message-box rexglue-stfs-damaged-package rexglue-vfs-longest-mount rexglue-host-dir-order; do
  git -C vendor/rexglue-sdk apply "../../patches/$p.patch"
done
git -C vendor/rexglue-sdk submodule update --init --depth 1 thirdparty/cli11 thirdparty/imgui thirdparty/FFmpeg thirdparty/libmspack
git clone https://github.com/KhronosGroup/glslang.git vendor/glslang
git -C vendor/glslang checkout f4f1d8a
```

### Build and run

```sh
tools/sdk/mac-arm64/bin/rexglue codegen mgr_manifest.toml
scripts/build-optimized.sh
scripts/run.sh
```

Title update 4 build: run `scripts/codegen-tu4.sh`, then configure with `-DMGR_GAME_VARIANT=tu4`
Saves: `private/user`, logs: `private/logs`
`MGR_DEVELOPER_UI=1` opens the F2 settings window

### Package

```sh
scripts/package-macos.sh
```

Output goes to `dist/`
`MGR_VERSION` sets the version, `SIGN_IDENTITY` signs with a Developer ID

Want to help, read [CONTRIBUTING.md](CONTRIBUTING.md)

## License

GPL-3.0, see `LICENSE` and `THIRD_PARTY_NOTICES`
Not affiliated with Konami or PlatinumGames
