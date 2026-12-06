// Gyro aim for Blade Mode: turning the controller moves a virtual right stick (unit tested).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

struct MgrGyroAim {
  float x = 0.0f;  // -1..1, right is positive
  float y = 0.0f;  // -1..1, up is positive
};

// rate_x / rate_y: turn rates in rad/s (right and up positive). The angle is
// the integral of the rate, held when the controller is still and cleared
// when `active` is false. `strength` is a percent, 0 = off.
inline MgrGyroAim MgrGyroStep(MgrGyroAim aim, float rate_x, float rate_y, float seconds,
                              bool active, int strength) {
  constexpr float kRadiansToStick = 0.6f;  // about 1.7 rad of turn from centre to edge
  if (!active || strength <= 0) return {};
  const float gain = kRadiansToStick * float(std::min(strength, 400)) / 100.0f;
  aim.x += rate_x * gain * seconds;
  aim.y += rate_y * gain * seconds;
  const float length = std::hypot(aim.x, aim.y);
  if (length > 1.0f) {
    aim.x /= length;
    aim.y /= length;
  }
  return aim;
}

// Gyros report a small constant rate at rest. `bias` follows the raw rate slowly while it is
// near zero, and the corrected rate inside a small deadzone reads as 0, so a resting
// controller never drifts the stick. Call on every sample, also outside Blade Mode.
struct MgrGyroBias {
  float x = 0.0f;
  float y = 0.0f;
};

inline float MgrGyroCorrectAxis(float raw, float& bias) {
  constexpr float kRestRate = 0.15f;  // rad/s: below this the pad counts as resting
  constexpr float kDeadzone = 0.03f;  // rad/s
  constexpr float kFollow = 0.02f;    // share of the error absorbed per sample
  if (std::fabs(raw - bias) < kRestRate) bias += (raw - bias) * kFollow;
  const float corrected = raw - bias;
  return std::fabs(corrected) < kDeadzone ? 0.0f : corrected;
}

inline int16_t MgrGyroAddAxis(int16_t stick, float virtual_axis) {
  const int sum = int(stick) + int(std::lround(virtual_axis * 32767.0f));
  return int16_t(std::clamp(sum, -32768, 32767));
}
