// Frame cap math for the FRAME RATE option: when the next frame may start, and
// which guest refresh and host cap each choice runs at.
#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>

namespace mgr_frame_pace {

using Clock = std::chrono::steady_clock;

// Guest vblank rate and host frame cap of a FRAME RATE value; cap 0 = no cap.
struct Rate {
  uint32_t refresh_hz = 60;
  uint32_t cap_hz = 0;
  bool original = true;  // 60: the game's own timing, untouched
};

inline constexpr uint32_t kOriginalHz = 60;
// Highest guest refresh the runtime accepts (video_mode_refresh_rate range).
inline constexpr uint32_t kMaxRefreshHz = 240;

inline constexpr uint32_t kMinCapHz = 30;

// A whole number of frames per second in [kMinCapHz, kMaxRefreshHz], else 0.
inline uint32_t ParseHz(std::string_view value) {
  if (value.empty() || value.size() > 3) return 0;
  uint32_t hz = 0;
  for (const char c : value) {
    if (c < '0' || c > '9') return 0;
    hz = hz * 10 + uint32_t(c - '0');
  }
  return hz >= kMinCapHz && hz <= kMaxRefreshHz ? hz : 0;
}

// A number of frames per second (30-240), "display" (the screen's refresh,
// display_hz) or "unlocked". Below 60 the game keeps its own 60 Hz timing and
// the host caps frames; above 60 the guest runs at that rate.
inline Rate RateFor(std::string_view value, uint32_t display_hz) {
  if (value == "unlocked") return {kMaxRefreshHz, 0, false};
  uint32_t hz = value == "display" ? display_hz : ParseHz(value);
  if (hz != 0 && hz < kOriginalHz && value != "display") return {kOriginalHz, hz, false};
  if (hz <= kOriginalHz) return {};
  if (hz > kMaxRefreshHz) hz = kMaxRefreshHz;
  return {hz, hz, false};
}

// A cap about 3% under a variable refresh screen's highest rate keeps frames
// inside its range, so they show when done instead of waiting for vsync.
inline uint32_t VrrCapHz(uint32_t max_hz) { return max_hz * 97 / 100; }

inline Clock::duration Period(uint32_t cap_hz) {
  return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / cap_hz));
}

// Deadline pacing: frames start one period apart. After a stall longer than a
// period the schedule restarts from now instead of rushing to catch up.
struct Pacer {
  Clock::time_point next{};
  bool started = false;

  // When the frame starting at `now` may run (now when it is late); advances
  // the deadline.
  Clock::time_point Wait(Clock::time_point now, Clock::duration period) {
    if (!started || now - next > period) next = now;
    started = true;
    const Clock::time_point start = next > now ? next : now;
    // The deadline moves by whole periods, so oversleeping does not lower the rate.
    next += period;
    if (next <= now) next = now + period;
    return start;
  }
};

}  // namespace mgr_frame_pace
