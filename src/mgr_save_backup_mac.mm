// Compiled with ARC. The pick is restored at the next launch, before the game
// reads its saves, so the running game cannot write over it.
#include "mgr_save_backup_mac.h"

#import <AppKit/AppKit.h>

#include <cstdlib>

#include "mgr_save_backup.h"
#include "mgr_setup.h"

@interface MgrSaveBackupTarget : NSObject
@property(nonatomic) std::filesystem::path userRoot;
- (void)restore:(id)sender;
- (void)openSaves:(id)sender;
@end

@implementation MgrSaveBackupTarget
- (void)restore:(id)sender {
  const auto backups = mgr_backup::BackupsDir(self.userRoot);
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.canChooseFiles = NO;
  panel.canChooseDirectories = YES;
  panel.directoryURL = [NSURL fileURLWithPath:@(backups.c_str()) isDirectory:YES];
  panel.message = @"Choose a backup. Folders are named by date and time.";
  panel.prompt = @"Restore";
  if ([panel runModal] != NSModalResponseOK) return;

  const std::filesystem::path picked = panel.URL.path.UTF8String;
  const bool ok = picked.parent_path().filename() == backups.filename() &&
                  mgr_backup::RequestRestore(self.userRoot, picked.filename().string());
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText =
      ok ? @"Quit and open the game to restore" : @"That folder is not a save backup";
  alert.informativeText = ok ? @"Your current saves are backed up first." : @"";
  [alert runModal];
}
- (void)openSaves:(id)sender {
  std::error_code ec;
  std::filesystem::create_directories(self.userRoot, ec);
  MgrRevealFolder(self.userRoot);
}
@end

void MgrAddSaveBackupMenuItem(const std::filesystem::path& user_root) {
  static MgrSaveBackupTarget* target = [[MgrSaveBackupTarget alloc] init];  // lives for the process
  target.userRoot = user_root;
  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  if (!app_menu) return;
  const struct {
    NSString* title;
    SEL action;
  } items[] = {{@"Open Saves Folder", @selector(openSaves:)},
               {@"Restore Save Backup…", @selector(restore:)}};
  NSInteger at = MIN(NSInteger{1}, app_menu.numberOfItems);
  for (const auto& entry : items) {
    if ([app_menu itemWithTitle:entry.title]) continue;
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:entry.title
                                                  action:entry.action
                                           keyEquivalent:@""];
    item.target = target;
    [app_menu insertItem:item atIndex:at++];
  }
}

void MgrShowSaveNotice(MgrSaveNotice notice) {
  if (notice == MgrSaveNotice::kNone) return;
  if (std::getenv("MGR_TEST_HIDDEN") || std::getenv("MGR_TEST_SCRIPT"))
    return;  // scripted runs have nobody to click OK
  NSString* title = nil;
  NSString* detail = nil;
  switch (notice) {
    case MgrSaveNotice::kRestored:
      title = @"Save loaded";
      detail = @"Your earlier saves were backed up first. Restore Save Backup… in the app menu "
               @"brings them back.";
      break;
    case MgrSaveNotice::kRestoreFailed:
      title = @"Could not load the save";
      detail = @"Your saves are unchanged. Check there is free space on the drive and try again.";
      break;
    default:
      title = @"Saves were not backed up";
      detail = @"The game will still run. Check there is free space on the drive.";
      break;
  }
  // Not from inside window setup: the alert runs its own event loop.
  dispatch_async(dispatch_get_main_queue(), ^{
    NSAlert* alert = [[NSAlert alloc] init];
    alert.alertStyle =
        notice == MgrSaveNotice::kRestored ? NSAlertStyleInformational : NSAlertStyleWarning;
    alert.messageText = title;
    alert.informativeText = detail;
    [alert runModal];
  });
}
