#include <cassert>
#include <cstdio>

#include "mgr_cursor_release.h"

int main() {
  using mgr_cursor::MouseCapture;
  using Result = std::optional<bool>;
  {  // free at the start; a click captures once; release frees once
    MouseCapture capture;
    assert(!capture.captured());
    assert(capture.OnRelease(false) == Result());
    assert(capture.OnClick(false) == Result(true));
    assert(capture.captured());
    assert(capture.OnClick(false) == Result());  // more clicks change nothing
    assert(capture.OnRelease(false) == Result(false));
    assert(!capture.captured());
  }
  {  // the menu item flips the state
    MouseCapture capture;
    assert(capture.OnToggle(false) == Result(true));
    assert(capture.OnToggle(false) == Result(false));
  }
  {  // the Options menu owns mouse look while it is open
    MouseCapture capture;
    assert(capture.OnClick(true) == Result());
    assert(capture.OnToggle(true) == Result());
    assert(!capture.captured());
    assert(capture.OnClick(false) == Result(true));
    assert(capture.OnRelease(true) == Result());
    assert(capture.captured());
  }
  std::puts("cursor_release: all checks passed");
  return 0;
}
