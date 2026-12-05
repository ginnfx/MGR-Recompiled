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
