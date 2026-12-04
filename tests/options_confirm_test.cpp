// Checks for mgr_options_confirm (src/mgr_options_confirm.h).
#include "mgr_options_confirm.h"

#include <cassert>
#include <chrono>
#include <cstdio>

using mgr_options_confirm::Changed;
using mgr_options_confirm::Confirm;
using mgr_options_confirm::Settings;
using namespace std::chrono_literals;

int main() {
  const auto t0 = Confirm::Clock::time_point{} + 100s;
  const Settings before{{"mgr_vsync", "true"}, {"mgr_msaa", "4"}};

  // Only values that differ are reported, with the old value.
  assert(Changed(before, before).empty());
  const Settings changed = Changed(before, {{"mgr_vsync", "false"}, {"mgr_msaa", "4"}});
  assert((changed == Settings{{"mgr_vsync", "true"}}));

  // Nothing changed: no prompt.
  Confirm c;
  assert(!c.Open({}, t0) && !c.Pending() && c.SecondsLeft(t0) == 0 && !c.Expired(t0 + 60s));

  // Countdown, with Keep selected at first.
  assert(c.Open(changed, t0) && c.KeepSelected() && c.SecondsLeft(t0) == 15);
  assert(c.SecondsLeft(t0 + 500ms) == 15 && c.SecondsLeft(t0 + 14100ms) == 1);
  assert(!c.Expired(t0 + 14s) && c.Expired(t0 + 15s));
  c.Select(false);
  assert(!c.KeepSelected());
  assert(c.Revert() == changed && !c.Pending() && c.Revert().empty());

  // A new prompt starts with Keep selected again; Keep leaves nothing to undo.
  assert(c.Open(changed, t0) && c.KeepSelected());
  c.Keep();
  assert(!c.Pending() && c.Revert().empty());
  std::puts("options_confirm: ok");
  return 0;
}
