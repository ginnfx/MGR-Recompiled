// RUMBLE STRENGTH: the motor speeds the game asks for are scaled before the SDK
// sees them.
#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#include <dlfcn.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "mgr_rumble_math.h"

REXCVAR_DEFINE_INT32(mgr_rumble_strength, 100, "MGR/Game", "Controller rumble, percent");

namespace {
constexpr int kMotors = 2;  // X_INPUT_VIBRATION: two big-endian u16
}

extern "C" REX_FUNC(__imp__XamInputSetState) {
  static PPCFunc* const sdk_set_state =
      reinterpret_cast<PPCFunc*>(dlsym(RTLD_NEXT, "__imp__XamInputSetState"));
  if (!sdk_set_state) {
    std::fprintf(stderr, "[mgr] FATAL: SDK XamInputSetState not found\n");
    std::abort();
  }
  const uint32_t vibration = ctx.r5.u32;
  const int percent = REXCVAR_GET(mgr_rumble_strength);
  if (!vibration || percent >= 100) return sdk_set_state(ctx, base);

  // The struct is the game's own: scale it for the call, then put it back.
  uint16_t asked[kMotors], scaled[kMotors];
  std::memcpy(asked, base + vibration, sizeof(asked));
  for (int i = 0; i < kMotors; ++i)
    scaled[i] = __builtin_bswap16(MgrScaleRumble(__builtin_bswap16(asked[i]), percent));
  std::memcpy(base + vibration, scaled, sizeof(scaled));
  sdk_set_state(ctx, base);
  std::memcpy(base + vibration, asked, sizeof(asked));
}
