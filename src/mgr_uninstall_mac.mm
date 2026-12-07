// "Uninstall…" in the app menu (compiled with ARC): moves the parts the player
// picks to the Trash, then quits. Nothing is deleted outright, so the Trash can
// put it back.
#include "mgr_uninstall_mac.h"

#import <AppKit/AppKit.h>

#include <rex/logging.h>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "mgr_bundle_paths.h"
#include "mgr_uninstall.h"

namespace {

constexpr CGFloat kRowWidth = 340;
constexpr CGFloat kRowHeight = 24;

NSString* ToNS(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()] ?: @""; }

NSButton* Checkbox(NSString* title, bool on, CGFloat y) {
  NSButton* box = [NSButton checkboxWithTitle:title target:nil action:nil];
  box.state = on ? NSControlStateValueOn : NSControlStateValueOff;
  box.frame = NSMakeRect(0, y, kRowWidth, kRowHeight);
  return box;
}

bool RunningFromAppBundle() { return [NSBundle.mainBundle.bundlePath.pathExtension isEqualToString:@"app"]; }

// The error text, or empty when the item went to the Trash (or was already gone).
std::string Trash(NSURL* url) {
  NSError* error = nil;
  if ([NSFileManager.defaultManager trashItemAtURL:url resultingItemURL:nil error:&error]) return {};
  if (![NSFileManager.defaultManager fileExistsAtPath:url.path]) return {};
  return std::string(url.path.UTF8String) + ": " + error.localizedDescription.UTF8String;
}

struct Choice {
  std::set<mgr_uninstall::Part> parts;
  bool app = false;
};

// Shows the checklist; nullopt when the player cancels or picks nothing.
std::optional<Choice> Ask(const mgr_uninstall::Plan& plan, bool can_trash_app) {
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText = @"Uninstall MGR Recompiled?";
  alert.informativeText =
      @"The checked items go to the Trash. With every item checked the whole data folder goes, "
      @"including files this list does not show. The game quits afterwards.";
  [alert addButtonWithTitle:@"Move to Trash"];
  [alert addButtonWithTitle:@"Cancel"];

  const size_t rows = plan.items.size() + (can_trash_app ? 1 : 0);
  NSView* list = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, kRowWidth, CGFloat(rows) * kRowHeight)];
  std::vector<NSButton*> boxes;
  CGFloat y = CGFloat(rows) * kRowHeight;
  for (const auto& item : plan.items) {
    y -= kRowHeight;
    NSString* title = ToNS(item.label + " (" + mgr_uninstall::SizeText(item.bytes) + ")");
    boxes.push_back(Checkbox(title, item.chosen_by_default, y));
    [list addSubview:boxes.back()];
  }
  NSButton* app_box = nil;
  if (can_trash_app) {
    app_box = Checkbox(@"The app itself", true, y - kRowHeight);
    [list addSubview:app_box];
  }
  alert.accessoryView = list;
  if ([alert runModal] != NSAlertFirstButtonReturn) return std::nullopt;

  Choice choice;
  for (size_t i = 0; i < boxes.size(); ++i)
    if (boxes[i].state == NSControlStateValueOn) choice.parts.insert(plan.items[i].part);
  choice.app = app_box && app_box.state == NSControlStateValueOn;
  if (choice.parts.empty() && !choice.app) return std::nullopt;
  return choice;
}

void ShowDone(const std::vector<std::string>& errors) {
  NSAlert* alert = [[NSAlert alloc] init];
  if (errors.empty()) {
    alert.messageText = @"Moved to the Trash";
    alert.informativeText = @"Empty the Trash to free the space, or put the items back from it.";
  } else {
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = @"Some items could not be moved to the Trash";
    std::string detail;
    for (const auto& error : errors) detail += (detail.empty() ? "" : "\n") + error;
    alert.informativeText = ToNS(detail);
  }
  [alert addButtonWithTitle:@"Quit"];
  [alert runModal];
}

}  // namespace

void MgrUninstall() {
  const auto plan = mgr_uninstall::MakePlan(mgr_bundle::ActiveDataRoot());
  const bool can_trash_app = RunningFromAppBundle();
  if (plan.items.empty() && !can_trash_app) {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Nothing to uninstall";
    alert.informativeText = ToNS("No game files, mods or saves in " + plan.root.string() + ".");
    [alert runModal];
    return;
  }
  const auto choice = Ask(plan, can_trash_app);
  if (!choice) return;

  std::vector<std::string> errors;
  for (const auto& path : mgr_uninstall::PathsToTrash(plan, choice->parts)) {
    if (auto error = Trash([NSURL fileURLWithPath:ToNS(path.string())]); !error.empty()) errors.push_back(error);
  }
  if (choice->app) {
    if (auto error = Trash(NSBundle.mainBundle.bundleURL); !error.empty()) errors.push_back(error);
  }
  for (const auto& error : errors) REXLOG_ERROR("Uninstall: {}", error);
  REXLOG_INFO("Uninstall: {} part(s){} moved to the Trash", choice->parts.size(), choice->app ? " and the app" : "");
  ShowDone(errors);
  if (!choice->parts.empty()) {
    // A normal shutdown would save the pipeline cache and logs into the folder just trashed.
    std::fflush(nullptr);
    _exit(EXIT_SUCCESS);
  }
  [NSApp terminate:nil];
}
