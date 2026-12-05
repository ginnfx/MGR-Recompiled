// Checks for mgr_window_mode (src/mgr_window_mode.h).
#include "mgr_window_mode.h"

#include <cassert>
#include <cstdio>

using namespace mgr_window_mode;

int main() {
  assert(ValueOf("false", "true") == "windowed" && ValueOf("false", "false") == "windowed");
  assert(ValueOf("true", "true") == "fullscreen" && ValueOf("true", "false") == "borderless");
  assert(ValueOf("", "") == "windowed" && ValueOf("true", "") == "fullscreen");
  for (const char* v : {"borderless", "fullscreen"}) {
    const auto s = SettingsFor(v);
    assert(ValueOf(s.fullscreen, s.spaces) == v);
  }
  assert(SettingsFor("windowed").fullscreen == "false" && SettingsFor("windowed").spaces.empty());
  std::puts("window_mode: ok");
  return 0;
}
