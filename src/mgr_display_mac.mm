#include "mgr_display.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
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
  if (![NSThread isMainThread]) {  // refresh the cached value for the next caller
    dispatch_async(dispatch_get_main_queue(), ^{
      ProbeVariableRefresh();
    });
    return;
  }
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

namespace {
// Backgrounds cleared for direct presentation, put back when fullscreen ends.
NSMapTable<CALayer*, id>* ClearedBackgrounds() {
  static NSMapTable* table = [NSMapTable strongToStrongObjectsMapTable];
  return table;
}

void RestoreAncestorBackgrounds() {
  NSMapTable* table = ClearedBackgrounds();
  for (CALayer* layer in table.keyEnumerator.allObjects) {
    CGColorRef color = (__bridge CGColorRef)[table objectForKey:layer];
    layer.backgroundColor = color;
  }
  [table removeAllObjects];
}

void RestoreOnFullscreenExit(NSWindow* window) {
  static bool registered = false;
  if (registered) return;
  registered = true;
  [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidExitFullScreenNotification
                                                  object:window
                                                   queue:NSOperationQueue.mainQueue
                                              usingBlock:^(NSNotification*) {
                                                RestoreAncestorBackgrounds();
                                              }];
}

// What a layer above the game layer paints, for the probe line.
NSString* AncestorSummary(CALayer* layer, bool clear) {
  NSMutableString* out = [NSMutableString string];
  for (CALayer* up = layer.superlayer; up; up = up.superlayer) {
    const bool background = up.backgroundColor != nullptr;
    const bool contents = up.contents != nil;
    [out appendFormat:@" %s{bg=%d,contents=%d,opaque=%d%s}", object_getClassName(up), background,
                      contents, up.opaque, (clear && background) ? ",bg-cleared" : ""];
    if (clear && background) {
      if (![ClearedBackgrounds() objectForKey:up])
        [ClearedBackgrounds() setObject:(__bridge id)up.backgroundColor forKey:up];
      up.backgroundColor = nullptr;
    }
  }
  return out;
}
}  // namespace

void MgrPresentProbe(void* window, void* layer, uint32_t swap_width, uint32_t swap_height,
                     bool framebuffer_only) {
  if (!window || !layer) return;
  NSWindow* nswindow = (__bridge NSWindow*)window;
  CAMetalLayer* metal = (__bridge CAMetalLayer*)layer;
  dispatch_async(dispatch_get_main_queue(), ^{
    const bool fullscreen = (nswindow.styleMask & NSWindowStyleMaskFullScreen) != 0;
    NSScreen* screen = nswindow.screen ?: NSScreen.mainScreen;
    const double scale = screen.backingScaleFactor;
    const long screen_w = std::lround(screen.frame.size.width * scale);
    const long screen_h = std::lround(screen.frame.size.height * scale);
    const NSRect content = nswindow.contentView.frame;
    const bool covers = long(swap_width) == screen_w && long(swap_height) == screen_h;
    // CAMetalLayer's own verdict; absent or throwing on other systems, then -1.
    long status = -1;
    @try {
      status = [[metal valueForKey:@"displayCompositingInternalStatus"] longValue];
    } @catch (NSException*) {
    }
    // A fullscreen game gets direct presentation only when nothing above its layer
    // paints; a plain window background is the usual culprit.
    if (!fullscreen)
      RestoreAncestorBackgrounds();
    else
      RestoreOnFullscreenExit(nswindow);
    NSString* above = AncestorSummary(metal, fullscreen && framebuffer_only);
    std::fprintf(stderr,
                 "[mgr-present] probe: fullscreen=%d screen=%ldx%ld scale=%.1f safe_top=%.0fpt "
                 "window=%.0fx%.0fpt content=%.0fx%.0fpt swap=%ux%u drawable=%.0fx%.0f "
                 "covers_screen=%d opaque=%d framebufferOnly=%d displaySync=%d drawables=%lu "
                 "max_hz=%ld compositing_status=%ld above:%s\n",
                 fullscreen, screen_w, screen_h, scale, screen.safeAreaInsets.top,
                 nswindow.frame.size.width, nswindow.frame.size.height, content.size.width,
                 content.size.height, swap_width, swap_height, metal.drawableSize.width,
                 metal.drawableSize.height, covers, metal.opaque, metal.framebufferOnly,
                 metal.displaySyncEnabled, (unsigned long)metal.maximumDrawableCount,
                 (long)screen.maximumFramesPerSecond, status, above.UTF8String);
  });
}
