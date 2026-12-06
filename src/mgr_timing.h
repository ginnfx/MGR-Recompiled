#pragma once

#include <cstdint>

enum class MgrTimingMode : uint8_t {
  kOriginal,  // guest timing untouched (60 Hz)
  kCapped,    // fractional frame scale, host cap (30, 120 or the display's rate)
  kUnlocked,  // fractional frame scale, no host cap
};

// No-op in original mode. The legacy MGR_EXPERIMENTAL_FPS=120 environment
// selects the initial mode; live settings can subsequently change it.
void MgrTimingOnPresent(const uint8_t* base);
// May change at any time; the hooks read it every frame. refresh_hz is the
// guest vblank rate the mode runs at (written to the graphics device); cap_hz
// is the host frame cap of kCapped (refresh_hz when 0).
void MgrTimingSetMode(MgrTimingMode mode, uint32_t refresh_hz, uint32_t cap_hz = 0);

// Frames per second the host aims to show: the cap of a capped mode, 60 in the
// original mode, 0 when unlocked. Any thread.
uint32_t MgrTimingPresentHz();
