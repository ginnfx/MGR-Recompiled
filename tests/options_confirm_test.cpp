// Checks for mgr_options_confirm::Confirm (src/mgr_options_confirm.h).
#include "mgr_options_confirm.h"

#include <cassert>
#include <chrono>
#include <cstdio>

using mgr_options_confirm::Confirm;
using mgr_options_confirm::NeedsConfirm;
using namespace std::chrono_literals;

int main() {
  const auto t0 = Confirm::Clock::time_point{} + 100s;

  // Which rows ask for confirmation.
  assert(NeedsConfirm("fullscreen") && NeedsConfirm("mgr_frame_rate") && NeedsConfirm("mgr_msaa"));
  assert(!NeedsConfirm("mgr_bloom") && !NeedsConfirm(""));

  // Countdown and timeout revert.
  Confirm c;
  assert(!c.Pending() && c.SecondsLeft(t0) == 0);
  c.Begin("mgr_vsync", "true", t0);
  assert(c.Pending() && c.SecondsLeft(t0) == 15);
  assert(c.SecondsLeft(t0 + 500ms) == 15 && c.SecondsLeft(t0 + 14100ms) == 1);
  assert(!c.Expired(t0 + 14s));
  const auto expired = c.Expired(t0 + 15s);
  assert(expired && expired->key == "mgr_vsync" && expired->old_value == "true" && !c.Pending());

  // Changing the same row again restarts the clock but keeps the first value.
  c.Begin("mgr_frame_rate", "60", t0);
  c.Begin("mgr_frame_rate", "120", t0 + 10s);
  assert(!c.Expired(t0 + 20s) && c.SecondsLeft(t0 + 20s) == 5);
  const auto reverted = c.Revert();
  assert(reverted && reverted->old_value == "60" && !c.Pending());

  // Keep ends the countdown with nothing to undo.
  c.Begin("fullscreen", "false", t0);
  c.Keep();
  assert(!c.Pending() && !c.Expired(t0 + 60s) && !c.Revert());
  std::puts("options_confirm: ok");
  return 0;
}
