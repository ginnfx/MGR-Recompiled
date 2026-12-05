// Checks for mgr_frame_pace (src/mgr_frame_pace.h).
#include "mgr_frame_pace.h"

#include <cassert>
#include <cstdio>

using namespace mgr_frame_pace;
using std::chrono::milliseconds;

int main() {
  // Choices to guest refresh and host cap.
  assert(RateFor("60", 120).original && RateFor("bogus", 120).original);
  const Rate thirty = RateFor("30", 120);
  assert(!thirty.original && thirty.refresh_hz == 60 && thirty.cap_hz == 30);
  const Rate hundred = RateFor("120", 60);
  assert(hundred.refresh_hz == 120 && hundred.cap_hz == 120);
  assert(RateFor("display", 120).cap_hz == 120 && RateFor("display", 144).refresh_hz == 144);
  assert(RateFor("display", 60).original && RateFor("display", 0).original);
  assert(RateFor("display", 500).refresh_hz == kMaxRefreshHz);
  // Custom rates: below 60 keep the game's 60 Hz timing and cap the host;
  // above 60 run the guest at that rate. Out of range falls back to 60.
  const Rate forty = RateFor("40", 120);
  assert(!forty.original && forty.refresh_hz == 60 && forty.cap_hz == 40);
  const Rate fifty = RateFor("50", 60);
  assert(fifty.refresh_hz == 60 && fifty.cap_hz == 50);
  const Rate ninety = RateFor("90", 60);
  assert(ninety.refresh_hz == 90 && ninety.cap_hz == 90 && !ninety.original);
  assert(RateFor("144", 60).refresh_hz == 144);
  assert(RateFor("29", 60).original && RateFor("241", 60).original && RateFor("4x", 60).original);
  assert(RateFor("", 60).original && RateFor("60", 120).cap_hz == 0);
  const Rate unlocked = RateFor("unlocked", 60);
  assert(unlocked.refresh_hz == kMaxRefreshHz && unlocked.cap_hz == 0 && !unlocked.original);

  // Frames start one period apart while on time.
  const auto period = milliseconds(10);
  Pacer pacer;
  const Clock::time_point t0{};
  assert(pacer.Wait(t0, period) == t0);
  assert(pacer.Wait(t0 + milliseconds(3), period) == t0 + milliseconds(10));
  // Oversleeping by 2 ms does not push the following deadline back.
  assert(pacer.Wait(t0 + milliseconds(12), period) == t0 + milliseconds(20));
  // A frame late by less than a period runs at once and keeps the schedule.
  assert(pacer.Wait(t0 + milliseconds(35), period) == t0 + milliseconds(35));
  assert(pacer.next == t0 + milliseconds(40));
  // A long stall restarts from now: no burst of catch-up frames.
  assert(pacer.Wait(t0 + milliseconds(500), period) == t0 + milliseconds(500));
  assert(pacer.next == t0 + milliseconds(510));

  assert(Period(120) > milliseconds(8) && Period(120) < milliseconds(9));
  std::puts("frame_pace: ok");
  // Variable refresh screens cap a little under their highest rate.
  assert(VrrCapHz(120) == 116 && VrrCapHz(144) == 139 && VrrCapHz(240) == 232);
  return 0;
}
