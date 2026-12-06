// FOV scale and HUD hide for 4B4E080A / 0.0.0.4 and TU4. The FOV scale is applied inside the
// perspective hooks of mgr_aspect.cpp (main 16:9 view only, never shadow maps). The HUD hide
// skips ordering-table render callbacks of the HUD layers in the OT executor (mgr_postfx.cpp).
#include "mgr_camera.h"

#include <rex/cvar.h>

REXCVAR_DEFINE_INT32(mgr_fov_percent, 100, "MGR/Game",
                     "Field of view scale in percent of the game's own (50..200). Larger sees "
                     "more of the room; applies to the main view, including culling");
REXCVAR_DEFINE_BOOL(mgr_hide_hud, false, "MGR/Game",
                    "Hide the HUD (health, fuel, prompts) for screenshots");
REXCVAR_DEFINE_INT32(mgr_hud_ot_priority, 102, "MGR/Game",
                     "Ordering-table priority (0..127) from which mgr_hide_hud skips render callbacks");

int MgrFovPercent() { return REXCVAR_GET(mgr_fov_percent); }

bool MgrHudHideActive() { return REXCVAR_GET(mgr_hide_hud); }

bool MgrHudCallbackHidden(uint32_t, uint32_t priority) {
  return REXCVAR_GET(mgr_hide_hud) && int(priority) >= REXCVAR_GET(mgr_hud_ot_priority);
}
