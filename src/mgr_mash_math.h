// Hold-to-mash accessibility helper (used by the XamInputGetState override, unit tested).
// A held face button is reported as a train of presses, so button-mashing prompts can be
// answered by holding the button. Works on the XINPUT_GAMEPAD button word of any game version.
#pragma once

#include <algorithm>
#include <cstdint>

constexpr uint16_t kMashButtonA = 0x1000;
constexpr uint16_t kMashButtonB = 0x2000;
constexpr uint16_t kMashButtonX = 0x4000;
constexpr uint16_t kMashButtonY = 0x8000;
constexpr uint16_t kMashDefaultMask = kMashButtonA | kMashButtonB;
// Half periods outside this range alias with the frame rate (a sample can stay in one half for
// ever).
constexpr int kMashMinHalfPeriodMs = 30;
constexpr int kMashMaxHalfPeriodMs = 200;

// `elapsed_ms` is a monotonic clock, `half_period_ms` the time the button stays down and then
// up (clamped to 30..200 ms; 0 or less means off). Returns `buttons` with the masked buttons
// released during the "up" half of each cycle. A button that is not held is never invented, so
// releasing the button stops the presses.
inline uint16_t MgrMashButtons(uint16_t buttons, uint16_t mask, int64_t elapsed_ms,
                               int half_period_ms) {
  if (half_period_ms <= 0 || elapsed_ms < 0 || (buttons & mask) == 0) return buttons;
  const int half = std::clamp(half_period_ms, kMashMinHalfPeriodMs, kMashMaxHalfPeriodMs);
  const bool is_down_half = ((elapsed_ms / half) % 2) == 0;
  return is_down_half ? buttons : uint16_t(buttons & ~mask);
}
