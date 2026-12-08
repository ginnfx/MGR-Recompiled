// The QUALITY PRESET row (W20): one choice over the Video rows that cost
// performance. Values are Video row values (mgr_options_rows.cpp), so the
// ANTI-ALIASING row stands for mgr_msaa and mgr_upscaler. No runtime dependencies.
#pragma once

#include "mgr_option_locks.h"
#include "mgr_options_choice.h"

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mgr_quality_preset {

inline constexpr std::string_view kKey = "mgr_quality_preset";
inline constexpr std::string_view kCustom = "custom";

using Settings = std::vector<std::pair<std::string, std::string>>;
using Reader = std::function<std::string(std::string_view)>;

namespace detail {
struct Preset {
  std::string_view name;
  int msaa;  // 0 = off
  const char *transparency_aa, *shadows, *global_illumination, *filtering, *model_detail;
};
inline constexpr Preset kPresets[] = {
    {"low", 0, "false", "0", "off", "game", "game"},
    {"medium", 2, "false", "2048", "off", "4x", "game"},
    {"high", 4, "true", "2048", "low", "8x", "high"},
    {"ultra", 8, "true", "4096", "high", "16x", "max"},
};
// The highest MSAA level this preset can use on a GPU that stops at max_msaa.
inline std::string AntiAliasing(int msaa, int max_msaa) {
  int level = 0;
  for (int candidate : {2, 4, 8})
    if (candidate <= msaa && candidate <= max_msaa) level = candidate;
  return level ? "msaa" + std::to_string(level) : "off";
}
inline Settings Expand(const Preset& p, int max_msaa) {
  return {{"mgr_anti_aliasing", AntiAliasing(p.msaa, max_msaa)},
          {"mgr_transparency_aa", p.transparency_aa},
          {"mgr_shadow_resolution", p.shadows},
          {"mgr_global_illumination", p.global_illumination},
          {"mgr_texture_filtering", p.filtering},
          {"mgr_lod", p.model_detail}};
}
}  // namespace detail

// The row values a preset sets; empty for "custom" or an unknown name.
inline Settings SettingsFor(std::string_view preset, int max_msaa) {
  for (const auto& p : detail::kPresets)
    if (p.name == preset) return detail::Expand(p, max_msaa);
  return {};
}

// The preset whose values the rows read through `get` all match, else "custom".
// Rows that are locked by another row (mgr_option_locks.h) do not count: they cannot differ.
inline std::string ValueOf(const Reader& get, int max_msaa) {
  for (const auto& p : detail::kPresets) {
    bool matches = true;
    for (const auto& [key, value] : detail::Expand(p, max_msaa)) {
      const std::string current = get(key);
      const bool ignored = !mgr_option_locks::Reason(key, get).empty();
      matches = matches && (ignored || mgr_options_rows::IsChoice(current, value.c_str()));
    }
    if (matches) return std::string(p.name);
  }
  return std::string(kCustom);
}

}  // namespace mgr_quality_preset
