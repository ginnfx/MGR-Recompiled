#include "mgr_fov_math.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
  const double fov = 1.0;
  assert(MgrScaleFov(fov, 100) == fov);  // untouched at the default
  assert(MgrScaleFov(fov, 120) > fov);
  assert(MgrScaleFov(fov, 80) < fov);
  // The picture width at unit distance scales by exactly the percentage.
  const double wide = MgrScaleFov(fov, 150);
  assert(std::fabs(std::tan(wide * 0.5) / std::tan(fov * 0.5) - 1.5) < 1e-9);
  // Out-of-range settings are clamped, never inverted or degenerate.
  assert(MgrScaleFov(fov, 10000) == MgrScaleFov(fov, MGR_FOV_PERCENT_MAX));
  assert(MgrScaleFov(fov, -5) == MgrScaleFov(fov, MGR_FOV_PERCENT_MIN));
  assert(MgrScaleFov(3.0, 200) < 3.1);  // stays under pi
  std::puts("fov checks passed");
}
