#include "mgr_display.h"

#import <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>

#include <cmath>

namespace {
constexpr uint32_t kFallbackHz = 60;

// CoreGraphics can be asked from any thread; built-in panels may report 0.
uint32_t DisplayModeHz() {
  CGDisplayModeRef mode = CGDisplayCopyDisplayMode(CGMainDisplayID());
  if (!mode) return 0;
  const double hz = CGDisplayModeGetRefreshRate(mode);
  CGDisplayModeRelease(mode);
  return uint32_t(std::lround(hz));
}
}  // namespace

uint32_t MgrDisplayRefreshHz() {
  // NSScreen knows ProMotion's 120 Hz, but AppKit belongs to the main thread.
  if ([NSThread isMainThread]) {
    const NSInteger fps = NSScreen.mainScreen.maximumFramesPerSecond;
    if (fps > 0) return uint32_t(fps);
  }
  const uint32_t hz = DisplayModeHz();
  return hz ? hz : kFallbackHz;
}

bool MgrDisplayPixelSize(uint32_t& width, uint32_t& height) {
  CGDisplayModeRef mode = CGDisplayCopyDisplayMode(CGMainDisplayID());
  if (!mode) return false;
  width = uint32_t(CGDisplayModeGetPixelWidth(mode));
  height = uint32_t(CGDisplayModeGetPixelHeight(mode));
  CGDisplayModeRelease(mode);
  return width && height;
}
