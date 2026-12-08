// Options that cannot work together. The option that loses is locked: it shows LOCKED and cannot
// be changed, and its saved value is kept, so it returns as it was once the other option lets go.
// Header only, unit tested.
#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace mgr_option_locks {

// Reads the current value of a row by its key.
using Reader = std::function<std::string(std::string_view)>;

inline constexpr std::string_view kAntiAliasing = "mgr_anti_aliasing";
inline constexpr std::string_view kMsaaPrefix = "msaa";

inline bool MsaaOn(const Reader& get) { return get(kAntiAliasing).starts_with(kMsaaPrefix); }

// Why `key` is locked right now, or empty when it is free. The text is shown as the row's help.
inline std::string_view Reason(std::string_view key, const Reader& get) {
  if (key == "mgr_transparency_aa" && !MsaaOn(get))
    return "Needs MSAA. Choose MSAA in Anti-Aliasing.";
  if (key == "mgr_global_illumination" && MsaaOn(get))
    return "Does not work with MSAA. Choose MetalFX or turn Anti-Aliasing off.";
  if (key == "mnk_sensitivity" && get("mnk_mouse") == "false") return "Needs Mouse Camera on.";
  if (key == "mgr_rumble_strength" && get("retail_vibration") == "0") return "Needs Vibration on.";
  if (key == "mgr_gyro_invert_y" && get("mgr_gyro_aim") == "0") return "Needs Gyro Aim on.";
  return {};
}

}  // namespace mgr_option_locks
