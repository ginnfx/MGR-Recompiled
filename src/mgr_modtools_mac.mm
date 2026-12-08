// AppKit side of the optional mod tools (compiled with ARC). Alerts and panels
// run on the main thread; the download check, unzip and conversion run on a
// background queue and report back to the main thread.
#include "mgr_modtools_mac.h"

#import <AppKit/AppKit.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "mgr_bundle_paths.h"
#include "mgr_mods_report.h"
#include "mgr_modtools.h"
#include "mgr_safe_files.h"
#include "mgr_save_backup.h"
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

constexpr const char* kDamagedDownload = "The download is damaged (its checksum does not match). "
                                         "Try again; if it keeps failing, unzip the "
                                         "mod tools zip from the GitHub release into the modtools "
                                         "folder yourself (see the README, Mods).";
constexpr int kDownloadAttempts = 2;  // a one-off bad download is retried once without asking

// Checks and unpacks the downloaded zip, then swaps it in for the old tools, so
// a failure at any step leaves the previous state. Empty on success.
std::string InstallZip(const fs::path& zip, const Source& source, const Context& context) {
  const auto sha = mgr_modtools::Sha256Hex(zip);
  if (!sha || *sha != source.sha256) {
    std::error_code size_ec;
    REXLOG_ERROR("Mod tools: checksum mismatch: got {} bytes, sha256 {}, wanted {}",
                 fs::file_size(zip, size_ec), sha.value_or("unreadable"), source.sha256);
    return kDamagedDownload;
  }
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
@property(nonatomic, strong) NSTextField* label;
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
  _label = [NSTextField labelWithString:text];
  _label.frame = NSMakeRect(kMargin, kHeight - 40, kWidth - 2 * kMargin, 20);
  _bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(kMargin, kHeight - 66, kWidth - 2 * kMargin, 16)];
  _bar.indeterminate = YES;
  _bar.minValue = 0;
  _bar.maxValue = 1;
  [_bar startAnimation:nil];
  [_window.contentView addSubview:_label];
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

constexpr const char* kStagingFolder = "convert-tmp";
constexpr const char* kSaveKind = "save";
constexpr const char* kTexmodKind = "texmod";
constexpr const char* kTexmodNote =
    "\n\nTextures are scaled to the 360 game's sizes, so an HD pack will not look sharper.";
NSString* const kLastFolderKey = @"MGRModToolsLastFolder";
constexpr const char* kSaveBackupSuffix = "_pc-save";

// One finished conversion, ready to show.
struct Outcome {
  fs::path input;
  bool ok = false;
  bool is_save = false;
  std::string line;    // "name: what happened", for a batch
  std::string title;   // the dialog title for a single conversion
  std::string detail;  // the dialog body for a single conversion
  fs::path out_dir;    // the new mod folder; empty for a save or a failure
};

std::string InputName(const fs::path& input) {
  return input.filename().empty() ? input.parent_path().filename().string()
                                  : input.filename().string();
}

Outcome Failed(const fs::path& input, std::string detail) {
  constexpr std::string_view kToolPrefix = "mgr_modconv: ";
  if (detail.starts_with(kToolPrefix)) detail.erase(0, kToolPrefix.size());
  const std::string name = InputName(input);
  REXLOG_ERROR("Mod tools: converting {} failed: {}", input.string(), detail);
  return {input,  false, false, name + ": not converted, " + detail, "Could not convert " + name,
          detail, {}};
}

fs::path StagingFolder(const Context& context) {
  static std::atomic<unsigned> counter{0};
  return context.layout.modtools.parent_path() / kStagingFolder /
         (std::to_string(getpid()) + "-" + std::to_string(counter++));
}

std::string SaveBackupName() {
  char stamp[32];
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H.%M.%S", &local);
  return std::string(stamp) + kSaveBackupSuffix;
}

// Moves the finished tree to `to`, which is absent or an empty folder. Copies when a rename cannot.
bool MoveTree(const fs::path& from, const fs::path& to, std::string* error) {
  std::error_code ec;
  fs::rename(from, to, ec);
  if (ec) {
    ec.clear();
    fs::copy(from, to, fs::copy_options::recursive, ec);
  }
  if (ec) *error = to.string() + ": " + ec.message();
  return !ec;
}

std::string SummaryOf(const mgr_mods::ModconvReport& report) {
  return mgr_modtools::ReportSummary(report, kProblemsShown);
}

std::string BatchLine(const std::string& name, const mgr_mods::ModconvReport& report,
                      const char* what) {
  const int problems = report.failed + report.partial;
  return name + ": " + what +
         (problems > 0 ? " with " + std::to_string(problems) + " problems" : "");
}

// A converted save is staged as a backup and restored at the next launch, before the game reads its
// saves: the running game cannot write over it, and the current saves are backed up first.
Outcome InstallSave(const Context& context, const fs::path& input, const fs::path& staging,
                    const mgr_mods::ModconvReport& report) {
  const std::string name = InputName(input);
  const std::string backup = SaveBackupName();
  std::error_code ec;
  fs::remove(staging / mgr_mods::kModconvReportFile, ec);
  fs::create_directories(mgr_backup::BackupsDir(context.layout.user), ec);
  std::string error;
  if (!MoveTree(staging, mgr_backup::BackupsDir(context.layout.user) / backup, &error))
    return Failed(input, error);
  if (!mgr_backup::RequestRestore(context.layout.user, backup))
    return Failed(input, "the save held nothing the game can load (all three slots empty?)");
  const std::string detail = SummaryOf(report) +
                             "\n\nQuit the game and open it again to load this save. Your current "
                             "saves are backed up first; "
                             "Restore Save Backup… in the app menu puts them back.";
  return {input,  true, true, BatchLine(name, report, "save ready"), "Converted " + name,
          detail, {}};
}

Outcome InstallMod(const Context& context, const fs::path& input, const fs::path& staging,
                   const mgr_mods::ModconvReport& report) {
  const std::string name = InputName(input);
  const fs::path out_dir = mgr_modtools::NewModFolder(context.mods_root, input);
  if (out_dir.empty())
    return Failed(input, "every name for this mod is taken. Rename or remove some mods.");
  std::error_code ec;
  fs::create_directories(out_dir, ec);  // reserves the name
  std::string error;
  if (ec || !MoveTree(staging, out_dir, &error)) {
    fs::remove_all(out_dir, ec);
    return Failed(input, ec ? out_dir.string() + ": " + ec.message() : error);
  }
  const bool clean = report.failed == 0 && report.partial == 0;
  const std::string detail =
      SummaryOf(report) + (report.input_kind == kTexmodKind ? kTexmodNote : "") + "\n\nSaved as " +
      out_dir.filename().string() +
      " in the mods folder. Restart the game to load it; turn it off in Options > Mods.";
  return {input,
          true,
          false,
          BatchLine(name, report, "converted"),
          "Converted " + name + (clean ? "" : " with problems"),
          detail,
          out_dir};
}

// Background queue only. Converts into a staging folder, then files the result by what the
// converter says it read: a save goes to the save backups, anything else becomes a mod folder. A
// failure leaves nothing behind, since a partial mod would load on the next launch.
Outcome ConvertOne(const Context& context, const fs::path& input) {
  const fs::path staging = StagingFolder(context);
  std::error_code ec;
  fs::create_directories(staging, ec);
  const auto args = mgr_modtools::ConverterArgs(input, staging, context.layout.game / "media");
  const TaskResult result = RunTask(context.tools.executable, args);
  std::string error;
  const auto report = mgr_mods::ReadModconvReport(staging / mgr_mods::kModconvReportFile, &error);
  const bool ran = result.status == mgr_modtools::kExitConverted ||
                   result.status == mgr_modtools::kExitSomeFailed;
  Outcome outcome;
  if (!ran || !report) {
    outcome = Failed(input, result.err.empty() ? error : LastLines(result.err, kErrorLinesShown));
  } else if (report->input_kind == kSaveKind) {
    outcome = InstallSave(context, input, staging, *report);
  } else {
    outcome = InstallMod(context, input, staging, *report);
  }
  fs::remove_all(staging, ec);
  return outcome;
}

void ShowOutcomes(const std::vector<Outcome>& outcomes, const fs::path& mods_root) {
  const bool any_save =
      std::any_of(outcomes.begin(), outcomes.end(), [](const Outcome& o) { return o.is_save; });
  if (outcomes.size() == 1) {
    const Outcome& one = outcomes.front();
    if (!one.ok) return ShowProblem(ToNS(one.title), ToNS(one.detail));
    const bool reveal = !one.out_dir.empty();
    const auto answer =
        Ask(ToNS(one.title), ToNS(one.detail), reveal ? @[ @"OK", @"Show in Finder" ] : @[ @"OK" ]);
    if (reveal && answer == NSAlertSecondButtonReturn) MgrRevealFolder(one.out_dir);
    return;
  }
  const size_t done = size_t(
      std::count_if(outcomes.begin(), outcomes.end(), [](const Outcome& o) { return o.ok; }));
  std::string lines;
  for (const Outcome& outcome : outcomes) lines += (lines.empty() ? "" : "\n") + outcome.line;
  lines += "\n\nEach mod folder has a modconv-report.json with the details.";
  if (any_save)
    lines += "\nQuit the game and open it again to load the converted save.";
  else
    lines += "\nRestart the game to load them; turn them off in Options > Mods.";
  NSString* title = [NSString stringWithFormat:@"Converted %zu of %zu", done, outcomes.size()];
  const auto style = done == outcomes.size() ? NSAlertStyleInformational : NSAlertStyleWarning;
  if (Ask(title, ToNS(lines), @[ @"OK", @"Show Mods Folder" ], style) == NSAlertSecondButtonReturn)
    MgrRevealFolder(mods_root);
}

// Converts each input in turn behind one progress window, then shows one result.
void ConvertAll(const Context& context, const std::vector<fs::path>& inputs) {
  if (inputs.empty()) return;
  MgrModToolsProgress* progress = [[MgrModToolsProgress alloc] initWithText:@"Converting…"
                                                                cancellable:NO];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    std::vector<Outcome> outcomes;
    for (size_t n = 0; n < inputs.size(); ++n) {
      NSString* text = [NSString stringWithFormat:@"Converting %zu of %zu: %@…", n + 1,
                                                  inputs.size(), ToNS(InputName(inputs[n]))];
      dispatch_async(dispatch_get_main_queue(), ^{
        progress.label.stringValue = text;
      });
      outcomes.push_back(ConvertOne(context, inputs[n]));
    }
    dispatch_async(dispatch_get_main_queue(), ^{
      [progress close];
      ShowOutcomes(outcomes, context.mods_root);
    });
  });
}

void PickAndConvert(const Context& context) {
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.message =
      @"Pick PC mods or saves: mod folders, .zip, .dat or .dtt files, TexMod .tpf packs, MGR.sav. "
      @"A folder of packs converts every pack in it";
  panel.prompt = @"Convert";
  panel.canChooseFiles = YES;
  panel.canChooseDirectories = YES;
  panel.allowsMultipleSelection = YES;
  NSString* last = [NSUserDefaults.standardUserDefaults stringForKey:kLastFolderKey];
  const BOOL last_exists = last && [NSFileManager.defaultManager fileExistsAtPath:last];
  panel.directoryURL = last_exists
                           ? [NSURL fileURLWithPath:last isDirectory:YES]
                           : [NSFileManager.defaultManager URLsForDirectory:NSDownloadsDirectory
                                                                  inDomains:NSUserDomainMask]
                                 .firstObject;
  if ([panel runModal] != NSModalResponseOK || panel.URLs.count == 0) return;
  [NSUserDefaults.standardUserDefaults setObject:panel.URL.URLByDeletingLastPathComponent.path
                                          forKey:kLastFolderKey];
  std::vector<fs::path> picked;
  for (NSURL* url in panel.URLs) picked.emplace_back(url.path.fileSystemRepresentation);
  // Walking a picked folder stays off the main thread.
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    std::vector<fs::path> inputs;
    for (const fs::path& path : picked)
      for (fs::path& input : mgr_modtools::ExpandPicked(path)) inputs.push_back(std::move(input));
    dispatch_async(dispatch_get_main_queue(), ^{
      ConvertAll(context, inputs);
    });
  });
}

void Download(const Context& context, const Source& source, const AfterDownload& after,
              int attempt = 1) {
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
            REXLOG_ERROR("Mod tools: {} answered {}", source.url.absoluteString.UTF8String,
                         (int)http.statusCode);
            problem = "The server answered " + std::to_string(http.statusCode) + ".";
          } else {
            problem = InstallZip(location.path.fileSystemRepresentation, source, context);  // before location goes
          }
          const bool cancelled = error && error.code == NSURLErrorCancelled;
          dispatch_async(dispatch_get_main_queue(), ^{
            [progress close];
            if (cancelled) return;
            if (problem == kDamagedDownload && attempt < kDownloadAttempts) {
              REXLOG_WARN("Mod tools: retrying the download");
              return Download(context, source, after, attempt + 1);
            }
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

void ConvertDropped(const Context& context, const std::vector<fs::path>& inputs) {
  if (mgr_modtools::IsInstalled(context.tools, context.app_version))
    return ConvertAll(context, inputs);
  OfferDownload(context, [inputs](const Context& ready) { ConvertAll(ready, inputs); });
}

constexpr double kDropGatherSeconds = 0.3;  // dropping several files delivers one event per file
constexpr size_t kNamesShown = 3;

// What a drop holds: ready mod folders to copy, packs and saves to convert, and the rest.
struct DropPlan {
  std::vector<fs::path> folders, converts, unsupported;
};

// Classifying walks the dropped folders, so this stays off the main thread.
DropPlan PlanDrop(const std::vector<fs::path>& dropped) {
  using mgr_modtools::DropKind;
  DropPlan plan;
  for (const fs::path& input : dropped) {
    switch (mgr_modtools::ClassifyDrop(input)) {
      case DropKind::kModFolder: plan.folders.push_back(input); continue;
      case DropKind::kConvert:
      case DropKind::kPcSave: plan.converts.push_back(input); continue;
      case DropKind::kUnsupported: break;
    }
    // A folder of packs is not a mod itself: it converts every pack inside.
    const auto packs = mgr_modtools::ExpandPicked(input);
    if (!packs.empty() && packs.front() != input)
      plan.converts.insert(plan.converts.end(), packs.begin(), packs.end());
    else
      plan.unsupported.push_back(input);
  }
  return plan;
}

void ShowUnsupported(const std::vector<fs::path>& items) {
  std::string names;
  for (size_t i = 0; i < items.size() && i < kNamesShown; ++i)
    names += (i ? ", " : "") + InputName(items[i]);
  if (items.size() > kNamesShown)
    names += " and " + std::to_string(items.size() - kNamesShown) + " more";
  ShowProblem(@"Not something the game can load",
              ToNS(names + "\n\nDrop a mod folder, .zip, .dat or .dtt, a TexMod .tpf, a PC save, "
                           "or a folder of packs."));
}

void InstallDropped(std::vector<fs::path> dropped) {
  const Context context = CurrentContext();
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    const DropPlan plan = PlanDrop(dropped);
    dispatch_async(dispatch_get_main_queue(), ^{
      for (const fs::path& folder : plan.folders) CopyModFolder(context, folder);
      if (!plan.converts.empty()) ConvertDropped(context, plan.converts);
      if (!plan.unsupported.empty()) ShowUnsupported(plan.unsupported);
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
  static std::vector<fs::path> gathered;  // main thread only
  const fs::path dropped = input;
  // Not from inside the event handler: the dialogs run their own event loop.
  dispatch_async(dispatch_get_main_queue(), ^{
    const bool first = gathered.empty();
    gathered.push_back(dropped);
    if (!first) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(kDropGatherSeconds * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                     InstallDropped(std::exchange(gathered, {}));
                   });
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
