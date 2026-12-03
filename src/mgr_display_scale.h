// Internal resolution scales: the saved mgr_resolution_scale forms and the
// "Match Display" scale computed from the window's pixel size.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace mgr_display_scale {

inline constexpr std::string_view kMatchDisplay = "display";
inline constexpr double kMinScale = 1.0, kMaxScale = 3.0;
// Scales are multiples of 1/8: 1280, 720, 1152 and the 8-pixel resolve blocks
// and 80x16 tiles then all map to whole host pixels, as with 1.5.
inline constexpr double kScaleStep = 0.125;
inline constexpr double kGameWidth = 1280.0, kGameHeight = 720.0;

// The scale rounded down to a step and clamped to the supported range.
inline double Snap(double scale) {
  const double stepped = std::floor(scale / kScaleStep + 1e-9) * kScaleStep;
  return std::clamp(stepped, kMinScale, kMaxScale);
}

// Scale that renders the game at the window's own pixel size: the height of
// the 16:9 image (letterboxed when `letterbox`, else the full height),
// stepped down. 1 when the size is unknown.
inline double MatchDisplay(uint32_t width, uint32_t height, bool letterbox) {
  if (width == 0 || height == 0) return kMinScale;
  const double image_height =
      letterbox ? std::min(double(height), double(width) * kGameHeight / kGameWidth) : double(height);
  return Snap(image_height / kGameHeight);
}

// The saved form of a fixed scale ("1", "1.5", "2.625"), or empty when it is not
// a step inside the range. Accepts float spellings such as "1.500000".
inline std::string Canonical(std::string_view value) {
  if (value == kMatchDisplay) return std::string(kMatchDisplay);
  const std::string text(value);
  char* end = nullptr;
  const double scale = std::strtod(text.c_str(), &end);
  if (end == text.c_str() || *end != '\0') return {};
  if (scale < kMinScale || scale > kMaxScale || Snap(scale) != scale) return {};
  char out[16];
  std::snprintf(out, sizeof(out), "%g", scale);
  return out;
}

// The largest scale the Xenos renderer supports (1, 1.5, 2, 3) at or below a
// fixed scale; Match Display there means 1.
inline std::string XenosScale(std::string_view canonical) {
  if (canonical == kMatchDisplay) return "1";
  const double scale = std::strtod(std::string(canonical).c_str(), nullptr);
  return scale >= 3.0 ? "3" : scale >= 2.0 ? "2" : scale >= 1.5 ? "1.5" : "1";
}

// "2560X1440" for a scale (the game's 1280x720 times it), as the Options rows show sizes.
inline std::string SizeLabel(double scale) {
  char out[32];
  std::snprintf(out, sizeof(out), "%dX%d", int(std::lround(kGameWidth * scale)),
                int(std::lround(kGameHeight * scale)));
  return out;
}

}  // namespace mgr_display_scale
