// Sparkle updater (compiled with ARC).
#include "mgr_updater.h"

#import <AppKit/AppKit.h>
#import <Sparkle/Sparkle.h>

#include <rex/logging.h>

#include <utility>

void MgrShowUpdateReminder(NSString* version);
void MgrClearUpdateReminder();

@interface MgrUpdaterDriver : NSObject <SPUStandardUserDriverDelegate>
@end

@implementation MgrUpdaterDriver
- (BOOL)supportsGentleScheduledUpdateReminders {
  return YES;
}

// A scheduled check may only open its window right away when Sparkle says it
// can take focus (just after launch); never in the middle of play. A skipped
// one is still offered by "Check for Updates…" and at a later launch.
- (BOOL)standardUserDriverShouldHandleShowingScheduledUpdate:(SUAppcastItem*)update
                                          andInImmediateFocus:(BOOL)immediateFocus {
  return immediateFocus;
}

// Sparkle did not open its window (mid-play): point the menu item at the new
// version, badge the Dock icon and let the game show its notice.
- (void)standardUserDriverWillHandleShowingUpdate:(BOOL)handleShowingUpdate
                                        forUpdate:(SUAppcastItem*)update
                                            state:(SPUUserUpdateState*)state {
  if (handleShowingUpdate) return;
  MgrShowUpdateReminder(update.displayVersionString ?: @"");
}

- (void)standardUserDriverDidReceiveUserAttentionForUpdate:(SUAppcastItem*)update {
  MgrClearUpdateReminder();
}
@end

namespace {

// Sparkle holds its delegate weakly, so both live for the whole process.
SPUStandardUpdaterController* g_controller = nil;
MgrUpdaterDriver* g_driver = nil;
NSMenuItem* g_menu_item = nil;
MgrUpdateNotice g_notice;
NSString* const kCheckTitle = @"Check for Updates…";

bool HasInfoString(NSString* key) {
  id value = [NSBundle.mainBundle objectForInfoDictionaryKey:key];
  return [value isKindOfClass:NSString.class] && [value length] > 0;
}

void AddMenuItem() {
  if (g_menu_item) return;
  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  if (!app_menu) {
    REXLOG_ERROR("Updater: no application menu; \"Check for Updates\" is unavailable");
    return;
  }
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:kCheckTitle
                                                action:@selector(checkForUpdates:)
                                         keyEquivalent:@""];
  item.target = g_controller;
  [app_menu insertItem:item atIndex:MIN(NSInteger{1}, app_menu.numberOfItems)];
  g_menu_item = item;
}

}  // namespace

void MgrShowUpdateReminder(NSString* version) {
  g_menu_item.title = [NSString stringWithFormat:@"Update %@ Available…", version];
  NSApp.dockTile.badgeLabel = @"1";
  REXLOG_INFO("Updater: {} available", version.UTF8String);
  if (g_notice) g_notice(version.UTF8String);
}

void MgrClearUpdateReminder() {
  g_menu_item.title = kCheckTitle;
  NSApp.dockTile.badgeLabel = nil;
}

void MgrSetUpdateNotice(MgrUpdateNotice notice) { g_notice = std::move(notice); }

void MgrStartUpdater() {
  // Started during setup, before the menu bar exists: the second call adds the item.
  if (g_controller) {
    AddMenuItem();
    return;
  }
  if (!HasInfoString(@"SUFeedURL") || !HasInfoString(@"SUPublicEDKey")) return;
  g_driver = [[MgrUpdaterDriver alloc] init];
  g_controller = [[SPUStandardUpdaterController alloc] initWithStartingUpdater:YES
                                                               updaterDelegate:nil
                                                            userDriverDelegate:g_driver];
  AddMenuItem();
  // Sparkle's own schedule asks once a day, so a release out since the last
  // launch could go unseen until tomorrow: ask at every launch as well.
  if (g_controller.updater.automaticallyChecksForUpdates)
    [g_controller.updater checkForUpdatesInBackground];
  REXLOG_INFO("Updater: started");
}
