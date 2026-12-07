// AppKit first-run setup (compiled with ARC). Every step runs on the main
// thread; only the copy itself runs on a worker thread.
#include "mgr_setup.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include <crt_externs.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "mgr_bundle_paths.h"
#include "mgr_disc_source.h"
#include "mgr_game_install.h"
#include "mgr_modtools_mac.h"
#include "mgr_uninstall_mac.h"

@interface MgrSetupCancelTarget : NSObject
@property(nonatomic) std::atomic<bool>* flag;
- (void)cancel:(id)sender;
@end

@implementation MgrSetupCancelTarget
- (void)cancel:(id)sender {
  self.flag->store(true);
  [(NSButton*)sender setEnabled:NO];
}
@end

// "Add DLC or Title Update…": restart this executable into the content page.
// MgrAddContentRequested() consumes the request on the next start.
constexpr const char* kAddContentEnv = "MGR_SETUP_ADD_CONTENT";
constexpr const char* kBugReportUrl =
    "https://github.com/ginnfx/MGR-Recompiled/issues/new?template=bug.yml";

static bool ConfirmRestart(NSString* title) {
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText = title;
  alert.informativeText = @"The game restarts and opens setup. Progress since your last save is lost.";
  [alert addButtonWithTitle:@"Restart"];
  [alert addButtonWithTitle:@"Cancel"];
  return [alert runModal] == NSAlertFirstButtonReturn;
}

// The new process image starts with only stdio; log, GPU and SDL files do not leak into it.
static void CloseOnExec() {
  const int limit = std::min(getdtablesize(), 4096);
  for (int fd = 3; fd < limit; ++fd) {
    const int flags = fcntl(fd, F_GETFD);
    if (flags >= 0) fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
  }
}

static void RestartWithRequest(const char* env_name) {
  char path[PATH_MAX];
  uint32_t size = sizeof(path);
  if (_NSGetExecutablePath(path, &size) != 0) {
    REXLOG_ERROR("Setup: cannot find this executable to restart");
    return;
  }
  // An explicit environment: setenv() is not safe while game threads read theirs.
  const std::string request = std::string(env_name) + "=1";
  std::vector<char*> env;
  for (char** entry = *_NSGetEnviron(); entry && *entry; ++entry) env.push_back(*entry);
  env.push_back(const_cast<char*>(request.c_str()));
  env.push_back(nullptr);
  char** argv = *_NSGetArgv();
  argv[0] = path;
  CloseOnExec();
  execve(path, argv, env.data());
  REXLOG_ERROR("Setup: could not restart {}", path);
}

static bool ConsumeRequest(const char* env_name) {
  const char* value = std::getenv(env_name);
  const bool requested = value && std::string(value) == "1";
  unsetenv(env_name);
  return requested;
}

@interface MgrAddContentTarget : NSObject
- (void)addContent:(id)sender;
- (void)revealMods:(id)sender;
- (void)convertPcMod:(id)sender;
- (void)uninstall:(id)sender;
- (void)reportBug:(id)sender;
@end

@implementation MgrAddContentTarget
- (void)addContent:(id)sender {
  if (ConfirmRestart(@"Add DLC or a title update?")) RestartWithRequest(kAddContentEnv);
}
- (void)revealMods:(id)sender {
  MgrRevealModsFolder();
}
- (void)convertPcMod:(id)sender {
  MgrConvertPcMod();
}
- (void)uninstall:(id)sender {
  MgrUninstall();
}
// Opens the bug form, and the logs folder so the newest log can be dragged into it.
- (void)reportBug:(id)sender {
  MgrRevealFolder(mgr_bundle::Layout(mgr_bundle::ActiveDataRoot()).logs);
  [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@(kBugReportUrl)]];
}
@end

namespace {

namespace fs = std::filesystem;

constexpr int kPermille = 1000;

NSString* ToNS(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()]; }

void ShowError(NSString* title, NSString* detail) {
  NSAlert* alert = [[NSAlert alloc] init];
  alert.alertStyle = NSAlertStyleWarning;
  alert.messageText = title;
  alert.informativeText = detail;
  [alert runModal];
}

struct SetupFlow : std::enable_shared_from_this<SetupFlow> {
  fs::path data_root;
  MgrSetupReason reason = MgrSetupReason::kFirstRun;
  std::function<void(bool)> done;

  std::unique_ptr<mgr_install::GameSource> source;
  std::atomic<bool> cancel{false};
  std::atomic<int> shown_permille{-1};
  std::thread worker;
  NSWindow* window = nil;
  NSProgressIndicator* bar = nil;
  MgrSetupCancelTarget* cancel_target = nil;

  // Each step is queued so the previous modal panel has fully closed.
  void Next(void (SetupFlow::*step)()) {
    auto self = shared_from_this();
    dispatch_async(dispatch_get_main_queue(), ^{ ((*self).*step)(); });
  }

  void Welcome() {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = reason == MgrSetupReason::kFirstRun ? @"Welcome to MGR Recompiled"
                                                            : @"Reinstall the game files";
    alert.informativeText =
        [NSString stringWithFormat:
                      @"%@Choose your Xbox 360 disc image or game folder. %.1f GB is copied to:\n%@",
                      reason == MgrSetupReason::kDamaged ? @"The game files need to be added again.\n\n"
                                                         : @"",
                      double(mgr_install::TotalBytes(mgr_install::Manifest())) / 1e9,
                      ToNS(data_root.string())];
    [alert addButtonWithTitle:@"Choose Game…"];
    [alert addButtonWithTitle:reason == MgrSetupReason::kRequested ? @"Play" : @"Quit"];
    if ([alert runModal] != NSAlertFirstButtonReturn) {
      done(false);
      return;
    }
    Next(&SetupFlow::Choose);
  }

  void Choose() {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.message = @"Choose your Metal Gear Rising: Revengeance disc image or game folder";
    panel.prompt = @"Install";
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = NO;
    UTType* iso = [UTType typeWithFilenameExtension:@"iso"];
    if (iso) panel.allowedContentTypes = @[ iso, UTTypeFolder ];
    if ([panel runModal] != NSModalResponseOK || !panel.URL) {
      Next(&SetupFlow::Welcome);
      return;
    }
    const fs::path chosen = panel.URL.path.fileSystemRepresentation;
    if (!Open(chosen)) {
      Next(&SetupFlow::Choose);
      return;
    }
    Install();
  }

  bool Open(const fs::path& chosen) {
    std::error_code ec;
    if (fs::is_directory(chosen, ec)) {
      if (!fs::is_regular_file(chosen / "default.xex", ec)) {
        ShowError(@"No game in this folder",
                  @"The folder must contain default.xex and the media folder from the disc.");
        return false;
      }
      source = std::make_unique<mgr_install::FolderSource>(chosen);
    } else {
      source = mgr_install::OpenDiscImage(chosen);
      if (!source) {
        ShowError(@"Not an Xbox 360 disc image",
                  @"Choose an .iso dumped from the Xbox 360 disc, or a folder with the "
                  @"extracted files.");
        return false;
      }
    }
    const auto check = mgr_install::CheckSourceXex(*source);
    REXLOG_INFO("Setup: {} -> {}", chosen.string(), mgr_install::Describe(check));
    if (check != mgr_install::XexCheck::kOk) {
      ShowError(@"This copy can't be used", ToNS(mgr_install::Describe(check)));
      source.reset();
      return false;
    }
    return true;
  }

  void ShowProgress() {
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 440, 120)
                                         styleMask:NSWindowStyleMaskTitled
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    window.releasedWhenClosed = NO;
    window.title = @"MGR Recompiled";
    NSTextField* label = [NSTextField labelWithString:@"Copying and checking the game files…"];
    label.frame = NSMakeRect(20, 78, 400, 20);
    bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(20, 50, 400, 20)];
    bar.indeterminate = NO;
    bar.minValue = 0;
    bar.maxValue = kPermille;
    cancel_target = [[MgrSetupCancelTarget alloc] init];
    cancel_target.flag = &cancel;
    NSButton* button = [NSButton buttonWithTitle:@"Cancel"
                                          target:cancel_target
                                          action:@selector(cancel:)];
    button.frame = NSMakeRect(330, 12, 90, 30);
    [window.contentView addSubview:label];
    [window.contentView addSubview:bar];
    [window.contentView addSubview:button];
    [window center];
    [window makeKeyAndOrderFront:nil];
  }

  void Install() {
    cancel = false;
    shown_permille = -1;
    ShowProgress();
    auto self = shared_from_this();
    worker = std::thread([self] {
      const auto result = mgr_install::InstallFrom(
          *self->source, self->data_root,
          [self](uint64_t done_bytes, uint64_t total) {
            const int permille = total ? int(done_bytes * kPermille / total) : kPermille;
            if (self->shown_permille.exchange(permille) == permille) return;
            dispatch_async(dispatch_get_main_queue(), ^{ self->bar.doubleValue = permille; });
          },
          self->cancel);
      dispatch_async(dispatch_get_main_queue(), ^{ self->Finish(result); });
    });
  }

  void Finish(const mgr_install::InstallResult& result) {
    worker.join();
    source.reset();
    [window orderOut:nil];
    window = nil;
    bar = nil;
    if (result.ok) {
      REXLOG_INFO("Setup: game files installed in {}", data_root.string());
      done(true);
    } else if (result.cancelled) {
      REXLOG_INFO("Setup: install cancelled");
      Next(&SetupFlow::Welcome);
    } else {
      REXLOG_ERROR("Setup: install failed: {}", result.error);
      ShowError(@"The game files could not be installed", ToNS(result.error));
      Next(&SetupFlow::Choose);
    }
  }
};

// The picker takes key status from the game window, and AppKit does not always
// hand it back: keys then stop reaching the setup screen until it is clicked.
NSModalResponse RunPicker(NSOpenPanel* panel) {
  NSWindow* game = NSApp.keyWindow ? NSApp.keyWindow : NSApp.mainWindow;
  const NSModalResponse response = [panel runModal];
  [NSApp activate];
  if (game) [game makeKeyAndOrderFront:nil];
  return response;
}

}  // namespace

std::optional<fs::path> MgrPickGameCopy(bool folder) {
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.message = folder ? @"Pick the folder that has default.xex and media"
                         : @"Pick your Metal Gear Rising: Revengeance disc image";
  panel.prompt = @"Pick";
  panel.canChooseFiles = !folder;
  panel.canChooseDirectories = folder;
  panel.allowsMultipleSelection = NO;
  if (!folder) {
    if (UTType* iso = [UTType typeWithFilenameExtension:@"iso"]) panel.allowedContentTypes = @[ iso ];
  }
  if (RunPicker(panel) != NSModalResponseOK || !panel.URL) return std::nullopt;
  return fs::path(panel.URL.path.fileSystemRepresentation);
}

std::vector<fs::path> MgrPickDlcPackages() {
  // Dev/test: MGR_SETUP_PICK_DLC=<path>[:<path>...] stands in for the picker,
  // so hidden runs can check the content page (MGR_SETUP_CAPTURE_DIR).
  if (const char* paths = std::getenv("MGR_SETUP_PICK_DLC"); paths && *paths) {
    std::vector<fs::path> picked;
    std::string list = paths;
    for (size_t start = 0, end; start <= list.size(); start = end + 1) {
      end = std::min(list.find(':', start), list.size());
      if (end > start) picked.emplace_back(list.substr(start, end - start));
    }
    unsetenv("MGR_SETUP_PICK_DLC");  // once, like a real pick
    return picked;
  }
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.message = @"Pick DLC or title update files, or whole folders (a DLC folder or a console "
                  @"dump); packages inside are found for you";
  panel.prompt = @"Add";
  panel.canChooseFiles = YES;
  panel.canChooseDirectories = YES;
  panel.allowsMultipleSelection = YES;
  std::vector<fs::path> picked;
  if (RunPicker(panel) != NSModalResponseOK) return picked;
  for (NSURL* url in panel.URLs) picked.emplace_back(url.path.fileSystemRepresentation);
  return picked;
}

std::optional<fs::path> MgrPickInstallFolder() {
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.message = @"Choose where the game files go. Saves and settings stay on this Mac";
  panel.prompt = @"Choose";
  panel.canChooseFiles = NO;
  panel.canChooseDirectories = YES;
  panel.canCreateDirectories = YES;
  panel.allowsMultipleSelection = NO;
  if (RunPicker(panel) != NSModalResponseOK || !panel.URL) return std::nullopt;
  return fs::path(panel.URL.path.fileSystemRepresentation);
}

bool MgrSetupRequested() { return ([NSEvent modifierFlags] & NSEventModifierFlagOption) != 0; }

bool MgrAddContentRequested() { return ConsumeRequest(kAddContentEnv); }

void MgrRevealFolder(const fs::path& folder) {
  std::error_code ec;
  fs::create_directories(folder, ec);
  if (ec) REXLOG_ERROR("Setup: cannot create {}: {}", folder.string(), ec.message());
  NSString* path = [NSString stringWithUTF8String:folder.string().c_str()];
  [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:path isDirectory:YES]];
}

void MgrAddContentMenuItem() {
  static MgrAddContentTarget* target = [[MgrAddContentTarget alloc] init];  // lives for the process
  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  if (!app_menu) {
    REXLOG_ERROR("Setup: no application menu; the content and mods items are unavailable");
    return;
  }
  if ([app_menu itemWithTitle:@"Add DLC or Title Update…"]) return;  // UI set up again
  NSMenuItem* add = [[NSMenuItem alloc] initWithTitle:@"Add DLC or Title Update…"
                                               action:@selector(addContent:)
                                        keyEquivalent:@""];
  add.target = target;
  NSMenuItem* mods = [[NSMenuItem alloc] initWithTitle:@"Reveal Mods Folder"
                                                action:@selector(revealMods:)
                                         keyEquivalent:@""];
  mods.target = target;
  NSMenuItem* convert = [[NSMenuItem alloc] initWithTitle:@"Convert PC Mod…"
                                                   action:@selector(convertPcMod:)
                                            keyEquivalent:@""];
  convert.target = target;
  NSMenuItem* uninstall = [[NSMenuItem alloc] initWithTitle:@"Uninstall…"
                                                     action:@selector(uninstall:)
                                              keyEquivalent:@""];
  uninstall.target = target;
  NSMenuItem* report = [[NSMenuItem alloc] initWithTitle:@"Report a Bug…"
                                                  action:@selector(reportBug:)
                                           keyEquivalent:@""];
  report.target = target;
  const NSInteger at = MIN(NSInteger{1}, app_menu.numberOfItems);
  [app_menu insertItem:add atIndex:at];
  [app_menu insertItem:mods atIndex:at + 1];
  [app_menu insertItem:convert atIndex:at + 2];
  [app_menu insertItem:uninstall atIndex:at + 3];
  [app_menu insertItem:report atIndex:at + 4];
}

void MgrRunSetup(const fs::path& data_root, MgrSetupReason reason,
                 std::function<void(bool)> done) {
  auto flow = std::make_shared<SetupFlow>();
  flow->data_root = data_root;
  // The AppKit fallback has no content-only page; it offers Play or reinstall.
  const bool page_only = reason == MgrSetupReason::kAddContent;
  flow->reason = page_only ? MgrSetupReason::kRequested : reason;
  flow->done = std::move(done);
  flow->Next(&SetupFlow::Welcome);
}
