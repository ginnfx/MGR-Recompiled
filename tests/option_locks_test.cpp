#include <cassert>
#include <cstdio>
#include <map>
#include <string>

#include "mgr_option_locks.h"

namespace {
using Values = std::map<std::string, std::string, std::less<>>;
bool Locked(const char* key, const Values& values) {
  const auto get = [&](std::string_view name) {
    const auto found = values.find(name);
    return found == values.end() ? std::string() : found->second;
  };
  return !mgr_option_locks::Reason(key, get).empty();
}
}  // namespace

int main() {
  // Transparency AA works only with MSAA; global illumination only without it
  assert(Locked("mgr_transparency_aa", {{"mgr_anti_aliasing", "off"}}));
  assert(Locked("mgr_transparency_aa", {{"mgr_anti_aliasing", "metalfx_quality"}}));
  assert(!Locked("mgr_transparency_aa", {{"mgr_anti_aliasing", "msaa4"}}));
  assert(!Locked("mgr_global_illumination", {{"mgr_anti_aliasing", "off"}}));
  assert(!Locked("mgr_global_illumination", {{"mgr_anti_aliasing", "metalfx_balanced"}}));
  assert(Locked("mgr_global_illumination", {{"mgr_anti_aliasing", "msaa2"}}));
  // Rows that only mean something beside another setting
  assert(Locked("mnk_sensitivity", {{"mnk_mouse", "false"}}));
  assert(!Locked("mnk_sensitivity", {{"mnk_mouse", "true"}}));
  assert(Locked("mgr_rumble_strength", {{"retail_vibration", "0"}}));
  assert(!Locked("mgr_rumble_strength", {{"retail_vibration", "1"}}));
  assert(Locked("mgr_gyro_invert_y", {{"mgr_gyro_aim", "0"}}));
  assert(!Locked("mgr_gyro_invert_y", {{"mgr_gyro_aim", "100"}}));
  // Everything else is always free
  assert(!Locked("mgr_vsync", {{"mgr_anti_aliasing", "msaa4"}}));
  assert(!Locked("mgr_shadow_resolution", {}));
  std::puts("option_locks: all checks passed");
  return 0;
}
