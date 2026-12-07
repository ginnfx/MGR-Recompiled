// Camera and HUD options (mgr_camera.cpp). Read by the render-thread hooks.
#pragma once

#include <cstdint>

// Field of view scale in percent (100 = the game's own).
int MgrFovPercent();

// The executor's pre-scan of a frame's ordering table: true when a menu layer
// is in it (pause, options, weapon wheel). Render thread only.
void MgrHudSetMenuOpen(bool open);

// True when this ordering-table render callback must not run (HUD hidden). The HUD sprite
// callbacks sit at the highest priorities of layer 1, plus the fuel cell lightning at
// priority 98; nothing is hidden while a menu is open (census 2026-12-07). vtable is the
// first word of the generic 2D callback's object, 0 for other callbacks.
bool MgrHudCallbackHidden(uint32_t layer, uint32_t priority, uint32_t callback, uint32_t vtable);

// True while any callback may be hidden (selects the executor's slow path).
bool MgrHudHideActive();
