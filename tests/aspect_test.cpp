// Checks for mgr_aspect (src/mgr_aspect_math.h).
#include "mgr_aspect_math.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace mgr_aspect;

int main() {
  // Explicit settings ignore the screen.
  assert(Target("16:10", 1920, 1080) == kWide && Target("16:9", 2560, 1600) == kGame);
  // AUTOMATIC follows the display (2940x1912 is the Air's default mode).
  assert(Target("auto", 2560, 1600) == kWide && Target("auto", 2560, 1664) == kWide);
  assert(Target("auto", 2940, 1912) == kWide);
  assert(Target("auto", 1920, 1080) == kGame && Target("auto", 3440, 1440) == kGame);
  assert(Target("auto", 1024, 768) == kGame && Target("auto", 0, 0) == kGame);
  // Widening keeps the horizontal view.
  const double fov = 0.872665;
  const double wide = WidenFov(fov, kWide);
  assert(wide > fov);
  assert(std::fabs(std::tan(wide / 2) * kWide - std::tan(fov / 2) * kGame) < 1e-9);
  assert(std::fabs(WidenFov(fov, kGame) - fov) < 1e-9);
  assert(IsGameAspect(1280.0 / 720.0) && !IsGameAspect(1.0));
  // The menu camera (near 0) keeps its 16:9 projection; scene cameras are widened.
  assert(IsMenuCamera(0.0) && IsMenuCamera(0.0004) && !IsMenuCamera(0.1));
  std::puts("aspect: ok");
  return 0;
}
