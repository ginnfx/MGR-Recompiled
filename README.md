Metal Gear Rising: Revengeance recompiled from the Xbox 360 version using [ReXGlue](https://github.com/rexglue/rexglue-sdk)
WIP, don't expect good performance . No Win11 build planned since that one works fine on steam

No game files are included. You need your own legally obtained copy of the Xbox 360 game


## Play



1. Download `MGR-Recompiled-<version>-macos-arm64.dmg` from the [releases page](https://github.com/ginnfx/MGR-Recompiled/releases)
2. Open it and drag to Applications
3. Choose your copy,
4. Optional: add your DLC and title update 4 on the next page. Pick the package files or just the folders that hold them (a DLC folder or a console dump); the app finds the packages, skips avatar items and tells you about anything it can't use

Only the Xbox 360 USA/Europe disc is supported: title ID `4B4E080A`, media ID `6CC18291`, version 4. The app tells you if your copy is a different version

Title update 4 (0.0.4.4) is needed for Jetstream Sam, Blade Wolf and the VR Mission Expansion. The app ships builds for both versions and starts the right one by itself. To add DLC or the title update later, use **Add DLC or Title Update…** in the app menu

Everything the app writes lives in `~/Library/Application Support/MGR-Recompiled/`

## Mods

Put each mod in its own folder in `~/Library/Application Support/MGR-Recompiled/mods/`, laid out like the game's archives (`ui/ui_title_us.dtt`, `pl/pl1010.dat`; a top `GameData/` folder is fine). Mods load in folder-name order and later ones win. **Mods…** in the app menu turns them on or off

PC mods have to be converted first (needs Python 3 with numpy and the game installed):

```bash
python3 tools/mods/mgr_modconv.py "<PC mod folder>" ~/Library/Application\ Support/MGR-Recompiled/mods/<name>
```

It converts DAT/DTT archives, textures (DXT1/3/5 and 32-bit), models (WMB), animations (MOT) and SOP files. With the PC version installed through Steam it can tell which files a mod changed, and it uses the Xbox 360 originals for the rest. Physics (HKX), audio, movies, effects and other formats, and `.asi`/`.dll` code mods are not converted yet: they are listed in `modconv-report.json`, and the Mods page shows them

## Build from source

Built against one exact `default.xex`, SHA-256:
`907c8ebe94f085924f230d815ffa0b89c65ce60adfd00184b047276954ddf443`
Other regions or updated builds won't match the hardcoded addresses

### needed

- Your own extracted Xbox 360 copy of the game (the build above)
- Xcode Command Line Tools (the scripts use Apple clang at `/usr/bin/clang`, C++23)
- CMake 3.25 or newer
- Ninja
- Python 3
- Git
- ReXGlue SDK build `nightly-20261002-bd833a2a`
- The patched ReXGlue source tree and glslang headers

SDL3, Vulkan and the other runtime libraries come from the SDK

### Setup

Clone repo

```sh
git clone https://github.com/ginnfx/MGR-Recompiled.git
cd MGR-Recompiled
```

Put your extracted game files in `private/game`

```text
private/game/
├── default.xex
└── media/
```

Download the SDK from the [ReXGlue release page](https://github.com/rexglue/rexglue-sdk/releases/tag/nightly-20261002-bd833a2a) and extract it under `tools/sdk`

The build expects these paths

```text
tools/sdk/mac-arm64/
vendor/rexglue-sdk/
vendor/glslang/
```

Set up the vendor sources and apply the MGR patches

```sh
git clone https://github.com/rexglue/rexglue-sdk.git vendor/rexglue-sdk
git -C vendor/rexglue-sdk checkout bd833a2
git -C vendor/rexglue-sdk apply ../../patches/xenos-gpu-mgr.patch
git -C vendor/rexglue-sdk apply ../../patches/rexglue-macos-message-box.patch
git -C vendor/rexglue-sdk apply ../../patches/rexglue-stfs-damaged-package.patch
git -C vendor/rexglue-sdk apply ../../patches/rexglue-vfs-longest-mount.patch
git -C vendor/rexglue-sdk apply ../../patches/rexglue-host-dir-order.patch
git -C vendor/rexglue-sdk submodule update --init --depth 1 thirdparty/cli11 thirdparty/imgui thirdparty/FFmpeg thirdparty/libmspack
git clone https://github.com/KhronosGroup/glslang.git vendor/glslang
git -C vendor/glslang checkout f4f1d8a
```

`scripts/build-optimized.sh` (below) builds the patched runtime and GPU plugin
`patches/rexglue-pr382-fp-traps.patch` is an upstream proposal and isn't part of the tested build
`patches/xenosrecomp-mgr.patch` is only needed for the shader tools that make `private/mgr_native_shaders.xrnb`. Without that file the Xenos renderer falls back to Xenia's shaders

### Build and run

Once the SDK and vendor sources are set up

```sh
tools/sdk/mac-arm64/bin/rexglue codegen mgr_manifest.toml
scripts/build-optimized.sh
scripts/run.sh
```

Saves go in `private/user`
Logs go in `private/logs`

The title update 4 build needs `private/game-tu4/` (the disc's `default.xex` plus `default.xexp` from title update 4) and its own build folder:

```sh
scripts/codegen-tu4.sh
cmake -S . -B build-tu4 -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH=$PWD/tools/sdk/mac-arm64 -DMGR_GAME_VARIANT=tu4
ninja -C build-tu4 mgr
```
`MGR_DEVELOPER_UI=1` enables the F2 developer settings window

### Package a release

```sh
scripts/package-macos.sh
```

To try the first-run setup from a dev build, run `build/mgr` (not `scripts/run.sh`, which passes the game folder) with `MGR_SETUP_DATA_ROOT` set to an empty folder: it uses the app's data layout there. `MGR_SETUP_ADD_CONTENT=1` opens the DLC page of an existing install, `MGR_SETUP_PICK_DLC=<path>[:<path>]` stands in for the file picker and `MGR_SETUP_AUTO_CONFIRM=1` takes the default buttons, so the whole flow runs without input

This builds `build-release/` and `build-release-tu4/` (needs `generated/tu4`, see above) for macOS 14 and writes `MGR Recompiled.app`, the `.dmg` and its SHA-256 to `dist/`, with debug symbols in `dist/symbols-<version>/`. Set `MGR_VERSION` for the version number, `SIGN_IDENTITY` to sign with a Developer ID instead of ad-hoc, and `MGR_SETUP_BACKGROUND` for the setup screen art (`private/setup_background.jpg` by default; it isn't in git, and packaging stops without it)

If the supported disc's files ever change, regenerate the install manifest:

```sh
python3 tools/release/hash_game_files.py private/game src/mgr_game_manifest.inc
```

## License

MGR Recompiled is licensed under the GNU General Public License v3.0, see `LICENSE`
Third-party licenses are listed in `THIRD_PARTY_NOTICES`
Not affiliated with Konami or PlatinumGames.
