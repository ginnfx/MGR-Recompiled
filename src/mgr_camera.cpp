// FOV scale and HUD hide for 4B4E080A / 0.0.0.4 and TU4. The FOV scale is applied inside the
// perspective hooks of mgr_aspect.cpp (main 16:9 view only, never shadow maps). The HUD hide
// skips ordering-table render callbacks of the HUD layers in the OT executor (mgr_postfx.cpp).
#include "mgr_camera.h"

#include "mgr_game_addresses.h"

#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(mgr_fov_percent, 100, "MGR/Game",
                     "Field of view scale in percent of the game's own (50..200). Larger sees "
                     "more of the room; applies to the main view, including culling");
REXCVAR_DEFINE_BOOL(mgr_hide_hud, false, "MGR/Game",
                    "Hide the HUD (health, fuel, prompts) for screenshots");
REXCVAR_DEFINE_INT32(
    mgr_hud_ot_priority, 101, "MGR/Game",
    "Ordering-table priority (0..127) from which mgr_hide_hud skips render callbacks");

REXCVAR_DEFINE_STRING(mgr_hud_hide_extra, "", "MGR/Debug",
                      "Research: more 2D layers for mgr_hide_hud, as class@priority hex pairs "
                      "(\"821EC658@50\" = class 821EC658 at priority 0x50)");

namespace {

constexpr uint32_t kOtSpriteThunk = mgr::game::kOtSpriteThunk;
constexpr uint32_t kOtHudGlowClass = mgr::game::kOtHudGlowClass;
constexpr uint32_t kHudGlowPriority = 98;
constexpr size_t kMaxLoggedLayers = 64;

// Render thread only: set by the executor before it walks a frame's list.
bool menu_open = false;

struct ExtraLayer {
  uint32_t object_class;
  uint32_t priority;
};

// Parses mgr_hud_hide_extra again only when its text changes.
const std::vector<ExtraLayer>& ExtraLayers() {
  static std::string parsed_text;
  static std::vector<ExtraLayer> layers;
  const std::string text = REXCVAR_GET(mgr_hud_hide_extra);
  if (text == parsed_text) return layers;
  parsed_text = text;
  layers.clear();
  const char* cursor = text.c_str();
  while (*cursor) {
    char* end = nullptr;
    const unsigned long object_class = std::strtoul(cursor, &end, 16);
    if (end == cursor || *end != '@') break;
    cursor = end + 1;
    const unsigned long priority = std::strtoul(cursor, &end, 16);
    if (end == cursor) break;
    layers.push_back({uint32_t(object_class), uint32_t(priority)});
    cursor = *end ? end + 1 : end;
  }
  return layers;
}

bool IsHudGlow(uint32_t priority, uint32_t callback, uint32_t object_class) {
  if (callback != kOtSpriteThunk || !object_class) return false;
  if (object_class == kOtHudGlowClass && priority == kHudGlowPriority) return true;
  for (const ExtraLayer& extra : ExtraLayers())
    if (extra.object_class == object_class && extra.priority == priority) return true;
  return false;
}

void LogHiddenLayer(uint32_t layer, uint32_t priority, uint32_t object_class) {
  static std::mutex mutex;
  static std::set<uint64_t> seen;
  std::lock_guard lock(mutex);
  const uint64_t key = (uint64_t(object_class) << 16) | (layer << 8) | (priority & 0xFF);
  if (seen.size() < kMaxLoggedLayers && seen.insert(key).second)
    REXLOG_INFO("[hud-hide] skipping layer {} priority {} class {:08X}", layer, priority,
                object_class);
}

}  // namespace

int MgrFovPercent() { return REXCVAR_GET(mgr_fov_percent); }

bool MgrHudHideActive() { return REXCVAR_GET(mgr_hide_hud); }

void MgrHudSetMenuOpen(bool open) {
  if (open == menu_open) return;
  menu_open = open;
  if (REXCVAR_GET(mgr_hide_hud))
    REXLOG_INFO("[hud-hide] menu {}: HUD hide {}", open ? "open" : "closed",
                open ? "paused" : "active");
}

bool MgrHudCallbackHidden(uint32_t layer, uint32_t priority, uint32_t callback, uint32_t vtable) {
  // A menu draws through the same 2D layers as the HUD, so nothing is hidden
  // while one is open (pause, options, the weapon wheel); the game does not
  // draw the HUD under its menus anyway.
  if (!REXCVAR_GET(mgr_hide_hud) || menu_open) return false;
  const bool hud_layer = int(priority) >= REXCVAR_GET(mgr_hud_ot_priority);
  if (!hud_layer && !IsHudGlow(priority, callback, vtable)) return false;
  LogHiddenLayer(layer, priority, vtable);
  return true;
}
