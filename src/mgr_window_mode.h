// The WINDOW MODE row: one value over the SDK's fullscreen cvar and
// mgr_fullscreen_spaces (whether macOS gives fullscreen its own Space).
#pragma once

#include <string>
#include <string_view>

namespace mgr_window_mode {

inline constexpr std::string_view kKey = "mgr_window_mode";
inline constexpr std::string_view kWindowed = "windowed";
inline constexpr std::string_view kBorderless = "borderless";
inline constexpr std::string_view kFullscreen = "fullscreen";

struct Settings {
  std::string fullscreen, spaces;  // "true" or "false"
};

inline std::string ValueOf(std::string_view fullscreen, std::string_view spaces) {
  if (fullscreen != "true") return std::string(kWindowed);
  return std::string(spaces == "false" ? kBorderless : kFullscreen);
}

// Windowed leaves the Space choice as it is (an empty string).
inline Settings SettingsFor(std::string_view value) {
  if (value == kBorderless) return {"true", "false"};
  if (value == kFullscreen) return {"true", "true"};
  return {"false", ""};
}

}  // namespace mgr_window_mode
