// Scaled extents: a guest span checked against a scaled target must use the
// same rounding the target was made with. MetalFX balanced at scale 1.5 makes
// the 1280x720 scene 1129x635 (1280 * 1.5 / 1.7 = 1129.4), and a full-screen
// resolve of it must fit.
#include "native/gpu/scaled_extent.h"

#include <cassert>
#include <iostream>

using namespace mgrn::gpu;

int main() {
  constexpr f32 kBalanced15 = 1.5f / 1.7f;
  constexpr f32 kQuality1 = 1.0f / 1.5f;

  // Same rounding as the targets.
  assert(ScaledExtent(1280, kBalanced15) == 1129);
  assert(ScaledExtent(720, kBalanced15) == 635);
  assert(ScaledExtent(1280, 1.5f) == 1920);
  assert(ScaledExtent(0, 2.0f) == 1);

  // A full-screen span fits its own target at any scale.
  for (f32 scale : {kBalanced15, kQuality1, 0.5f, 0.75f, 1.0f, 1.5f, 3.0f}) {
    const u32 width = ScaledExtent(1280, scale), height = ScaledExtent(720, scale);
    assert(GuestSpanFits(1280, scale, width));
    assert(GuestSpanFits(720, scale, height));
    assert(GuestSpanMatches(1280, scale, width));
    assert(GuestExtentOf(width, scale) == 1280);
    assert(GuestExtentOf(height, scale) == 720);
  }

  // A span past the target still does not fit.
  assert(!GuestSpanFits(1281, 1.0f, 1280));
  assert(!GuestSpanFits(1290, kBalanced15, 1129));
  assert(!GuestSpanMatches(1152, kBalanced15, 1129));

  std::cout << "scaled_extent: all checks passed\n";
  return 0;
}
