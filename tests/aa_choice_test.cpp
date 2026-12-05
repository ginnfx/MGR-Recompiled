// Checks for mgr_aa_choice (src/mgr_aa_choice.h).
#include "mgr_aa_choice.h"

#include <cassert>
#include <cstdio>

using namespace mgr_aa_choice;

int main() {
  assert(ValueOf("0", "off") == "off" && ValueOf("", "") == "off");
  assert(ValueOf("4", "off") == "msaa4" && ValueOf("8", "") == "msaa8");
  // MetalFX wins over a stored MSAA level.
  assert(ValueOf("4", "metalfx_balanced") == "metalfx_balanced");
  assert(SettingsFor("msaa2").msaa == "2" && SettingsFor("msaa2").upscaler == "off");
  assert(SettingsFor("metalfx_quality").msaa == "0" &&
         SettingsFor("metalfx_quality").upscaler == "metalfx_quality");
  assert(SettingsFor("off").msaa == "0" && SettingsFor("off").upscaler == "off");
  assert(SettingsFor("msaa").upscaler == "off" && SettingsFor("bogus").msaa == "0");
  // Round trip for every row value.
  for (const char* v : {"off", "msaa2", "msaa4", "msaa8", "metalfx_quality", "metalfx_balanced",
                        "metalfx_performance"}) {
    const auto s = SettingsFor(v);
    assert(ValueOf(s.msaa, s.upscaler) == v);
  }
  std::puts("aa_choice: ok");
  return 0;
}
