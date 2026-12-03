// "Achievements (F7)" in the application menu: opens or closes the list.
#include "mgr_toast.h"

#import <AppKit/AppKit.h>

@interface MgrAchievementsMenuTarget : NSObject
- (void)toggleAchievements:(id)sender;
@end

@implementation MgrAchievementsMenuTarget
- (void)toggleAchievements:(id)sender {
  MgrToggleAchievementList();
}
@end

void MgrAddAchievementsMenuItem() {
  static MgrAchievementsMenuTarget* target =
      [[MgrAchievementsMenuTarget alloc] init];  // process lifetime
  NSString* const title = @"Achievements (F7)";
  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  if (!app_menu || [app_menu itemWithTitle:title]) return;
  // No key equivalent: F7 is the remappable bind_mgr_achievements, and a menu
  // shortcut would toggle the list a second time.
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                action:@selector(toggleAchievements:)
                                         keyEquivalent:@""];
  item.target = target;
  [app_menu insertItem:item atIndex:MIN(NSInteger{1}, app_menu.numberOfItems)];
}
