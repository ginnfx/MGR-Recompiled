// Subtitle size (accessibility) math, unit tested in tests/subtitle_test.cpp.
// The retail voice subtitle is a centred text widget drawn with the node transform
// 1 0 0 0 | 0 1 0 0 | 0 0 1 0 | 640 592 0 1 in the 1280x720 UI space (measured 2026-12-08, v4
// tutorial subtitles). The transform scales about its translation point, so the text grows
// down and sideways from (640, 592); the pivot moves up to keep the bottom edge in place.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

constexpr int kSubtitleMinPercent = 100;
constexpr int kSubtitleMaxPercent = 150;          // retail lines are up to ~750 px wide of 1280
constexpr uint32_t kSubtitleCenterAlignment = 3;  // widget +12
constexpr float kSubtitlePivotX = 640.0f;
constexpr float kSubtitlePivotY = 592.0f;
constexpr float kSubtitleMatchTolerance = 1.0f;
// Retail text block below the pivot (two lines, about 33 px each).
constexpr float kSubtitleBlockHeight = 40.0f;

inline int MgrSubtitleClampPercent(int percent) {
  return std::clamp(percent, kSubtitleMinPercent, kSubtitleMaxPercent);
}

// True for the voice subtitle widget: centred, drawn at the retail pivot.
inline bool MgrIsSubtitleDraw(uint32_t alignment, float tx, float ty) {
  return alignment == kSubtitleCenterAlignment &&
         std::fabs(tx - kSubtitlePivotX) <= kSubtitleMatchTolerance &&
         std::fabs(ty - kSubtitlePivotY) <= kSubtitleMatchTolerance;
}

// Scale factor for a percent setting (clamped).
inline float MgrSubtitleScale(int percent) {
  return float(MgrSubtitleClampPercent(percent)) / 100.0f;
}

// Pivot y that keeps the bottom edge of the text block where retail draws it.
inline float MgrSubtitlePivotY(float ty, float scale) {
  return ty - (scale - 1.0f) * kSubtitleBlockHeight;
}
