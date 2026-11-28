// Guest addresses for the game version this build targets.
//
// Functions are aliases to recompiled symbols (Game_X -> sub_<addr>), used the
// same way as the D3D aliases in native/d3d_functions.h:
//   REX_EXTERN(MGR_IMP(Game_X));      // the recompiled original
//   extern "C" REX_FUNC(Game_X) {...}  // strong override
// Data addresses live in namespace mgr::game.
#pragma once

#include "mgr_game_version.h"

#if MGR_GAME_VERSION == MGR_GAME_V4
#include "mgr_game_addresses_v4.h"
#elif MGR_GAME_VERSION == MGR_GAME_TU4
#include "mgr_game_addresses_tu4.h"
#endif

namespace mgr::game {
// cOptionMenu field at a v4 offset, in this build's layout (UI nodes are unchanged).
inline constexpr uint32_t kOptionMenuShiftFrom = 840;  // +832 measured unchanged, +840 moved
constexpr uint32_t OptionMenuField(uint32_t v4_offset) {
  return v4_offset >= kOptionMenuShiftFrom ? v4_offset + kOptionMenuFieldShift : v4_offset;
}
}  // namespace mgr::game
