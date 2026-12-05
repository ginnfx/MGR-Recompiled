#include "mgr_display.h"

#import <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>

#include "mgr_frame_pace.h"

#include <atomic>
#include <cmath>
#include <cstdio>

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
// Highest rate of a variable refresh main screen, 0 for a fixed one. AppKit is
// read on the main thread only; other threads see the last value read there.
std::atomic<uint32_t> variable_max_hz{0};
void ProbeVariableRefresh() {
  if (![NSThread isMainThread]) return;
  NSScreen* screen = NSScreen.mainScreen;
  if (!screen) return;
  const double fastest = screen.minimumRefreshInterval, slowest = screen.maximumRefreshInterval;
  const bool variable = fastest > 0 && slowest > fastest * 1.05;
  const uint32_t max_hz = variable ? uint32_t(std::lround(1.0 / fastest)) : 0;
  if (variable_max_hz.exchange(max_hz) != max_hz && variable)
    std::fprintf(stderr, "[mgr-display] variable refresh %ld-%u Hz\n", std::lround(1.0 / slowest),
                 max_hz);
}
}  // namespace

uint32_t MgrDisplayPacingHz() {
  ProbeVariableRefresh();
  const uint32_t max_hz = variable_max_hz.load();
  return max_hz ? mgr_frame_pace::VrrCapHz(max_hz) : MgrDisplayRefreshHz();
}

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
