# MGR-PC on Recomp-Framework (framework/, target win32): a 32-bit Windows game recompiled to native arm64 macOS.
#   make gen           translate orig.exe -> gen/*.c
#   make -j8 build     build build/MGRPC
#   make package       build/MGRPC.app
#   make runtime       compile the framework's runtime and src/ without the game (a quick check)
#   make game-shaders  convert and compile every shader in GameData/shader*.dat (GAME_DATA=...) into
#                      build/shaders/shaders.metallib, so the first launch compiles nothing (rebuild afterwards)
FW        = framework
BUILD     = build
GAME_EXE  = orig.exe
APP_NAME  = MGRPC
APP_DISPLAY = MGR-PC
BUNDLE_ID = com.mgr-recompiled.pc
GAME_SRC  = src/game.c src/win32_extra.c src/d3dx9_43.c src/d3dx9_constant_table.c src/crt_natives.c src/saves.c src/test_unlock.c ../common/steam_library.c src/shader_seed.c src/mod_overlay.c src/mod_tree.c src/cpk_patch.c src/mods.c src/pace_trace.c src/frame_mode.c ../common/exe_check.c
NATIVE    = native.txt
PATCHES   = patches.txt
# dxvk: the game's Direct3D 9 calls run on DXVK, for getting the game going; none: the project renders natively
DISCOVER2 = 1
D3D9_BACKEND = metal
# the movies are CRI USM, decoded by the game itself: no WMV reader or FFmpeg
WMV = 0
# MGR's own shaders, prebuilt (make game-shaders): linked in and shipped with the app once they exist
GAME_DATA ?= $(HOME)/Library/Application Support/Steam/steamapps/common/METAL GEAR RISING REVENGEANCE/GameData
SHADER_BIN = $(BUILD)/shader_bin
ifneq ($(wildcard $(BUILD)/shaders/sm3_shaders.inc),)
GAME_SRC += src/metal_shaders.c
APP_RESOURCES += $(BUILD)/shaders/shaders.metallib
endif
include $(FW)/win32/win32.mk
# after the include: win32.mk sets CFLAGS only if it isn't set yet
CFLAGS += -I../common
ifneq ($(wildcard $(BUILD)/shaders/sm3_shaders.inc),)
CFLAGS += -I$(BUILD)/shaders
endif

game-shaders:
	python3 tools/extract_shaders.py "$(GAME_DATA)" $(SHADER_BIN)
	$(MAKE) shaders SHADER_SRC=$(SHADER_BIN)
	cp $(BUILD)/shaders/shaders.metallib $(BUILD)/shaders.metallib
.PHONY: game-shaders

build: boot
package: app
.PHONY: build package

# src/saves.c on its own, against a temporary folder tree
test-saves:
	@mkdir -p $(BUILD)
	$(CC) -Wall -Wextra -Itests/stub -Isrc tests/test_saves.c src/saves.c -o $(BUILD)/test_saves
	$(BUILD)/test_saves
.PHONY: test-saves

# src/shader_seed.c on its own, against a small archive built by the test
test-shader-seed:
	@mkdir -p $(BUILD)
	$(CC) -Wall -Wextra -Isrc tests/test_shader_seed.c src/shader_seed.c -o $(BUILD)/test_shader_seed
	$(BUILD)/test_shader_seed
.PHONY: test-shader-seed

# ../common (code shared with the 360 app), each file on its own
test-common:
	@mkdir -p $(BUILD)
	$(CC) -Wall -Wextra -I../common ../common/tests/test_steam_library.c ../common/steam_library.c -o $(BUILD)/test_steam_library
	$(BUILD)/test_steam_library
	$(CC) -Wall -Wextra -I../common ../common/tests/test_exe_check.c ../common/exe_check.c -o $(BUILD)/test_exe_check
	$(BUILD)/test_exe_check
.PHONY: test-common

# src/mod_overlay.c, src/mod_tree.c and src/cpk_patch.c on their own
test-mod-overlay:
	@mkdir -p $(BUILD)
	$(CC) -Wall -Wextra -Isrc tests/test_mod_overlay.c src/mod_overlay.c src/mod_tree.c src/cpk_patch.c -o $(BUILD)/test_mod_overlay
	$(BUILD)/test_mod_overlay
	$(CC) -Wall -Wextra -Isrc tests/test_cpk_patch.c src/cpk_patch.c src/mod_overlay.c -o $(BUILD)/test_cpk_patch
	$(BUILD)/test_cpk_patch
.PHONY: test-mod-overlay


