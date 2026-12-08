// Guest addresses of the disc executable (xex 0.0.0.4). Include
// mgr_game_addresses.h, not this file. Comments in the users of these names
// cite v4 addresses as evidence; the TU4 table maps the same names.
#pragma once

#include <cstdint>

// --- Functions ----------------------------------------------------------------
// Boot and screen (mgr_qol.cpp).
#define Game_LogoSequenceUpdate sub_82BC9920  // r3 = logo sequence object
#define Game_PlayerAddDamage sub_82A326A8     // (player, damage): health at +0x860
#define Game_BehaviorAddDamage sub_82B90130   // (object, damage, keep alive): enemies
#define Game_PlayerUseFuel sub_82A323D8       // (player, f1 = amount): Blade Mode fuel cells
#define Game_ItemUse sub_82C99F38             // (item): count at +0x54
#define Game_CreditsUpdate sub_829B3060       // r3 = credits object (loads credit_us.bxm via sub_8295BC60)
#define Game_DrawFilterPass sub_82852138      // r3 = filter shader object

// Frame timing (mgr_timing.cpp).
#define Game_FramePacer sub_828A35B0
#define Game_DevicePresent sub_826B3050  // r3 = D3D device
#define Game_FenceWait sub_826B1C88      // r3 = wait state

// CRT and XDK math (mgr_native_memory.cpp, mgr_native_math.cpp, mgr_d3d_trace.cpp).
#define Game_Memcpy sub_822F67E0
#define Game_PackHalf sub_826CBFB8
#define Game_UnpackHalf sub_826CC010
#define Game_TransformNormal sub_826CC0E0
#define Game_Transpose sub_826CC160

// Post effects (mgr_postfx.cpp).
#define Game_OtExecute sub_82791D88       // ordering-table executor
#define Game_GlareLevel sub_82853E68      // downsample, blur, resolve
#define Game_GlareComposite sub_82853408  // Filter08 composite

// Model LOD (mgr_lod.cpp).
#define Game_LodChooseLevel sub_82BF8758

// File layer (mgr_mods.cpp): name -> mount entry, name -> size.
#define Game_FileFindMount sub_828B4D70
#define Game_FileSize sub_828B4C68

// Chapter menu (mgr_test_unlock.cpp).
#define Game_IsChapterCleared sub_82C35600  // (stage, category)

// Camera (mgr_aspect.cpp).
#define Game_PerspectiveFov sub_828C2E58  // (matrix, f1 = fov, f2 = aspect)
#define Game_FrustumFov sub_82EFC228      // (frustum, f1 = fov, r7 = width, r8 = height)

// Options menu (mgr_game_options.cpp, mgr_native_options.cpp).
#define Game_OptionsMenuInit sub_82C5CC00
#define Game_OptionsMenuUpdate sub_82C71448
#define Game_OptionsMenuRelease sub_82C40A88
#define Game_UiPlayAnimation sub_82936CF0           // (ui, node, state)
#define Game_UiSetNodeY sub_8293F530                // (owner, node, f1 = y)
#define Game_OptionGroupSelectRow sub_82C40DD8      // (group, row, selected)
#define Game_OptionGroupSetActive sub_82C40F08      // (group, active)
#define Game_OptionGroupExit sub_82C40728           // (menu, commit)
#define Game_OptionGroupDisableRow sub_82C40D38     // (group): greys Display row 0
#define Game_PlayMenuSound sub_82886A90             // shared-string argument
#define Game_OptionsDescriptionUpdate sub_82C46620  // (description object)
#define Game_OptionsRowHelpText sub_82C4C6A0        // (menu, row)
#define Game_OptionsControllerDiagram sub_82C4C900  // (menu, controller type)
#define Game_SaveDataRequest sub_82C39DD8           // (mode, flag)

// --- Data ---------------------------------------------------------------------
// UI text (mgr_subtitles.cpp): slot 5 of the text widget vtable kTextVtable.
#define Game_UiTextDraw sub_829AE0C8  // (widget, queue, r5 = 64-byte node transform)

namespace mgr::game {

// Loaded image range (dumped by MgrApp for analysis).
inline constexpr uint32_t kImageBase = 0x82000000;
inline constexpr uint32_t kImageEnd = 0x83A40000;

// Final gather filter shader objects (mgr_qol.cpp).
inline constexpr uint32_t kGatherShader = 0x8394BAEC;
inline constexpr uint32_t kGatherNoiseShader = 0x8394BB80;

// Frame timing globals (mgr_timing.cpp).
inline constexpr uint32_t kTimingState = 0x8375DC38;
inline constexpr uint32_t kTimingStartTicks = 0x836DAFE8;
inline constexpr uint32_t kTimingFrameCounter = 0x836DAFF4;
inline constexpr uint32_t kTimingFlags = 0x836D2910;

// Post effects (mgr_postfx.cpp): OT manager and return addresses (ctx.lr) of
// the calls inside the per-scene filter draw sub_828559D0.
inline constexpr uint32_t kOtManager = 0x8352D6A8;
inline constexpr uint32_t kOtCallReturn = 0x82791E38;
// Generic 2D render callback: r4 = object, tail-calls object->vtable[1].
// Every HUD element and menu sprite batch is drawn through it.
inline constexpr uint32_t kOtSpriteThunk = 0x8278E860;
// HIDE HUD (mgr_camera.cpp), from the 2026-12-07 ordering-table census (the glow
// class is the one whose draw, 827E16E8, has the same body as TU4 827FE668):
// first word of the thunk object for the full-screen menu layer (present only
// while pause, options or another menu is open), and for the lightning around
// the fuel cell gauge (pulses on and off, drawn at priority 98).
inline constexpr uint32_t kOtMenuLayerClass = 0x821CD468;
inline constexpr uint32_t kOtHudGlowClass = 0x8218D4D0;
inline constexpr uint32_t kGlareLevelReturns[] = {0x82856324, 0x828563C0, 0x82856454, 0x828564DC};
inline constexpr uint32_t kGlareCompositeReturns[] = {0x828565FC, 0x82856628, 0x82856654};

// UI text (mgr_options_text.cpp, mgr_options_dump.cpp).
inline constexpr uint32_t kTextVtable = 0x821CBF50;
inline constexpr uint32_t kSharedFontBank = 0x83933450;

// Options menu (mgr_native_options.cpp): input state and menu sound names.
inline constexpr uint32_t kMenuInput = 0x83739CD0;
// cOptionMenu fields from +840 up sit 4 bytes later in TU4 (see mgr_game_addresses.h).
inline constexpr uint32_t kOptionMenuFieldShift = 0;
inline constexpr uint32_t kSoundMove = 0x8218A538;
inline constexpr uint32_t kSoundBack = 0x8218A524;
inline constexpr uint32_t kSoundSelect = 0x8218A660;

// Binder-less mount entry: the file is read from Game:\media\<name> (mgr_mods.cpp).
inline constexpr uint32_t kFileDefaultMount = 0x83534158;

// D3D device pointer kept by the engine (native/d3d_functions.h).
inline constexpr uint32_t kEngineDevicePointer = 0x83733A08;

}  // namespace mgr::game
