#include "mgr_mash_math.h"

#include <cassert>
#include <cstdio>

int main() {
  constexpr int kHalf = 50;
  // A held masked button is down in the first half and released in the second, repeating.
  assert(MgrMashButtons(kMashButtonA, kMashDefaultMask, 0, kHalf) == kMashButtonA);
  assert(MgrMashButtons(kMashButtonA, kMashDefaultMask, kHalf - 1, kHalf) == kMashButtonA);
  assert(MgrMashButtons(kMashButtonA, kMashDefaultMask, kHalf, kHalf) == 0);
  assert(MgrMashButtons(kMashButtonA, kMashDefaultMask, 2 * kHalf, kHalf) == kMashButtonA);
  // Buttons outside the mask and other bits (d-pad 0x0001) pass through untouched.
  const uint16_t mixed = kMashButtonA | kMashButtonX | 0x0001;
  assert(MgrMashButtons(mixed, kMashDefaultMask, kHalf, kHalf) == (kMashButtonX | 0x0001));
  assert(MgrMashButtons(kMashButtonX, kMashDefaultMask, kHalf, kHalf) == kMashButtonX);
  // Nothing held: nothing is invented, in either half.
  assert(MgrMashButtons(0, kMashDefaultMask, 0, kHalf) == 0);
  assert(MgrMashButtons(0, kMashDefaultMask, kHalf, kHalf) == 0);
  // Off (half period 0) and bad clocks leave the input alone.
  assert(MgrMashButtons(kMashButtonB, kMashDefaultMask, kHalf, 0) == kMashButtonB);
  assert(MgrMashButtons(kMashButtonB, kMashDefaultMask, -1, kHalf) == kMashButtonB);
  // Empty mask: no change.
  assert(MgrMashButtons(kMashButtonA, 0, kHalf, kHalf) == kMashButtonA);
  std::puts("mash ok");
  return 0;
}
