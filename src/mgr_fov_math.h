// Field of view at a chosen scale in percent (unit tested).
#pragma once

#include <algorithm>
#include <cmath>

constexpr int MGR_FOV_PERCENT_MIN = 50;
constexpr int MGR_FOV_PERCENT_MAX = 200;

// `fov` is the vertical angle in radians. The scale applies to the width the
// camera sees at a fixed distance (tan of the half angle), so 200 sees twice
// as much and the picture never inverts. 100 returns the angle untouched.
inline double MgrScaleFov(double fov, int percent) {
  constexpr double kMaxFov = 3.0;  // under pi
  if (percent == 100) return fov;
  const double scale = std::clamp(percent, MGR_FOV_PERCENT_MIN, MGR_FOV_PERCENT_MAX) / 100.0;
  return std::min(2.0 * std::atan(std::tan(fov * 0.5) * scale), kMaxFov);
}
