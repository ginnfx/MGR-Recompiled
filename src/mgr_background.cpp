#include "mgr_background.h"

#include <rex/cvar.h>
#include <rex/system/kernel_state.h>

#include <cstdio>

REXCVAR_DEFINE_BOOL(mgr_pause_in_background, true, "MGR/Game",
                    "Pause the game while another app is in front");
REXCVAR_DEFINE_BOOL(mgr_mute_in_background, true, "MGR/Game",
                    "Mute the sound while another app is in front");

namespace {
constexpr uint32_t kNotificationSystemUi = 0x9;  // XN_SYS_UI, data = shown

bool NotifySystemUi(bool shown) {
  auto* kernel = REX_KERNEL_STATE();
  if (!kernel) return false;
  kernel->BroadcastNotification(kNotificationSystemUi, shown);
  std::fprintf(stderr, "[mgr] system overlay %s\n", shown ? "shown" : "hidden");
  return true;
}

void LogMute() {
  std::fprintf(stderr, "[mgr] audio_mute %s\n", rex::cvar::GetFlagByName("audio_mute").c_str());
}
}  // namespace

void MgrBackgroundListener::OnLostFocus(rex::ui::UISetupEvent&) {
  if (REXCVAR_GET(mgr_pause_in_background) && !paused_) paused_ = NotifySystemUi(true);
  // A player who muted the game stays muted when they come back.
  if (REXCVAR_GET(mgr_mute_in_background) && !muted_ &&
      rex::cvar::GetFlagByName("audio_mute") == "false")
    muted_ = rex::cvar::SetFlagByName("audio_mute", "true");
  LogMute();
}

void MgrBackgroundListener::OnGotFocus(rex::ui::UISetupEvent&) {
  if (paused_) paused_ = !NotifySystemUi(false);
  if (muted_) muted_ = !rex::cvar::SetFlagByName("audio_mute", "false");
  LogMute();
}
