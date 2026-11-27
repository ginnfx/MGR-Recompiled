// Guest addresses of the title update 4 executable (xex 0.0.4.4). Include
// mgr_game_addresses.h, not this file. Functions map from the v4 names via
// private/tu/v4_to_tu4.json (funcmatch.py) or a mapped-neighbour offset with a
// masked 24-word compare. A commented-out name is not mapped yet: code that
// hooks it is compiled out with #ifdef.
#pragma once

#include <cstdint>

#define Game_LogoSequenceUpdate sub_82BFCB68  // v4 82BC9920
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
// #define Game_IsChapterCleared  // v4 82C35600: unmapped, hooks compiled out; candidate 82C69C30? (2/24, not a function start)
#define Game_OptionsMenuInit sub_82C96880  // v4 82C5CC00
// #define Game_OptionsMenuUpdate  // v4 82C71448: unmapped, hooks compiled out; candidate 82CAE518 (7/24, code changed)
// #define Game_OptionsMenuRelease  // v4 82C40A88: unmapped, hooks compiled out; candidate 82C77DD0 (19/24, code changed)
#define Game_UiPlayAnimation sub_8295CC70  // v4 82936CF0
#define Game_UiSetNodeY sub_82965648  // v4 8293F530, neighbour anchor 24/24
#define Game_OptionGroupSelectRow sub_82C78118  // v4 82C40DD8
#define Game_OptionGroupSetActive sub_82C78248  // v4 82C40F08
#define Game_OptionGroupExit sub_82C77A70  // v4 82C40728
#define Game_PlayMenuSound sub_828A3B38  // v4 82886A90
#define Game_OptionsDescriptionUpdate sub_82C7E090  // v4 82C46620
// #define Game_OptionsRowHelpText  // v4 82C4C6A0: unmapped, hooks compiled out; no candidate (code changed)
// #define Game_SaveDataRequest  // v4 82C39DD8: unmapped, hooks compiled out; candidate 82C6FE10 (12/24, code changed)

namespace mgr::game {

// Loaded image range (generated/tu4/mgr_pch.h: REX_IMAGE_SIZE 0x1E00000).
inline constexpr uint32_t kImageBase = 0x82000000;
inline constexpr uint32_t kImageEnd = 0x83E00000;

// TODO(tu4-dlc-mods): remaining data addresses (B3); see mgr_game_addresses_v4.h.

}  // namespace mgr::game
