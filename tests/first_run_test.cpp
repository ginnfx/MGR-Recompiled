#include "mgr_first_run.h"

#include <cassert>
#include <cstring>
#include <iostream>

namespace {

bool Is(mgr_first_run::Graphics graphics, const char* scale, int msaa) {
  return std::strcmp(graphics.resolution_scale, scale) == 0 && graphics.msaa == msaa;
}

}  // namespace

int main() {
  using mgr_first_run::PickGraphics;
  assert(Is(PickGraphics(0), "1", 0));     // unknown GPU keeps 720p
  assert(Is(PickGraphics(8), "1", 0));     // base M1
  assert(Is(PickGraphics(10), "1.5", 0));  // base M2: 60 fps at 1080p
  assert(Is(PickGraphics(16), "2", 0));
  assert(Is(PickGraphics(19), "2", 0));
  assert(Is(PickGraphics(30), "2", 4));
  assert(Is(PickGraphics(76), "2", 4));
  // The real machine answers with something sane.
  const int cores = mgr_first_run::GpuCoreCount();
  assert(cores >= 0 && cores < 1000);
  std::cout << "first_run: all checks passed (gpu cores " << cores << ")\n";
  return 0;
}
