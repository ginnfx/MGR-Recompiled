# Contributing

PRs and bug reports are welcome, testing on Macs other than mine helps the most
Never commit or upload game files, ISOs or saves

## Building

Same steps as "Build from source" in the [README](README.md)
The ReXGlue nightly `nightly-20261002-bd833a2a` was removed from their releases page, open an issue if you need it
`private/`, `vendor/`, `generated/` and the build folders are gitignored

On an 8 GB Mac run one build or one game at a time, two at once runs out of memory
Builds use `-j4` for the same reason

## Test runs

To run the game from a script without it taking focus

```sh
SDL_MAC_BACKGROUND_APP=1 MGR_TEST_HIDDEN=1 MGR_TEST_SCRIPT=nav.txt MGR_CAPTURE_DIR=caps scripts/run.sh
```

The script format is at the top of `src/mgr_test_script.cpp`
`<frame> capture <name>` saves a screenshot to `MGR_CAPTURE_DIR`
For performance trust the fps on the HUD

## Tests

```sh
cmake --build build --target mgr_tests && ctest --test-dir build
python3 -m pytest tools/mods/tests
tests/package_version_test.sh
```

Tests that need game data skip when it's missing
`MGR_GAME_MEDIA` points the converter tests at a `media/` folder
CI runs the last two and clang-format

## Where things are

`src/` the app: setup, options menus, DLC, title update, mods, updater
`src/native/` the Metal renderer and its D3D hooks
`gpu/`, `runtime/` ReXGlue's GPU plugin and runtime built from `vendor/` with our fixes
`patches/` changes on top of ReXGlue and the other vendored code
`tools/mods/` the PC mod and save converter
`scripts/` build, run and packaging
`tests/` C++ checks that don't need the game

## PRs

Keep them small, one change each, branched from `main`
Commit titles like `feat: ...`, `fix: ...`, `docs: ...`
Say what you tested and on which Mac

Format only the lines you touch (`git clang-format`), not whole files
