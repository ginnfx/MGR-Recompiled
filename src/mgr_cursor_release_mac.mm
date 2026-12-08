// Compiled with ARC. Mouse look is the SDK's switch for locking the cursor
// (rex::input::mnk::SetMouseLookActive); MouseCapture decides when to flip it.
#include "mgr_cursor_release_mac.h"

#import <AppKit/AppKit.h>

#include <rex/input/mnk/mnk_input_driver.h>

#include "mgr_cursor_release.h"
#include "mgr_game_options.h"

namespace {

constexpr unsigned short kEscapeKeyCode = 53;
NSString* const kMenuTitle = @"Capture Mouse";

mgr_cursor::MouseCapture& Capture() {
  static mgr_cursor::MouseCapture capture;
  return capture;
}

bool OptionsOpen() { return MgrGameOptionsGetState().session != 0; }

void Apply(std::optional<bool> next) {
  if (next) rex::input::mnk::SetMouseLookActive(*next);
}

}  // namespace

@interface MgrMouseCaptureTarget : NSObject <NSMenuItemValidation>
- (void)toggle:(id)sender;
@end

@implementation MgrMouseCaptureTarget
- (void)toggle:(id)sender {
  Apply(Capture().OnToggle(OptionsOpen()));
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
  item.state = Capture().captured() ? NSControlStateValueOn : NSControlStateValueOff;
  return YES;
}
@end

void MgrInstallMouseCapture() {
  static MgrMouseCaptureTarget* target = nil;  // lives for the process
  if (target) return;
  target = [[MgrMouseCaptureTarget alloc] init];
  rex::input::mnk::SetMouseLookActive(false);  // free until the first click

  [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskKeyDown
                                        handler:^NSEvent*(NSEvent* event) {
                                          if (NSApp.modalWindow) return event;
                                          if (event.type == NSEventTypeLeftMouseDown) {
                                            if (event.window == NSApp.keyWindow)
                                              Apply(Capture().OnClick(OptionsOpen()));
                                          } else if (event.keyCode == kEscapeKeyCode) {
                                            Apply(Capture().OnRelease(
                                                OptionsOpen()));  // the game still sees Escape
                                          }
                                          return event;
                                        }];
  [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidResignActiveNotification
                                                  object:nil
                                                   queue:NSOperationQueue.mainQueue
                                              usingBlock:^(NSNotification*) {
                                                Apply(Capture().OnRelease(OptionsOpen()));
                                              }];

  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  if (!app_menu || [app_menu itemWithTitle:kMenuTitle]) return;
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:kMenuTitle
                                                action:@selector(toggle:)
                                         keyEquivalent:@""];
  item.target = target;
  [app_menu insertItem:item atIndex:MIN(NSInteger{1}, app_menu.numberOfItems)];
}
