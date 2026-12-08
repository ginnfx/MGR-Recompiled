// Guest addresses of the title update 4 executable (xex 0.0.4.4). Include
// mgr_game_addresses.h, not this file. Functions map from the v4 names via
// private/tu/v4_to_tu4.json (funcmatch.py) or a mapped-neighbour offset with a
// masked 24-word compare. Every name of the v4 table is mapped here.
#pragma once

#include <cstdint>

#define Game_LogoSequenceUpdate sub_82BFCB68  // v4 82BC9920
#define Game_PlayerAddDamage sub_82A61AC0     // v4 82A326A8: same shape, flag at +14712
#define Game_PerspectiveFov sub_828E0CB8      // v4 828C2E58
#define Game_FrustumFov sub_83267D80          // v4 82EFC228
#define Game_BehaviorAddDamage sub_82BBD078   // v4 82B90130: same instructions
#define Game_PlayerUseFuel sub_82A617F0       // v4 82A323D8: same fuel-cell loop
#define Game_ItemUse sub_82CD9CC8             // v4 82C99F38: same instructions
#define Game_CreditsUpdate sub_829DD108       // v4 829B3060: calls the credit_us loader sub_8297F3C8
#define Game_DrawFilterPass sub_8286F148  // v4 82852138
#define Game_FramePacer sub_828C0658  // v4 828A35B0
#define Game_DevicePresent sub_826CFED0  // v4 826B3050
#define Game_FenceWait sub_826CEB08  // v4 826B1C88
#define Game_Memcpy sub_823137C0  // v4 822F67E0, neighbour anchor 24/24
#define Game_PackHalf sub_826E8E38  // v4 826CBFB8, neighbour anchor 24/24
#define Game_UnpackHalf sub_826E8E90  // v4 826CC010, neighbour anchor 24/24
#define Game_TransformNormal sub_826E8F60  // v4 826CC0E0, neighbour anchor 24/24
#define Game_Transpose sub_826E8FE0  // v4 826CC160
#define Game_OtExecute sub_827AED70  // v4 82791D88
#define Game_GlareLevel sub_82870E78  // v4 82853E68
#define Game_GlareComposite sub_82870418  // v4 82853408
#define Game_LodChooseLevel sub_82C2BC58  // v4 82BF8758, neighbour anchor 24/24
#define Game_IsChapterCleared sub_82C698F0  // v4 82C35600: same table lookup, reordered (between mapped neighbours)
#define Game_OptionsMenuInit sub_82C96880  // v4 82C5CC00
#define Game_OptionsMenuUpdate sub_82CAE518  // v4 82C71448: calls all 10 mapped callees; mnemonics 0.93 alike
#define Game_OptionsMenuRelease sub_82C77DD0  // v4 82C40A88: mnemonics 0.91 alike
#define Game_UiPlayAnimation sub_8295CC70  // v4 82936CF0
#define Game_UiSetNodeY sub_82965648  // v4 8293F530, neighbour anchor 24/24
#define Game_OptionGroupSelectRow sub_82C78118  // v4 82C40DD8
#define Game_OptionGroupSetActive sub_82C78248  // v4 82C40F08
#define Game_OptionGroupExit sub_82C77A70  // v4 82C40728
#define Game_OptionGroupDisableRow sub_82C78078  // v4 82C40D38: same body
#define Game_PlayMenuSound sub_828A3B38  // v4 82886A90
#define Game_OptionsDescriptionUpdate sub_82C7E090  // v4 82C46620
#define Game_OptionsRowHelpText sub_82C84A10  // v4 82C4C6A0: same 139 instructions
#define Game_OptionsControllerDiagram sub_82C84C70  // v4 82C4C900
#define Game_SaveDataRequest sub_82C6FE10  // v4 82C39DD8: called from the mapped callers; mnemonics 0.89 alike

// File lookups (mods). Same logic as v4, rearranged: loose-file registry first (sub_828D2A88), then
#define Game_UiTextDraw sub_829D7FC8  // v4 829AE0C8: slot 5 of the text vtable 0x821DC184 in both

// the mount table at 0x83CE1508, now 24 entries of 20 bytes (v4: 16).
#define Game_FileFindMount sub_828D33F0  // v4 828B4D70: name -> mount entry (kFileDefaultMount if loose)
#define Game_FileSize sub_828D3378       // v4 828B4C68: name -> size in bytes

namespace mgr::game {

// Loaded image range (generated/tu4/mgr_pch.h: REX_IMAGE_SIZE 0x1E00000).
inline constexpr uint32_t kImageBase = 0x82000000;
inline constexpr uint32_t kImageEnd = 0x83E00000;

// Data and return addresses mapped by tools/analysis/map_data_refs.py (the same
// lis/lo instruction pair decoded at the same offset of the mapped TU4 function;
// "xN" = N agreeing references), strings by content. Names as in the v4 table.
inline constexpr uint32_t kGatherShader = 0x83CEE23C;       // x11
inline constexpr uint32_t kGatherNoiseShader = 0x83CEE2D0;  // x6

inline constexpr uint32_t kTimingState = 0x83AF80E0;         // x39
inline constexpr uint32_t kTimingStartTicks = 0x83A75088;    // x1 (verify in parity runs)
inline constexpr uint32_t kTimingFrameCounter = 0x83A75098;  // x2 (verify in parity runs)
inline constexpr uint32_t kTimingFlags = 0x83A70040;         // x35

inline constexpr uint32_t kOtManager = 0x838CA7C8;  // x40
inline constexpr uint32_t kOtCallReturn = 0x827AEE20;
// Generic 2D render callback: r4 = object, tail-calls object->vtable[1].
// Every HUD element and menu sprite batch is drawn through it.
inline constexpr uint32_t kOtSpriteThunk = 0x827AB840;  // v4 8278E860, same 7 instructions
// HIDE HUD (mgr_camera.cpp), from the 2026-12-07 ordering-table census (v4 821CD468 / 821DBA94,
// matched by vtable slots): first word of the thunk object for the full-screen menu layer (present
// only while pause, options or another menu is open), and for the lightning around the fuel cell
// gauge (pulses on and off, drawn at priority 98).
inline constexpr uint32_t kOtMenuLayerClass = 0x821DD774;
inline constexpr uint32_t kOtHudGlowClass = 0x821EC60C;
inline constexpr uint32_t kGlareLevelReturns[] = {0x82873334, 0x828733D0, 0x82873464, 0x828734EC};
inline constexpr uint32_t kGlareCompositeReturns[] = {0x8287360C, 0x82873638, 0x82873664};

inline constexpr uint32_t kTextVtable = 0x821DC184;  // x3
// v4 0x83933450 is +8 of the UI resource block 0x83933448 (lis/addi in 18 functions),
// which maps to 0x83CCE518 (map_data_refs.py, x18).
inline constexpr uint32_t kSharedFontBank = 0x83CCE520;

// TU4 inserted 4 bytes into cOptionMenu before +840: aligned memory operands of the
// update (v4 82C71448 / TU4 82CAE518), release and help text functions give 840->844,
// 860->864, 920->924, 921->925, 956->960, 964->968; +24/+28 and OptionGroup fields stay.
inline constexpr uint32_t kOptionMenuFieldShift = 4;
inline constexpr uint32_t kMenuInput = 0x83AD4140;    // x6 (1 vote each for two others)
inline constexpr uint32_t kSoundMove = 0x8218D640;    // "core_se_sys_cursor"
inline constexpr uint32_t kSoundBack = 0x8218D62C;    // "core_se_sys_cancel"
inline constexpr uint32_t kSoundSelect = 0x8218D720;  // "core_se_sys_decide_s"

inline constexpr uint32_t kEngineDevicePointer = 0x83ACD818;  // x40
inline constexpr uint32_t kFileDefaultMount = 0x838D1678;     // x5

}  // namespace mgr::game
