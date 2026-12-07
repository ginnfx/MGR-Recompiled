#include "mgr_toast.h"

#include <imgui.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_icon_cache.h>
#include <rex/ui/overlay/achievement_notification.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

#include "mgr_achievement_list.h"
#include "mgr_confirm_popup.h"
#include "mgr_image_mac.h"
#if MGR_NATIVE_RENDERER
#include "native/mgr_native.h"
#endif

namespace {

std::mutex g_host_mutex;

#if MGR_NATIVE_RENDERER
using Clock = std::chrono::steady_clock;

constexpr float kToastSeconds = 4.5f;  // the SDK toast's time on screen
constexpr size_t kMaxQueued = 32;      // a save import can unlock many achievements at once
constexpr size_t kDrawerZOrder = 32;
// Above the game's keyboard driver (0) and ImGui's collector (64), so list
// keys never reach the game while the list is open.
constexpr size_t kListInputZOrder = 66;
constexpr const char* kListBind = "bind_mgr_achievements";
// Scrolling, in the list's 720p units.
constexpr float kScrollStep = 60.0f;
constexpr float kScrollPage = 400.0f;
constexpr float kScrollPerDetent = 60.0f;
// The setup screen's font (assets/setup/fonts, bundled), baked once at a size
// that stays sharp up to 1440p and scaled from there.
constexpr float kFontBakeSize = 36.0f;

ImFont* LoadSetupFont(ImFontAtlas* atlas, const char* file) {
  const auto path = mgr_image::AssetDir("setup") / "fonts" / file;
  ImFont* font = std::filesystem::exists(path)
                     ? atlas->AddFontFromFileTTF(path.c_str(), kFontBakeSize)
                     : nullptr;
  if (!font) {
    std::fprintf(stderr, "[mgr-toast] font missing: %s\n", path.c_str());
    ImFontConfig cfg;
    cfg.SizePixels = kFontBakeSize;
    font = atlas->AddFontDefault(&cfg);
  }
  // The drawer uploads the atlas once: never bake new sizes later.
  font->Flags |= ImFontFlags_LockBakedSizes;
  return font;
}

// The drawers outlive the dialog base that registers with them: as the first
// base of ToastHost they are built before it and destroyed after it.
struct ToastDrawers {
  explicit ToastDrawers(rex::ui::Window* window) : immediate(mgrn::MgrNativeCreateOverlayDrawer()) {
    imgui =
        std::make_unique<rex::ui::ImGuiDrawer>(window, kDrawerZOrder, [this](ImFontAtlas* atlas) {
          fonts.strong = LoadSetupFont(atlas, "IBMPlexSansCondensed-Medium.ttf");
          fonts.plain = LoadSetupFont(atlas, "IBMPlexSansCondensed-Regular.ttf");
        });
    imgui->SetPresenterAndImmediateDrawer(nullptr, immediate.get());
  }

  std::unique_ptr<rex::ui::ImmediateDrawer> immediate;
  std::unique_ptr<rex::ui::ImGuiDrawer> imgui;
  MgrOverlayFonts fonts;
};

class ToastHost;
ToastHost* g_host = nullptr;  // guarded by g_host_mutex

class ToastHost final : private ToastDrawers,
                        public rex::ui::AchievementNotificationDialog,
                        private rex::ui::WindowInputListener {
 public:
  explicit ToastHost(rex::ui::Window* window)
      : ToastDrawers(window),
        AchievementNotificationDialog(imgui.get()),
        window_(window),
        icons_(immediate.get(), rex::Runtime::instance()) {
    // The drawer runs on the presenting thread and takes no ImGui input:
    // window events (UI thread) must not reach it. The list reads its keys
    // through this host's own listener instead.
    window->RemoveInputListener(imgui.get());
    mgrn::MgrNativeSetGameOverlay(imgui.get(),
                                  [gate = gate_] { return gate->load(std::memory_order_acquire); });
    rex::ui::RegisterBind(kListBind, "F7", "Toggle the achievements list",
                          [] { MgrToggleAchievementList(); });
    std::lock_guard lock(g_host_mutex);
    g_host = this;
  }

  ~ToastHost() override {
    rex::ui::UnregisterBind(kListBind);
    {
      std::lock_guard lock(g_host_mutex);
      if (g_host == this) g_host = nullptr;
    }
    if (IsListOpen()) window_->RemoveInputListener(this);
    if (!mgrn::MgrNativeClearGameOverlay())
      std::fprintf(stderr, "[mgr-toast] renderer busy at shutdown; overlay disabled only\n");
  }

  // Any thread (achievement unlocks arrive on guest threads).
  void Push(const rex::system::AchievementEvent& event) override {
    const auto& a = event.achievement;
    Queue({{"Achievement unlocked", std::to_string(a.gamerscore) + "G - " + a.label}, a});
  }

  void Show(MgrToast toast) { Queue({std::move(toast), std::nullopt}); }

  void SetConfirm(const MgrConfirmView* view) {
    std::lock_guard lock(mutex_);
    confirm_ = view ? std::optional<MgrConfirmView>(*view) : std::nullopt;
    UpdateGateLocked();
  }

  // UI thread.
  void ToggleList() {
    bool open = false;
    {
      std::lock_guard lock(mutex_);
      list_open_ = !list_open_;
      open = list_open_;
      scroll_ = 0.0f;
      max_scroll_ = 0.0f;
      UpdateGateLocked();
    }
    if (open)
      window_->AddInputListener(this, kListInputZOrder);
    else
      window_->RemoveInputListener(this);
  }

 protected:
  // Presenting thread, only while the gate is open.
  void OnDraw(ImGuiIO& io) override {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    // A font that failed to load falls back to ImGui's default instead of crashing the first draw.
    if (!fonts.strong) fonts.strong = ImGui::GetFont();
    if (!fonts.plain) fonts.plain = ImGui::GetFont();
    if (IsListOpen()) DrawList(dl, io.DisplaySize);
    if (const auto confirm = Confirm()) MgrDrawConfirmPopup(dl, io.DisplaySize, fonts, *confirm);
    DrawToast(dl, io.DisplaySize);
  }

 private:
  struct Pending {
    MgrToast toast;
    std::optional<rex::system::AchievementInfo> achievement;  // for its icon
    std::optional<Clock::time_point> shown_at;
  };

  void Queue(Pending pending) {
    std::lock_guard lock(mutex_);
    if (queue_.size() >= kMaxQueued) {
      std::fprintf(stderr, "[mgr-toast] queue full, dropped: %s\n", pending.toast.text.c_str());
      return;
    }
    queue_.push_back(std::move(pending));
    UpdateGateLocked();
  }

  void UpdateGateLocked() {
    gate_->store(list_open_ || confirm_ || !queue_.empty(), std::memory_order_release);
  }

  std::optional<MgrConfirmView> Confirm() {
    std::lock_guard lock(mutex_);
    return confirm_;
  }

  bool IsListOpen() {
    std::lock_guard lock(mutex_);
    return list_open_;
  }

  // The toast to show now and its age; drops expired ones.
  std::optional<Pending> Front(float& age) {
    const auto now = Clock::now();
    std::lock_guard lock(mutex_);
    while (!queue_.empty()) {
      auto& front = queue_.front();
      if (!front.shown_at) front.shown_at = now;
      age = std::chrono::duration<float>(now - *front.shown_at).count();
      if (age < kToastSeconds) return front;
      queue_.pop_front();
    }
    UpdateGateLocked();
    return std::nullopt;
  }

  void DrawToast(ImDrawList* dl, ImVec2 display) {
    float age = 0.0f;
    const auto pending = Front(age);
    if (!pending) return;
    MgrToastView view{pending->toast.title, pending->toast.text, nullptr, age, kToastSeconds};
    if (pending->achievement) view.icon = icons_.GetIcon(*pending->achievement);
    MgrDrawToast(dl, display, fonts, view);
  }

  void DrawList(ImDrawList* dl, ImVec2 display) {
    auto* runtime = rex::Runtime::instance();
    auto* kernel = runtime ? runtime->kernel_state() : nullptr;
    if (!kernel) return;
    const auto& manager = kernel->achievements();
    const auto achievements = manager.ListAchievements();
    std::vector<MgrAchievementRow> rows;
    rows.reserve(achievements.size());
    for (const auto& a : achievements)
      rows.push_back({&a, manager.IsUnlocked(a.id), icons_.GetIcon(a)});
    float scroll = 0.0f;
    {
      std::lock_guard lock(mutex_);
      scroll = scroll_;
    }
    const float max_scroll = MgrDrawAchievementList(dl, display, fonts, rows, scroll);
    std::lock_guard lock(mutex_);
    max_scroll_ = max_scroll;
    scroll_ = std::min(scroll_, max_scroll_);
  }

  // UI thread, while the list is open.
  void Scroll(float delta) {
    std::lock_guard lock(mutex_);
    scroll_ = std::clamp(scroll_ + delta, 0.0f, max_scroll_);
  }

  static std::optional<float> ScrollFor(rex::ui::VirtualKey key) {
    using rex::ui::VirtualKey;
    switch (key) {
      case VirtualKey::kUp: return -kScrollStep;
      case VirtualKey::kDown: return kScrollStep;
      case VirtualKey::kPrior: return -kScrollPage;
      case VirtualKey::kNext: return kScrollPage;
      default: return std::nullopt;
    }
  }

  void OnKeyDown(rex::ui::KeyEvent& e) override {
    if (e.virtual_key() == rex::ui::VirtualKey::kEscape) {
      e.set_handled(true);
      ToggleList();
      return;
    }
    const auto delta = ScrollFor(e.virtual_key());
    if (!delta) return;
    Scroll(*delta);
    e.set_handled(true);
  }

  void OnKeyUp(rex::ui::KeyEvent& e) override {
    if (ScrollFor(e.virtual_key())) e.set_handled(true);
  }

  void OnMouseWheel(rex::ui::MouseEvent& e) override {
    Scroll(-float(e.scroll_y()) / float(rex::ui::MouseEvent::kScrollPerDetent) * kScrollPerDetent);
    e.set_handled(true);
  }

  rex::ui::Window* window_;
  rex::ui::AchievementIconCache icons_;  // presenting thread only
  std::mutex mutex_;
  std::deque<Pending> queue_;  // guarded by mutex_
  bool list_open_ = false;     // guarded by mutex_
  std::optional<MgrConfirmView> confirm_;  // guarded by mutex_
  float scroll_ = 0.0f;        // guarded by mutex_
  float max_scroll_ = 0.0f;    // guarded by mutex_
  // Read by the overlay gate on every present; shared so the gate never
  // reaches into a destroyed host.
  std::shared_ptr<std::atomic<bool>> gate_ = std::make_shared<std::atomic<bool>>(false);
};
#endif  // MGR_NATIVE_RENDERER

}  // namespace

bool MgrShowToast(MgrToast toast) {
#if MGR_NATIVE_RENDERER
  std::lock_guard lock(g_host_mutex);
  if (!g_host) return false;
  g_host->Show(std::move(toast));
  return true;
#else
  (void)toast;
  return false;
#endif
}

bool MgrSetConfirmPopup(const MgrConfirmView* view) {
#if MGR_NATIVE_RENDERER
  std::lock_guard lock(g_host_mutex);
  if (!g_host) return false;
  g_host->SetConfirm(view);
  return true;
#else
  (void)view;
  return false;
#endif
}

void MgrToggleAchievementList() {
#if MGR_NATIVE_RENDERER
  std::lock_guard lock(g_host_mutex);
  if (g_host) g_host->ToggleList();
#endif
}

std::unique_ptr<rex::ui::AchievementNotificationDialog> MgrCreateToastHost(
    rex::ui::Window* window) {
#if MGR_NATIVE_RENDERER
  if (!window || !mgrn::NativeRendererActive()) return nullptr;
  return std::make_unique<ToastHost>(window);
#else
  (void)window;
  return nullptr;
#endif
}
