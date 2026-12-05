// The single ANTI-ALIASING row (wishlist W5): one value over the two settings
// underneath, mgr_msaa ("0", "2", "4", "8") and mgr_upscaler ("off", "metalfx_*").
#pragma once

#include <string>
#include <string_view>

namespace mgr_aa_choice {

inline constexpr std::string_view kKey = "mgr_anti_aliasing";
inline constexpr std::string_view kMsaaPrefix = "msaa";

struct Settings {
  std::string msaa, upscaler;
};

// MetalFX wins when both are set, as the renderer ignores MSAA under it.
inline std::string ValueOf(std::string_view msaa, std::string_view upscaler) {
  if (!upscaler.empty() && upscaler != "off") return std::string(upscaler);
  if (msaa.empty() || msaa == "0") return "off";
  return std::string(kMsaaPrefix) + std::string(msaa);
}

// The two settings for a row value; unknown values turn both off.
inline Settings SettingsFor(std::string_view value) {
  if (value.substr(0, 8) == "metalfx_") return {"0", std::string(value)};
  if (value.substr(0, kMsaaPrefix.size()) == kMsaaPrefix && value.size() > kMsaaPrefix.size())
    return {std::string(value.substr(kMsaaPrefix.size())), "off"};
  return {"0", "off"};
}

}  // namespace mgr_aa_choice
