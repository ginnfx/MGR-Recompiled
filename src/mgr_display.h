// The main screen: refresh rate (FRAME RATE's Match Display) and shape (ASPECT
// RATIO's Automatic).
#pragma once

#include <cstdint>

// Highest refresh rate of the main screen in Hz (120 on ProMotion), 60 when unknown.
uint32_t MgrDisplayRefreshHz();
// The rate FRAME RATE's Match Display caps at: the refresh rate, or a little under
// the highest rate on a variable refresh screen (ProMotion, Adaptive-Sync).
uint32_t MgrDisplayPacingHz();
// The main screen's current mode in pixels. False when unknown. Any thread.
bool MgrDisplayPixelSize(uint32_t& width, uint32_t& height);
// Logs one "[mgr-present] probe" line about how the game window shows frames: fullscreen
// or not, the screen and drawable sizes in pixels (and whether the drawable covers the
// screen), layer opacity, framebufferOnly, display sync, the system's own compositing
// status (0 = scanned out directly) and any layer above the game layer that paints.
// In fullscreen it clears backgrounds of the layers above it that would force
// compositing. `window` is the NSWindow and `layer` its CAMetalLayer. Any thread.
void MgrPresentProbe(void* window, void* layer, uint32_t swap_width, uint32_t swap_height,
                     bool framebuffer_only);
