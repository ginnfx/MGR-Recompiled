#include "mgr_gyro_math.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
  MgrGyroAim aim;
  // Inactive (Blade Mode not held): stays centred whatever the controller does.
  aim = MgrGyroStep(aim, 5.0f, 5.0f, 0.016f, false, 100);
  assert(aim.x == 0.0f && aim.y == 0.0f);
  // Turning right accumulates a rightward angle, proportional to the strength.
  MgrGyroAim a = MgrGyroStep({}, 1.0f, 0.0f, 0.1f, true, 100);
  MgrGyroAim b = MgrGyroStep({}, 1.0f, 0.0f, 0.1f, true, 200);
  assert(a.x > 0.0f && a.y == 0.0f);
  assert(std::fabs(b.x - 2.0f * a.x) < 1e-6f);
  // The angle holds when the controller stops, and never leaves the unit circle.
  MgrGyroAim held = MgrGyroStep(a, 0.0f, 0.0f, 0.1f, true, 100);
  assert(held.x == a.x);
  MgrGyroAim big = MgrGyroStep({}, 100.0f, 100.0f, 1.0f, true, 100);
  assert(std::hypot(big.x, big.y) <= 1.0f + 1e-6f);
  // Strength 0 is off.
  MgrGyroAim off = MgrGyroStep({}, 1.0f, 1.0f, 0.1f, true, 0);
  assert(off.x == 0.0f && off.y == 0.0f);
  // Added to a physical stick value without wrapping the 16-bit axis.
  assert(MgrGyroAddAxis(30000, 1.0f) == 32767);
  assert(MgrGyroAddAxis(-30000, -1.0f) == -32768);
  assert(MgrGyroAddAxis(1000, 0.0f) == 1000);
  // A resting pad with a constant small rate offset never moves the stick.
  MgrGyroBias bias;
  MgrGyroAim rest;
  for (int i = 0; i < 600; ++i) {
    const float x = MgrGyroCorrectAxis(0.08f, bias.x), y = MgrGyroCorrectAxis(-0.05f, bias.y);
    rest = MgrGyroStep(rest, x, y, 1.0f / 60.0f, true, 100);
  }
  assert(std::fabs(rest.x) < 0.05f && std::fabs(rest.y) < 0.05f);
  // A real turn passes through.
  MgrGyroBias fresh;
  assert(MgrGyroCorrectAxis(1.0f, fresh.x) > 0.9f);
  std::puts("gyro checks passed");
}
