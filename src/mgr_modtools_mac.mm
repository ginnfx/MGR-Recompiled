// AppKit side of the optional mod tools (compiled with ARC). Alerts and panels
// run on the main thread; the download check, unzip and conversion run on a
// background queue and report back to the main thread.
#include "mgr_modtools_mac.h"

#import <AppKit/AppKit.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "mgr_bundle_paths.h"
#include "mgr_mods_report.h"
#include "mgr_modtools.h"
#include "mgr_safe_files.h"
#include "mgr_setup.h"

namespace {

namespace fs = std::filesystem;

// MGR_MODTOOLS_URL + MGR_MODTOOLS_SHA256 replace the Info.plist values (testing a local zip).
constexpr const char* kUrlEnv = "MGR_MODTOOLS_URL";
constexpr const char* kShaEnv = "MGR_MODTOOLS_SHA256";
NSString* const kUrlKey = @"MGRModToolsURL";        // written by scripts/package-macos.sh
NSString* const kShaKey = @"MGRModToolsSHA256";
NSString* const kNoticeOffKey = @"MGRModToolsNoticeOff";
constexpr NSUInteger kSha256HexLength = 64;
constexpr size_t kProblemsShown = 5;
constexpr size_t kErrorLinesShown = 6;
constexpr double kProgressPollSeconds = 0.1;
constexpr const char* kDownloadSize = "about 12 MB";
constexpr const char* kDitto = "/usr/bin/ditto";

NSString* ToNS(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()] ?: @""; }

struct Context {
  mgr_bundle::DataLayout layout;
  fs::path mods_root;
  mgr_modtools::Paths tools;
  std::string app_version;
};

Context CurrentContext() {
  Context context;
  context.layout = mgr_bundle::Layout(mgr_bundle::ActiveDataRoot());
  context.mods_root = mgr_bundle::ModsRoot(rex::cvar::GetFlagByName("mgr_mods_root"), context.layout);
  context.tools = mgr_modtools::PathsIn(context.layout.modtools);
  NSString* version = NSBundle.mainBundle.infoDictionary[@"CFBundleShortVersionString"];
  context.app_version = version ? version.UTF8String : MGR_BUILD_ID;
  return context;
}

struct Source {
  NSURL* url;
  std::string sha256;
};

std::optional<Source> DownloadSource() {
  const char* url = std::getenv(kUrlEnv);
  const char* sha = std::getenv(kShaEnv);
  if (url && *url && sha && *sha) return Source{[NSURL URLWithString:ToNS(url)], sha};
  NSDictionary* info = NSBundle.mainBundle.infoDictionary;
  NSString* plist_url = info[kUrlKey];
  NSString* plist_sha = info[kShaKey];
  if (![plist_url hasPrefix:@"https://"] || plist_sha.length != kSha256HexLength) return std::nullopt;
  return Source{[NSURL URLWithString:plist_url], plist_sha.lowercaseString.UTF8String};
}

NSModalResponse Ask(NSString* title, NSString* detail, NSArray<NSString*>* buttons,
                    NSAlertStyle style = NSAlertStyleInformational) {
  NSAlert* alert = [[NSAlert alloc] init];
  alert.alertStyle = style;
  alert.messageText = title;
  alert.informativeText = detail;
  for (NSString* button in buttons) [alert addButtonWithTitle:button];
  return [alert runModal];
}

void ShowProblem(NSString* title, NSString* detail) { Ask(title, detail, @[ @"OK" ], NSAlertStyleWarning); }

struct TaskResult {
  int status = -1;
  std::string out;
  std::string err;
};

std::string ToString(NSData* data) {
  return data ? std::string(static_cast<const char*>(data.bytes), data.length) : std::string();
}

// Runs a program to the end (background queue only). Both pipes are drained at
// once so a chatty stderr cannot block the child.
TaskResult RunTask(const fs::path& program, const std::vector<std::string>& args) {
  NSTask* task = [[NSTask alloc] init];
  task.executableURL = [NSURL fileURLWithPath:ToNS(program.string())];
  NSMutableArray<NSString*>* arguments = [NSMutableArray array];
  for (const auto& arg : args) [arguments addObject:ToNS(arg)];
  task.arguments = arguments;
  NSPipe* out = [NSPipe pipe];
  NSPipe* err = [NSPipe pipe];
  task.standardOutput = out;
  task.standardError = err;
  TaskResult result;
  NSError* error = nil;
  if (![task launchAndReturnError:&error]) {
    result.err = error.localizedDescription.UTF8String;
    return result;
  }
  __block NSData* err_data = nil;
  dispatch_group_t group = dispatch_group_create();
  dispatch_group_async(group, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
    err_data = [err.fileHandleForReading readDataToEndOfFile];
  });
  NSData* out_data = [out.fileHandleForReading readDataToEndOfFile];
  dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
  [task waitUntilExit];
  result.status = task.terminationStatus;
  result.out = ToString(out_data);
  result.err = ToString(err_data);
  return result;
}

std::string LastLines(const std::string& text, size_t count) {
  size_t start = text.size();
  while (start > 0 && (text[start - 1] == '\n' || text[start - 1] == ' ')) --start;
  const size_t end = start;
  for (size_t lines = 0; start > 0; --start)
    if (text[start - 1] == '\n' && ++lines == count) break;
  return text.substr(start, end - start);
}

// Checks and unpacks the downloaded zip, then swaps it in for the old tools, so
// a failure at any step leaves the previous state. Empty on success.
std::string InstallZip(const fs::path& zip, const Source& source, const Context& context) {
  const auto sha = mgr_modtools::Sha256Hex(zip);
  if (!sha || *sha != source.sha256) return "The download is damaged (its checksum does not match). Try again.";
  const fs::path dir = context.tools.dir;
  const fs::path staging = fs::path(dir).concat(".new");
  std::error_code ec;
  fs::remove_all(staging, ec);
  fs::create_directories(staging, ec);
  if (ec) return "Cannot create " + staging.string() + ": " + ec.message();
  const auto unzip = RunTask(kDitto, {"-x", "-k", zip.string(), staging.string()});
  if (unzip.status != 0) return "Cannot unpack the download: " + LastLines(unzip.err, kErrorLinesShown);
  if (!fs::is_regular_file(mgr_modtools::PathsIn(staging).executable, ec))
    return "The download does not contain the converter.";
  if (!mgr_files::ReplaceDir(staging, dir, ec))
    return "Cannot move the mod tools into " + dir.string() + ": " + ec.message();
  std::ofstream(context.tools.version_file) << context.app_version << '\n';
  return mgr_modtools::IsInstalled(context.tools, context.app_version) ? "" : "Cannot write the mod tools version.";
}

}  // namespace

// A small window with a status line, a bar and an optional Cancel button.
@interface MgrModToolsProgress : NSObject
@property(nonatomic, strong) NSWindow* window;
@property(nonatomic, strong) NSProgressIndicator* bar;
@property(nonatomic, copy) void (^onCancel)(void);
- (instancetype)initWithText:(NSString*)text cancellable:(BOOL)cancellable;
- (void)cancel:(id)sender;
- (void)close;
@end

@implementation MgrModToolsProgress
- (instancetype)initWithText:(NSString*)text cancellable:(BOOL)cancellable {
  if (!(self = [super init])) return nil;
  constexpr CGFloat kWidth = 360, kHeight = 110, kMargin = 20;
  _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, kWidth, kHeight)
                                        styleMask:NSWindowStyleMaskTitled
                                          backing:NSBackingStoreBuffered
                                            defer:NO];
  _window.title = @"Mod Tools";
  _window.releasedWhenClosed = NO;
  NSTextField* label = [NSTextField labelWithString:text];
  label.frame = NSMakeRect(kMargin, kHeight - 40, kWidth - 2 * kMargin, 20);
  _bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(kMargin, kHeight - 66, kWidth - 2 * kMargin, 16)];
  _bar.indeterminate = YES;
  _bar.minValue = 0;
  _bar.maxValue = 1;
  [_bar startAnimation:nil];
  [_window.contentView addSubview:label];
  [_window.contentView addSubview:_bar];
  if (cancellable) {
    NSButton* button = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancel:)];
    button.frame = NSMakeRect(kWidth - kMargin - 90, 8, 90, 28);
    [_window.contentView addSubview:button];
  }
  [_window center];
  [_window makeKeyAndOrderFront:nil];
  return self;
}
- (void)setFraction:(double)fraction {
  if (fraction <= 0) return;
  self.bar.indeterminate = NO;
  self.bar.doubleValue = fraction;
}
- (void)cancel:(id)sender {
  [(NSButton*)sender setEnabled:NO];
  if (self.onCancel) self.onCancel();
}
- (void)close {
  [self.window orderOut:nil];
}
@end

namespace {

void PickAndConvert(const Context& context);

// What to do once the mod tools are in place.
using AfterDownload = std::function<void(const Context&)>;

void ShowConversionResult(const TaskResult& result, const fs::path& input, const fs::path& out_dir) {
  NSString* name = ToNS(input.filename().empty() ? input.parent_path().filename().string()
                                                 : input.filename().string());
  std::string error;
  const auto report = mgr_mods::ReadModconvReport(out_dir / mgr_mods::kModconvReportFile, &error);
  const bool ran = result.status == mgr_modtools::kExitConverted || result.status == mgr_modtools::kExitSomeFailed;
  if (!ran || !report) {
    // out_dir is new (NewModFolder), so whatever the converter wrote before it
    // failed goes too; a partial mod would load on the next launch.
    std::error_code ec;
    fs::remove_all(out_dir, ec);
    const std::string detail = result.err.empty() ? error : LastLines(result.err, kErrorLinesShown);
    REXLOG_ERROR("Mod tools: converting {} failed ({}): {}", input.string(), result.status, detail);
    ShowProblem([NSString stringWithFormat:@"Could not convert %@", name], ToNS(detail));
    return;
  }
  NSString* title = result.status == mgr_modtools::kExitConverted
                        ? [NSString stringWithFormat:@"Converted %@", name]
                        : [NSString stringWithFormat:@"Converted %@ with problems", name];
  NSString* detail = [NSString
      stringWithFormat:@"%@\n\nSaved as %@ in the mods folder. Restart the game to load it; turn it off in Options > Mods.",
                       ToNS(mgr_modtools::ReportSummary(*report, kProblemsShown)),
                       ToNS(out_dir.filename().string())];
  if (Ask(title, detail, @[ @"OK", @"Show in Finder" ]) == NSAlertSecondButtonReturn) MgrRevealFolder(out_dir);
}

void Convert(const Context& context, const fs::path& input) {
  const fs::path out_dir = mgr_modtools::NewModFolder(context.mods_root, input);
  if (out_dir.empty()) {
    ShowProblem(@"Cannot create the mod folder", @"Every name for this mod is taken. Rename or remove some mods.");
    return;
  }
  std::error_code ec;
  fs::create_directories(out_dir, ec);
  if (ec) {
    ShowProblem(@"Cannot create the mod folder", ToNS(out_dir.string() + ": " + ec.message()));
    return;
  }
  NSString* text = [NSString stringWithFormat:@"Converting %@…", ToNS(out_dir.filename().string())];
  MgrModToolsProgress* progress = [[MgrModToolsProgress alloc] initWithText:text cancellable:NO];
  const auto args = mgr_modtools::ConverterArgs(input, out_dir, context.layout.game / "media");
  const fs::path program = context.tools.executable;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    const TaskResult result = RunTask(program, args);
    dispatch_async(dispatch_get_main_queue(), ^{
      [progress close];
      ShowConversionResult(result, input, out_dir);
    });
  });
}

bool IsPcSave(const fs::path& input) {
  NSString* extension = ToNS(input.extension().string()).lowercaseString;
  return [extension isEqualToString:@".sav"];
}

void PickAndConvert(const Context& context) {
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.message = @"Pick a PC mod: a mod folder, a .zip, a .dat or .dtt file, or a TexMod .tpf pack";
  panel.prompt = @"Convert";
  panel.canChooseFiles = YES;
  panel.canChooseDirectories = YES;
  panel.allowsMultipleSelection = NO;
  if ([panel runModal] != NSModalResponseOK || !panel.URL) return;
  const fs::path input = panel.URL.path.fileSystemRepresentation;
  if (IsPcSave(input)) {
    ShowProblem(@"PC saves are not converted here",
                @"Convert MGR.sav with tools/mods/mgr_modconv.py from a source checkout (see the README).");
    return;
  }
  Convert(context, input);
}

void Download(const Context& context, const Source& source, const AfterDownload& after) {
  NSString* text = [NSString stringWithFormat:@"Downloading the mod tools (%s)…", kDownloadSize];
  MgrModToolsProgress* progress = [[MgrModToolsProgress alloc] initWithText:text cancellable:YES];
  __block NSURLSessionDownloadTask* task = nil;
  task = [NSURLSession.sharedSession
      downloadTaskWithURL:source.url
        completionHandler:^(NSURL* location, NSURLResponse* response, NSError* error) {
          std::string problem;
          const auto* http = [response isKindOfClass:NSHTTPURLResponse.class] ? (NSHTTPURLResponse*)response : nil;
          if (error) {
            problem = error.code == NSURLErrorCancelled ? "" : error.localizedDescription.UTF8String;
          } else if (http && http.statusCode != 200) {
            problem = "The server answered " + std::to_string(http.statusCode) + ".";
          } else {
            problem = InstallZip(location.path.fileSystemRepresentation, source, context);  // before location goes
          }
          const bool cancelled = error && error.code == NSURLErrorCancelled;
          dispatch_async(dispatch_get_main_queue(), ^{
            [progress close];
            if (cancelled) return;
            if (!problem.empty()) {
              REXLOG_ERROR("Mod tools: download failed: {}", problem);
              ShowProblem(@"Could not get the mod tools", ToNS(problem));
              return;
            }
            REXLOG_INFO("Mod tools: installed {} in {}", context.app_version, context.tools.dir.string());
            after(context);
          });
        }];
  progress.onCancel = ^{ [task cancel]; };
  [NSTimer scheduledTimerWithTimeInterval:kProgressPollSeconds
                                  repeats:YES
                                    block:^(NSTimer* timer) {
                                      if (!progress.window.visible) return [timer invalidate];
                                      [progress setFraction:task.progress.fractionCompleted];
                                    }];
  [task resume];
}

void OfferDownload(const Context& context, const AfterDownload& after = PickAndConvert) {
  const auto source = DownloadSource();
  if (!source) {
    ShowProblem(@"This build has no mod tools download",
                @"Convert PC mods with tools/mods/mgr_modconv.py from a source checkout (needs Python 3 and numpy).");
    return;
  }
  NSString* detail = [NSString
      stringWithFormat:@"The mod tools are an optional download (%s). The game, your saves and settings are not touched.",
                       kDownloadSize];
  if (Ask(@"Converting PC mods needs the mod tools", detail, @[ @"Download", @"Cancel" ]) == NSAlertFirstButtonReturn)
    Download(context, *source, after);
}

void ShowInstalled(const fs::path& out_dir) {
  NSString* title = [NSString stringWithFormat:@"Installed %@", ToNS(out_dir.filename().string())];
  NSString* detail = @"Restart the game to load it; turn it off in Options > Mods.";
  if (Ask(title, detail, @[ @"OK", @"Show in Finder" ]) == NSAlertSecondButtonReturn)
    MgrRevealFolder(out_dir);
}

void CopyModFolder(const Context& context, const fs::path& input) {
  const fs::path out_dir = mgr_modtools::NewModFolder(context.mods_root, input);
  if (out_dir.empty()) {
    ShowProblem(@"Cannot create the mod folder",
                @"Every name for this mod is taken. Rename or remove some mods.");
    return;
  }
  std::error_code reserve_ec;  // keeps a second drop of the same name from taking this folder
  fs::create_directories(out_dir, reserve_ec);
  if (reserve_ec) {
    ShowProblem(@"Cannot create the mod folder",
                ToNS(out_dir.string() + ": " + reserve_ec.message()));
    return;
  }
  NSString* text = [NSString stringWithFormat:@"Copying %@…", ToNS(out_dir.filename().string())];
  MgrModToolsProgress* progress = [[MgrModToolsProgress alloc] initWithText:text cancellable:NO];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    std::string error;
    const bool copied = mgr_modtools::InstallModFolder(input, out_dir, &error);
    dispatch_async(dispatch_get_main_queue(), ^{
      [progress close];
      if (copied) return ShowInstalled(out_dir);
      std::error_code release_ec;
      fs::remove(out_dir, release_ec);  // drops the reservation; a real mod folder is never empty
      REXLOG_ERROR("Mods: copying {} failed: {}", input.string(), error);
      ShowProblem(@"Could not install the mod", ToNS(error));
    });
  });
}

void ConvertDropped(const Context& context, const fs::path& input) {
  if (mgr_modtools::IsInstalled(context.tools, context.app_version)) return Convert(context, input);
  OfferDownload(context, [input](const Context& ready) { Convert(ready, input); });
}

void HandleDrop(const Context& context, const fs::path& input, mgr_modtools::DropKind kind) {
  switch (kind) {
    case mgr_modtools::DropKind::kModFolder: return CopyModFolder(context, input);
    case mgr_modtools::DropKind::kConvert: return ConvertDropped(context, input);
    case mgr_modtools::DropKind::kPcSave:
      return ShowProblem(@"PC saves are not converted here",
                         @"Convert MGR.sav with tools/mods/mgr_modconv.py from a source checkout "
                         @"(see the README).");
    case mgr_modtools::DropKind::kUnsupported:
      return ShowProblem(@"This is not a mod the game can load",
                         @"Drop a mod folder, a .zip, a .dat or .dtt file, or a TexMod .tpf pack.");
  }
}

// Classifying walks the dropped folder, so it stays off the main thread.
void InstallDropped(const fs::path& input) {
  const Context context = CurrentContext();
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    const auto kind = mgr_modtools::ClassifyDrop(input);
    dispatch_async(dispatch_get_main_queue(), ^{
      HandleDrop(context, input, kind);
    });
  });
}

}  // namespace

void MgrConvertPcMod() {
  const Context context = CurrentContext();
  if (mgr_modtools::IsInstalled(context.tools, context.app_version))
    PickAndConvert(context);
  else
    OfferDownload(context);
}

void MgrInstallDroppedMod(const std::filesystem::path& input) {
  const fs::path dropped = input;
  // Not from inside the event handler: the dialogs run their own event loop.
  dispatch_async(dispatch_get_main_queue(), ^{
    InstallDropped(dropped);
  });
}

void MgrRevealModsFolder() {
  const Context context = CurrentContext();
  NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
  const bool notice = !mgr_modtools::IsInstalled(context.tools, context.app_version) &&
                      ![defaults boolForKey:kNoticeOffKey] && DownloadSource().has_value();
  if (notice) {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Mods made for the PC game need converting";
    alert.informativeText = [NSString
        stringWithFormat:@"Convert PC Mod… in this menu does it. The first time, it downloads the mod tools (%s).",
                         kDownloadSize];
    [alert addButtonWithTitle:@"Open Mods Folder"];
    [alert addButtonWithTitle:@"Convert a PC Mod…"];
    alert.showsSuppressionButton = YES;
    alert.suppressionButton.title = @"Don't show this again";
    const NSModalResponse choice = [alert runModal];
    if (alert.suppressionButton.state == NSControlStateValueOn) [defaults setBool:YES forKey:kNoticeOffKey];
    if (choice == NSAlertSecondButtonReturn) return OfferDownload(context);
  }
  MgrRevealFolder(context.mods_root);
}
