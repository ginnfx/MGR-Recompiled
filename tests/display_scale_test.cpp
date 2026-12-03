// Checks for mgr_display_scale (src/mgr_display_scale.h).
#include "mgr_display_scale.h"

#include <cassert>
#include <cstdio>

using namespace mgr_display_scale;

int main() {
  // Steps of 1/8, rounded down, inside 1..3.
  assert(Snap(2.7) == 2.625 && Snap(1.5) == 1.5 && Snap(0.5) == 1.0 && Snap(9.0) == 3.0);

  // MacBook panels: letterboxed 16:9 image height, then stepped down.
  assert(MatchDisplay(3456, 2234, true) == 2.625);  // 16" (image 3456x1944 -> 2.7)
  assert(MatchDisplay(3024, 1964, true) == 2.25);   // 14" (image 3024x1701 -> 2.36)
  assert(MatchDisplay(2560, 1664, true) == 2.0);    // 13" Air (image 2560x1440)
  assert(MatchDisplay(2560, 1600, true) == 2.0);
  assert(MatchDisplay(1920, 1080, true) == 1.5);
  assert(MatchDisplay(5120, 2880, true) == 3.0);    // 5K caps at 3
  // Stretched output uses the whole height; an unknown size falls back to 1.
  assert(MatchDisplay(3456, 2234, false) == 3.0);
  assert(MatchDisplay(0, 0, true) == 1.0);

  // Saved forms.
  assert(Canonical("1.500000") == "1.5" && Canonical("2.625") == "2.625" && Canonical("3") == "3");
  assert(Canonical("display") == "display");
  assert(Canonical("2.7").empty() && Canonical("4").empty() && Canonical("0.5").empty() &&
         Canonical("abc").empty() && Canonical("").empty());

  // Xenos keeps its four scales.
  assert(XenosScale("2.625") == "2" && XenosScale("1.5") == "1.5" && XenosScale("display") == "1");
  assert(XenosScale("3") == "3" && XenosScale("1.25") == "1");

  assert(SizeLabel(2.625) == "3360X1890" && SizeLabel(1) == "1280X720");
  std::puts("display_scale: ok");
  return 0;
}
