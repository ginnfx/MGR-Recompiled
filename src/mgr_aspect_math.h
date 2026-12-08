// 16:10 support: which aspect the 3D picture is composed for, and the field of
// view that keeps the 16:9 picture's width and adds to its height.
#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

namespace mgr_aspect {

inline constexpr double kGame = 16.0 / 9.0;  // the aspect the game is made for
inline constexpr double kWide = 16.0 / 10.0;
// Displays in this range count as 16:10 for AUTOMATIC: 2560x1600, and the
// 2560x1664 (1.54) MacBook Air panel used as a whole.
inline constexpr double kWideMin = 1.50, kWideMax = 1.65;

// `setting` is mgr_aspect_ratio: "16:9", "16:10" or "auto" (from the display's
// pixel size, 16:9 while it is unknown).
inline double Target(std::string_view setting, uint32_t width, uint32_t height) {
  if (setting == "16:10") return kWide;
  if (setting != "auto" || width == 0 || height == 0) return kGame;
  const double shape = double(width) / double(height);
  return shape >= kWideMin && shape <= kWideMax ? kWide : kGame;
}

// Vertical field of view (radians) that shows at `aspect` the same width that
// `fov` shows at 16:9.
inline double WidenFov(double fov, double aspect) {
  return 2.0 * std::atan(std::tan(fov * 0.5) * kGame / aspect);
}

// The menu camera (v4 sub_82989AA0: fov 0.95, near 0, far 100) is the
// only one with a near plane under 0.01 (scene cameras use 0.1). Its layout is 2D and is
// stretched with the rest of the 2D layer; widening it squeezed menu rows away from flat
// sprites such as the Options selection band.
inline constexpr double kMenuNearMax = 0.01;
inline bool IsMenuCamera(double near_plane) { return near_plane < kMenuNearMax; }

// True when the game asked for its own 16:9 picture (not a shadow map or a
// square render to texture).
inline bool IsGameAspect(double aspect) { return std::fabs(aspect - kGame) < 0.01; }

}  // namespace mgr_aspect
