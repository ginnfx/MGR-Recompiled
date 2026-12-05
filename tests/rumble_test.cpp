#include "mgr_rumble_math.h"

#include <cassert>
#include <cstdio>

int main() {
  static_assert(MgrScaleRumble(65535, 100) == 65535);
  assert(MgrScaleRumble(65535, 50) == 32767);
  assert(MgrScaleRumble(1000, 25) == 250);
  assert(MgrScaleRumble(1000, 0) == 0);
  assert(MgrScaleRumble(1000, 400) == 1000);  // never past what the game asked
  assert(MgrScaleRumble(1000, -5) == 0);
  std::puts("rumble checks passed");
}
