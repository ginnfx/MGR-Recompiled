// Compiled with ARC. The pick is restored at the next launch, before the game
// reads its saves, so the running game cannot write over it.
#include "mgr_save_backup_mac.h"

#import <AppKit/AppKit.h>

#include "mgr_save_backup.h"

@interface MgrSaveBackupTarget : NSObject
@property(nonatomic) std::filesystem::path userRoot;
- (void)restore:(id)sender;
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
@end

void MgrAddSaveBackupMenuItem(const std::filesystem::path& user_root) {
  static MgrSaveBackupTarget* target = [[MgrSaveBackupTarget alloc] init];  // lives for the process
  target.userRoot = user_root;
  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  NSString* title = @"Restore Save Backup…";
  if (!app_menu || [app_menu itemWithTitle:title]) return;
  NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                action:@selector(restore:)
                                         keyEquivalent:@""];
  item.target = target;
  [app_menu insertItem:item atIndex:MIN(NSInteger{1}, app_menu.numberOfItems)];
}
