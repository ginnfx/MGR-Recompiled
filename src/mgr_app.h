// mgr - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/rex_app.h>
#include "mgr_key_capture.h"
#include "mgr_game_addresses.h"
#include "mgr_title_update.h"
#include "mgr_mods.h"
#include "mgr_modtools_mac.h"
#include "mgr_background.h"
#include "mgr_save_backup.h"
#include "mgr_crash_export.h"
#include "mgr_cursor_release_mac.h"
#include "mgr_save_backup_mac.h"

#include <crt_externs.h>
#include <unistd.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/input/input_system.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_notification.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/presenter.h>
#include <rex/ui/window_listener.h>

#include "mgr_bundle_paths.h"
#include "mgr_dlc.h"
#include "mgr_first_run.h"
#include "mgr_game_install.h"
#include "mgr_options_dialog.h"
#include "mgr_pc_game.h"
#include "mgr_settings.h"
#include "mgr_setup.h"
#include "mgr_setup_ui.h"
#include "mgr_setup_wizard.h"
#include "mgr_game_options.h"
#include "mgr_native_options.h"
#include "mgr_menu_fonts.h"
#include "mgr_test_script.h"
#include "mgr_toast.h"
#include "mgr_updater.h"
#if MGR_NATIVE_RENDERER
#include "native/mgr_native.h"
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>

// Per-frame timing log (mgr_perf.cpp); an empty directory means the profiler's default.
void MgrStartSessionLog(const char* build, const std::filesystem::path& directory = {});
bool MgrFrametimeLogEnabled();
void MgrPromptDeviceInstall();               // mgr_prompt_device.cpp
void MgrPromptDeviceUninstall();
void MgrApplySettings();                     // mgr_settings.cpp
void MgrStopSessionLog();
void MgrTestUnlockInstall();  // mgr_test_unlock.cpp

class MgrApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<MgrApp>(new MgrApp(ctx, "mgr",
        PPCImageConfig));
  }

 protected:
  // Same as the bundle's CFBundleName (scripts/package-macos.sh).
  static constexpr const char* kWindowTitle = "MGR Recompiled";

  // MGR options feed the GPU/runtime cvars before the plugin loads.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    // A fresh .app has no mgr.toml or run.sh flags: use the renderer the
    // project ships (native) and the Xenos plugin for the Xenos option.
    if (bundle_layout_) {
      if (rex::cvar::GetFlagSource("mgr_renderer") == rex::cvar::Source::kDefault)
        rex::cvar::SetFlagByName("mgr_renderer", "native");
      if (config.gpu_plugin.empty()) config.gpu_plugin = "xenos";
      ApplyFirstRunGraphics();
    }
#if MGR_NATIVE_RENDERER
    mgrn::MgrNativeConfigure(config);
#else
    (void)config;
#endif
    // Menu repaint ownership is session state, never a boot-time preference.
    rex::cvar::SetFlagByName("imgui_guest_paced", "false");
    if (rex::cvar::GetFlagSource("mnk_mode") == rex::cvar::Source::kDefault)
      rex::cvar::SetFlagByName("mnk_mode", "true");
    // DLC the player installed counts as owned (the SDK default grants none).
    if (rex::cvar::GetFlagSource("license_mask") == rex::cvar::Source::kDefault)
      rex::cvar::SetFlagByName("license_mask", "4294967295");
    MgrApplySettings();
  }

  // First launch (no mgr.toml yet): resolution and anti-aliasing sized to the
  // GPU instead of the game's 720p. Saved with the first Options change.
  void ApplyFirstRunGraphics() {
    std::error_code error;
    if (std::filesystem::exists(config_path_, error)) return;
    const int cores = mgr_first_run::GpuCoreCount();
    const auto graphics = mgr_first_run::PickGraphics(cores);
    if (rex::cvar::GetFlagSource("mgr_resolution_scale") == rex::cvar::Source::kDefault)
      rex::cvar::SetFlagByName("mgr_resolution_scale", graphics.resolution_scale);
    if (graphics.msaa > 0 && rex::cvar::GetFlagSource("mgr_msaa") == rex::cvar::Source::kDefault)
      rex::cvar::SetFlagByName("mgr_msaa", std::to_string(graphics.msaa));
    std::fprintf(stderr, "[mgr] first run: %d GPU cores, scale %s, msaa %d\n", cores,
                 graphics.resolution_scale, graphics.msaa);
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    // mgr_bundle::kDataRootEnv gives a dev build the packaged app's data
    // layout (and setup), for testing the first-run flow.
    if (const char* root = std::getenv(mgr_bundle::kDataRootEnv); root && *root)
      ApplyBundlePaths(paths, root);
    else if (mgr_bundle::IsAppBundle(rex::filesystem::GetExecutableFolder()))
      ApplyBundlePaths(paths, mgr_bundle::ActiveDataRoot());
    setup_reason_ = SetupReasonFor(paths);
    // Diagnostic: MGR_CONFIG_PATH=<file> replaces <exe dir>/mgr.toml, so test
    // runs never read or save the user's configuration.
    if (const char* config = std::getenv("MGR_CONFIG_PATH"); config && *config)
      paths.config_path = config;
    config_path_ = paths.config_path;
    MgrTestScriptSetSaveHandler([path = config_path_] { MgrSaveConfig(path); });
    BackUpSaves(paths.user_data_root);
    game_root_ = paths.game_data_root;
#if MGR_GAME_VERSION == MGR_GAME_V4
    if (mgr_install::HasStrayPatchFile(game_root_)) {
      // A packaged app has no console to show a message in, so move the patch
      // aside and boot the disc game instead of quitting with no explanation.
      std::error_code ec;
      const auto stray = game_root_ / "default.xexp";
      auto aside = stray;
      aside += ".ignored";
      std::filesystem::rename(stray, aside, ec);
      std::fprintf(stderr,
                   "[mgr] %s is a title update patch next to the disc executable; %s "
                   "(title update 4 installs to game-tu4 through setup).\n",
                   stray.c_str(),
                   ec ? "it could not be moved aside" : "moved it to default.xexp.ignored");
      if (ec) std::exit(EXIT_FAILURE);
    }
#endif
  }

  void OnConfigureLogging(rex::LogConfig& config) override {
    if (bundle_layout_) config.log_dir = bundle_layout_->logs;
    mgr_crash_export::SetLogsDir(config.log_dir);
  }

  // The packaged app installs the player's game files on first launch, when
  // they fail the quick check, or when Option is held. Dev runs and an
  // explicit --game_data_root never see setup. The native renderer draws the
  // full-window ImGui setup; the Xenos renderer falls back to AppKit dialogs.
  std::optional<rex::PathConfig> OnFinalizePaths(
      const rex::PathConfig& defaults, std::function<void(rex::PathConfig)> resume) override {
    if (!setup_reason_) return defaults;
    // Setup only runs for the bundle layout; the game folder may be on another drive.
    const auto data_root = bundle_root_;
    auto finish = [this, defaults, data_root, resume = std::move(resume)](bool installed) {
      // Title update 4 added just now: continue in the TU4 build (and back).
      if (installed) SwitchBuildIfNeeded(data_root);
      // Setup may have moved the game ("Change Location"): the defaults were
      // computed before it wrote game-location, so rebuild the game paths.
      rex::PathConfig paths = defaults;
      if (installed) {
        bundle_layout_ = mgr_bundle::Layout(data_root);
        if (rex::cvar::GetFlagSource("game_data_root") == rex::cvar::Source::kDefault) {
#if MGR_GAME_VERSION == MGR_GAME_TU4
          paths.game_data_root = mgr_install::TitleUpdateGameRoot(data_root);
#else
          paths.game_data_root = bundle_layout_->game;
#endif
          game_root_ = paths.game_data_root;
        }
      }
      if (installed || mgr_install::IsInstalled(bundle_layout_->game))
        resume(paths);
      else
        app_context().QuitFromUIThread();
    };
    MgrStartUpdater();  // also during setup, so a fixed installer reaches players
#if MGR_NATIVE_RENDERER
    if (StartSetupOverlay()) {
      MgrShowSetupWizard(setup_imgui_.get(), setup_immediate_.get(), {data_root}, *setup_reason_,
                         [this, finish](bool installed) {
                           // Called mid-draw: leave the overlay path first.
                           app_context().CallInUIThreadDeferred([this, finish, installed] {
                             mgrn::MgrNativeStopOverlayOnly();
                             setup_imgui_.reset();
                             setup_immediate_.reset();
                             finish(installed);
                           });
                         });
      return std::nullopt;
    }
#endif
    MgrRunSetup(data_root, *setup_reason_, std::move(finish));
    return std::nullopt;
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override {
    if (std::getenv("MGR_DEVELOPER_UI")) MgrConfigureMenuFonts(atlas, game_root_);
  }

  // The SDK titles the window "<app name> [rexglue-...]" right before opening it;
  // players see the app's own name instead. GetName() stays "mgr" because it also
  // names the config file, user folder and log.
  bool SetupPresentation() override {
    if (!ReXApp::SetupPresentation()) return false;
    if (window()) window()->SetTitle(kWindowTitle);
    return true;
  }

  // Native guest Options owns settings access; F2 is a developer fallback.
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override { InstallGameUi(drawer); }

#if MGR_NATIVE_RENDERER
  // The native renderer has no SDK presenter, so ReXApp never builds overlays
  // or calls OnCreateDialogs; its device and the game UI come up here, after
  // the runtime exists and before the guest main thread starts.
  void OnPreLaunchModule() override {
    if (!mgrn::NativeRendererActive()) return;
    if (!mgrn::MgrNativeStart(window())) {
      app_context().QuitFromUIThread();
      return;
    }
    InstallGameUi(nullptr);
  }

  // The SDK toast needs its ImGui drawer, which the native renderer never
  // makes (its version returns nullptr): the toast host draws on the game's
  // presents instead, and also shows the achievements list (F7). The SDK
  // calls this on the UI thread before OnPreLaunchModule and owns the result.
  std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog()
      override {
    if (!mgrn::NativeRendererActive()) return rex::ReXApp::CreateAchievementNotificationDialog();
    auto host = MgrCreateToastHost(window());
    if (!host) return host;
    MgrAddAchievementsMenuItem();
    // An update found during play shows as a toast, since Sparkle's window
    // would steal focus from a fullscreen game.
    MgrSetUpdateNotice([](const std::string& version) {
      MgrShowToast({"Update available", "Version " + version + ", install it from the app menu"});
    });
    return host;
  }
#endif

 private:
  // Before the game reads its saves: put back a chosen backup, then copy them.
  void BackUpSaves(const std::filesystem::path& user_root) {
    user_root_ = user_root;
    if (user_root.empty()) return;
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H.%M.%S", &local);
    const bool restore_asked =
        std::filesystem::exists(mgr_backup::BackupsDir(user_root) / mgr_backup::kRestoreRequest);
    const bool restored =
        mgr_backup::RestoreIfRequested(user_root, std::string(stamp) + "_before_restore");
    if (restored) std::fprintf(stderr, "[mgr-backup] saves restored\n");
    if (restore_asked)
      save_notice_ = restored ? MgrSaveNotice::kRestored : MgrSaveNotice::kRestoreFailed;
    if (!mgr_backup::BackUp(user_root, stamp)) {
      std::fprintf(stderr, "[mgr-backup] the saves were not backed up\n");
      if (save_notice_ == MgrSaveNotice::kNone) save_notice_ = MgrSaveNotice::kBackupFailed;
    }
  }

  // Files and folders dragged onto the game window are installed as mods.
  struct ModDropListener : rex::ui::WindowListener {
    void OnFileDrop(rex::ui::FileDropEvent& event) override {
      MgrInstallDroppedMod(event.filename());
    }
  };

  // Packages setup collected (the app's data folder), or MGR_DLC_DIR for dev runs.
  std::filesystem::path DlcPendingDir() const {
    if (const char* dir = std::getenv("MGR_DLC_DIR"); dir && *dir) return dir;
    return bundle_layout_ ? bundle_layout_->dlc : std::filesystem::path{};
  }

#if MGR_NATIVE_RENDERER
  // The native renderer loads a GPU plugin without a presenter, so the SDK
  // makes no ImGui drawer; setup brings its own on the plume device and drops
  // it once the game takes over.
  bool StartSetupOverlay() {
    if (!mgrn::NativeRendererActive()) return false;
    MgrTestHideWindowIfRequested();  // MGR_TEST_HIDDEN setup checks stay off the desktop
    setup_immediate_ = mgrn::MgrNativeCreateOverlayDrawer();
    setup_imgui_ = std::make_unique<rex::ui::ImGuiDrawer>(
        window(), 64, [](ImFontAtlas* atlas) { mgr_setup_ui::LoadFonts(atlas); });
    setup_imgui_->SetPresenterAndImmediateDrawer(nullptr, setup_immediate_.get());
    if (mgrn::MgrNativeStartOverlayOnly(window(), setup_imgui_.get(), app_context())) return true;
    setup_imgui_.reset();
    setup_immediate_.reset();
    return false;
  }
#endif

  // Setup shows when the bundle's game folder fails the quick check, or when
  // Option is held. Not for dev runs or an explicit --game_data_root.
  // The TU4 build reads game-tu4, which links the same disc files: both builds
  // check the disc install in game/.
  std::optional<MgrSetupReason> SetupReasonFor(const rex::PathConfig& paths) const {
    if (!bundle_layout_) return std::nullopt;
    const auto& game = bundle_layout_->game;
    const bool bundle_game = paths.game_data_root == game ||
                             paths.game_data_root == mgr_install::TitleUpdateGameRoot(bundle_root_);
    if (!bundle_game) return std::nullopt;
    const bool installed = mgr_install::IsInstalled(game);
    if (installed) {
      if (MgrAddContentRequested()) return MgrSetupReason::kAddContent;
      if (!MgrSetupRequested()) return std::nullopt;
      return MgrSetupReason::kRequested;
    }
    return std::filesystem::exists(game) ? MgrSetupReason::kDamaged : MgrSetupReason::kFirstRun;
  }

  // A crash between the two renames of an install swap leaves game.old and no
  // game/: put the old copy back instead of sending the player to setup.
  static void RecoverInterruptedInstall(const std::filesystem::path& game) {
    std::error_code ec;
    auto old = game;
    old += ".old";
    if (std::filesystem::exists(game, ec) || !mgr_install::IsInstalled(old)) return;
    std::filesystem::rename(old, game, ec);
    std::fprintf(stderr, "[mgr] restored %s from an interrupted install: %s\n", game.c_str(),
                 ec ? ec.message().c_str() : "ok");
  }

  // The .app bundle is read-only: defaults move to Application Support, while
  // an explicit --flag or REX_* value still wins (#383: mgr.toml loads later).
  void ApplyBundlePaths(rex::PathConfig& paths, const std::filesystem::path& root) {
    bundle_root_ = root;
    bundle_layout_ = mgr_bundle::Layout(root);
    RecoverInterruptedInstall(bundle_layout_->game);
    const auto is_default = [](const char* name) {
      return rex::cvar::GetFlagSource(name) == rex::cvar::Source::kDefault;
    };
    if (is_default("game_data_root")) paths.game_data_root = bundle_layout_->game;
#if MGR_GAME_VERSION == MGR_GAME_TU4
    // The TU4 build runs from game-tu4 (disc files + default.xexp), update: = its update/.
    if (is_default("game_data_root")) paths.game_data_root = mgr_install::TitleUpdateGameRoot(root);
    if (is_default("update_data_root")) paths.update_data_root = mgr_install::TitleUpdateDataRoot(root);
#endif
    // Dev/test: MGR_INSTALL_TITLE_UPDATE=<package> installs title update 4 into
    // this data root (as the setup's DLC step does) before the build check.
    if (const char* tu = std::getenv("MGR_INSTALL_TITLE_UPDATE"); tu && *tu) {
      const auto result = mgr_install::InstallTitleUpdate(tu, root);
      std::fprintf(stderr, "[mgr] title update install: %s\n", result.ok ? "ok" : result.error.c_str());
    }
    // The Steam PC version chosen in setup: its own executable runs the game (Option opens setup instead).
    if (mgr_pc::IsChosen(root) && !MgrSetupRequested()) mgr_pc::Launch();
    SwitchBuildIfNeeded(root);
    if (is_default("user_data_root")) paths.user_data_root = bundle_layout_->user;
    if (is_default("cache_root")) paths.cache_root = bundle_layout_->cache;
    paths.config_path = bundle_layout_->config;
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error)
      std::fprintf(stderr, "[mgr] cannot create %s: %s\n", root.c_str(), error.message().c_str());
  }

  // mgr_mods_root, or mods/ beside the installed game in the packaged app.
  std::filesystem::path ModsRoot() const {
    const std::string configured = rex::cvar::GetFlagByName("mgr_mods_root");
    if (bundle_layout_) return mgr_bundle::ModsRoot(configured, *bundle_layout_);
    return configured;
  }

  // The .app ships the disc build (mgr) and the title update 4 build (mgr_tu4).
  // Each hands over to the other when the installed files call for it: TU4
  // when game-tu4 is installed, the disc build otherwise.
  static void SwitchBuildIfNeeded(const std::filesystem::path& data_root) {
    const bool want_tu4 = mgr_install::IsTitleUpdateInstalled(data_root);
    const bool is_tu4 = MGR_GAME_VERSION == MGR_GAME_TU4;
    if (want_tu4 == is_tu4) return;
    const auto sibling = rex::filesystem::GetExecutableFolder() / (want_tu4 ? "mgr_tu4" : "mgr");
    std::error_code ec;
    if (!std::filesystem::is_regular_file(sibling, ec)) {
      std::fprintf(stderr, "[mgr] %s build missing (%s); staying on this build\n",
                   want_tu4 ? "title update 4" : "disc", sibling.c_str());
      return;
    }
    char** argv = *_NSGetArgv();
    argv[0] = const_cast<char*>(sibling.c_str());
    execv(sibling.c_str(), argv);
    std::fprintf(stderr, "[mgr] could not start %s\n", sibling.c_str());
  }

  // drawer is null without SDK overlays (native renderer): no F2 dialog then.
  void InstallGameUi(rex::ui::ImGuiDrawer* drawer) {
    MgrTestScriptAttachWindow();  // the window has just opened
    MgrKeyCaptureAttach(window());  // Options > Controls
    MgrStartUpdater();
    MgrShowSaveNotice(save_notice_);
    MgrInstallMouseCapture();  // cursor stays free until the player clicks the game
    static MgrBackgroundListener background_listener;  // outlives the window
    window()->AddListener(&background_listener);
    if (bundle_layout_) {
      MgrAddContentMenuItem();
      MgrAddSaveBackupMenuItem(user_root_);
      static ModDropListener drop_listener;  // outlives the window
      window()->AddListener(&drop_listener);
    }
    // Cvar callbacks may originate off the UI thread. The weak token prevents
    // queued resize work from accessing this app after shutdown.
    const std::weak_ptr<uint8_t> alive = settings_callbacks_alive_;
    auto* ui_context = &app_context();
    rex::cvar::RegisterChangeCallback(
        "mgr_output_resolution", [this, alive, ui_context](std::string_view, std::string_view) {
          if (alive.expired()) return;
          ui_context->CallInUIThread([this, alive] {
            if (!alive.expired()) MgrApplyOutputResolution(window());
          });
        });
    MgrApplyOutputResolution(window());
    // mgr_settings maps mgr_vsync to the allowed present mode; only a new
    // swapchain picks it up, and a reconnect recreates it at the same size.
    rex::cvar::RegisterChangeCallback(
        "mgr_vsync", [this, alive, ui_context](std::string_view, std::string_view) {
          if (alive.expired()) return;
          ui_context->CallInUIThread([this, alive] {
            if (alive.expired()) return;
            auto* gs = runtime() ? runtime()->graphics_system() : nullptr;
            if (auto* presenter = gs ? gs->presenter() : nullptr) presenter->OnSurfaceResizeFromUIThread();
          });
        });
    MgrGameOptionsInstall();
    MgrTestUnlockInstall();
    MgrNativeOptionsConfigure(config_path_);
    // The retail Options lifecycle owns normal settings access. The legacy
    // host dialog is available only when explicitly enabling developer tools.
    if (!drawer || !std::getenv("MGR_DEVELOPER_UI")) return;
    rex::ui::RegisterBind("bind_mgr_options", "F2", "Toggle MGR options", [this, drawer] {
      if (options_dialog_) {
        options_dialog_.reset();
        return;
      }
      auto* input = runtime() ? static_cast<rex::input::InputSystem*>(runtime()->input_system())
                              : nullptr;
      options_dialog_ = std::make_unique<MgrOptionsDialog>(drawer, input, config_path_, window());
    });
  }

 protected:
  void OnWindowPixelSizeChanged(uint32_t, uint32_t) override {
    MgrApplyOutputResolution(window());
  }

  // Diagnostic: MGR_CAPTURE_DIR=<dir> dumps the guest frontbuffer as PPM
  // every CAPTURE_INTERVAL. Pattern from XDanfr/RaymanOriginsRecomp
  // rex/src/rayman_app.h (c1bf7b9), with a joined thread instead of detached.
  void OnPostSetup() override {
    std::fprintf(stderr,
        "[mgr-build] %s runtime_menu_pacing=%s nonblocking_present=%s frame_rate=%s "
        "internal_scale=%s precision=%s output=%s\n",
        MGR_BUILD_ID, rex::cvar::GetFlagInfo("imgui_guest_paced") ? "available" : "MISSING",
        rex::cvar::GetFlagByName("vulkan_nonblocking_guest_present").c_str(),
        rex::cvar::GetFlagByName("mgr_frame_rate").c_str(),
        rex::cvar::GetFlagByName("mgr_resolution_scale").c_str(),
        rex::cvar::GetFlagByName("mgr_render_target_precision").c_str(),
        rex::cvar::GetFlagByName("vulkan_output_resolution").c_str());
    DumpGuestImageIfRequested();
    MgrInstallPendingDlc(DlcPendingDir());
    MgrModsSetup(runtime()->file_system(), game_root_, ModsRoot());
    MgrPromptDeviceInstall();
    const char* perf_log = std::getenv("MGR_PERF_LOG");
    if (perf_log && perf_log[0] == '1')
      MgrStartSessionLog(MGR_BUILD_ID);
    else if (MgrFrametimeLogEnabled())
      MgrStartSessionLog(MGR_BUILD_ID, (bundle_layout_ ? bundle_layout_->logs
                                                       : rex::filesystem::GetExecutableFolder()) /
                                           "frametimes");
    const char* dir = std::getenv("MGR_CAPTURE_DIR");
    if (!dir || !*dir) return;
    capture_thread_ = std::jthread(
        [this, out_dir = std::string(dir)](std::stop_token stop) {
          CaptureLoop(stop, out_dir);
        });
  }

  void OnShutdown() override {
    settings_callbacks_alive_.reset();
    MgrPromptDeviceUninstall();
    rex::ui::UnregisterBind("bind_mgr_options");  // its callback captures this
    MgrGameOptionsUninstall();
    game_options_dialog_.reset();
    options_dialog_.reset();
    MgrStopSessionLog();
#if MGR_NATIVE_RENDERER
    mgrn::MgrNativeShutdown();
#endif
    capture_thread_.request_stop();
    if (capture_thread_.joinable()) capture_thread_.join();
  }

 private:
  static constexpr uint32_t IMAGE_BASE = mgr::game::kImageBase;
  static constexpr uint32_t IMAGE_END = mgr::game::kImageEnd;

  // Diagnostic: MGR_DUMP_IMAGE=<file> writes the loaded (decrypted,
  // decompressed) guest image for offline function-boundary analysis.
  void DumpGuestImageIfRequested() {
    const char* path = std::getenv("MGR_DUMP_IMAGE");
    if (!path || !*path || !runtime()) return;
    FILE* f = std::fopen(path, "wb");
    if (!f) {
      std::fprintf(stderr, "[mgr-dump] cannot open %s\n", path);
      return;
    }
    const uint8_t* base = runtime()->virtual_membase() + IMAGE_BASE;
    size_t written = std::fwrite(base, 1, IMAGE_END - IMAGE_BASE, f);
    std::fclose(f);
    std::fprintf(stderr, "[mgr-dump] wrote %zu bytes to %s\n", written, path);
  }

  static constexpr auto CAPTURE_INTERVAL = std::chrono::seconds(10);
  static constexpr auto CAPTURE_POLL = std::chrono::milliseconds(200);
  static constexpr auto SCRIPTED_CAPTURE_POLL = std::chrono::milliseconds(5);

  void CaptureLoop(std::stop_token stop, const std::string& out_dir) {
    if (MgrTestScriptActive()) return ScriptedCaptureLoop(stop, out_dir);
    int index = 0;
    auto next = std::chrono::steady_clock::now() + CAPTURE_INTERVAL;
    while (!stop.stop_requested()) {
      std::this_thread::sleep_for(CAPTURE_POLL);
      if (std::chrono::steady_clock::now() < next) continue;
      next += CAPTURE_INTERVAL;
      rex::ui::RawImage image;
      if (!CaptureFrame(image)) {
        std::fprintf(stderr, "[mgr-capture] no guest output yet\n");
        continue;
      }
      WritePpm(out_dir + "/frame_" + std::to_string(index++) + ".ppm", image);
    }
  }

  // MGR_TEST_SCRIPT "capture" events write <out_dir>/<name>-<frame>.ppm.
  void ScriptedCaptureLoop(std::stop_token stop, const std::string& out_dir) {
    std::string name;
    while (!stop.stop_requested()) {
      if (!MgrTestScriptTakeCapture(name)) {
        std::this_thread::sleep_for(SCRIPTED_CAPTURE_POLL);
        continue;
      }
      rex::ui::RawImage image;
      if (CaptureFrame(image)) {
        WritePpm(out_dir + "/" + name + ".ppm", image);
      } else {
        std::fprintf(stderr, "[mgr-capture] %s: no guest output yet\n", name.c_str());
      }
      MgrTestScriptCaptureDone();
    }
  }

  // The guest frame from the SDK presenter, or the native renderer's present.
  bool CaptureFrame(rex::ui::RawImage& image) {
#if MGR_NATIVE_RENDERER
    if (mgrn::NativeRendererActive()) return mgrn::MgrNativeCapture(image);
#endif
    auto* gs = runtime() ? runtime()->graphics_system() : nullptr;
    auto* presenter = gs ? gs->presenter() : nullptr;
    return presenter && presenter->CaptureGuestOutput(image);
  }

  static void WritePpm(const std::string& path, const rex::ui::RawImage& image) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
      std::fprintf(stderr, "[mgr-capture] cannot open %s\n", path.c_str());
      return;
    }
    std::fprintf(f, "P6\n%u %u\n255\n", image.width, image.height);
    for (uint32_t y = 0; y < image.height; ++y) {
      const uint8_t* row = image.data.data() + y * image.stride;
      for (uint32_t x = 0; x < image.width; ++x) std::fwrite(row + x * 4, 1, 3, f);
    }
    std::fclose(f);
    std::fprintf(stderr, "[mgr-capture] wrote %s (%ux%u)\n", path.c_str(), image.width,
                 image.height);
  }

  std::jthread capture_thread_;
  std::filesystem::path config_path_;
  std::filesystem::path user_root_;
  MgrSaveNotice save_notice_ = MgrSaveNotice::kNone;  // shown once the window is up
  std::filesystem::path game_root_;
  std::optional<mgr_bundle::DataLayout> bundle_layout_;
  std::filesystem::path bundle_root_;  // the data folder bundle_layout_ was made from
  std::optional<MgrSetupReason> setup_reason_;
  std::unique_ptr<rex::ui::ImmediateDrawer> setup_immediate_;
  std::unique_ptr<rex::ui::ImGuiDrawer> setup_imgui_;
  std::unique_ptr<MgrOptionsDialog> options_dialog_;
  std::unique_ptr<MgrOptionsDialog> game_options_dialog_;
  std::shared_ptr<uint8_t> settings_callbacks_alive_ = std::make_shared<uint8_t>(0);
};
