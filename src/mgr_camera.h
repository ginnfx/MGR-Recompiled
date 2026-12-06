// Camera and HUD options (mgr_camera.cpp). Read by the render-thread hooks.
#pragma once

#include <cstdint>

// Field of view scale in percent (100 = the game's own).
int MgrFovPercent();

// True when this ordering-table render callback must not run (HUD hidden). The HUD sprite
// callbacks sit at the highest priorities of layer 1 (measured in gameplay, 2026-12-07).
bool MgrHudCallbackHidden(uint32_t layer, uint32_t priority);

// True while any callback may be hidden (selects the executor's slow path).
bool MgrHudHideActive();
