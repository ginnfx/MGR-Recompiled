// 16:10 for executable 4B4E080A / 0.0.0.4. The game builds its projection and
// culling frustum for 16:9; both are given the chosen aspect and a taller field
// of view, and the 16:9 render target is presented at that aspect
// (native/gpu/present.cpp). The 2D layer is stretched with it (11% at 16:10).
#include "mgr_aspect.h"

#include "mgr_aspect_math.h"
#include "mgr_camera.h"
#include "mgr_fov_math.h"
#include "mgr_display.h"
#include "mgr_game_addresses.h"

#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#include <atomic>
#include <string>

REXCVAR_DEFINE_STRING(mgr_aspect_ratio, "16:9", "MGR/Graphics",
                      "Picture shape: 16:9, 16:10 or auto (16:10 on a 16:10 main display).");

REX_EXTERN(MGR_IMP(Game_PerspectiveFov));
REX_EXTERN(MGR_IMP(Game_FrustumFov));

namespace {
// Set on the render thread at each present, read by the guest threads.
std::atomic<double> aspect{mgr_aspect::kGame};
}  // namespace

void MgrAspectRefresh() {
  // The display is asked about once a second, so moving the main display or
  // plugging one in is picked up; the setting applies at once.
  constexpr uint32_t kDisplayPollPresents = 60;
  static uint32_t presents = 0, width = 0, height = 0;
  if (presents++ % kDisplayPollPresents == 0 && !MgrDisplayPixelSize(width, height))
    width = height = 0;
  aspect.store(mgr_aspect::Target(rex::cvar::GetFlagByName("mgr_aspect_ratio"), width, height),
               std::memory_order_relaxed);
}

double MgrAspect() { return aspect.load(std::memory_order_relaxed); }

// (matrix, f1 = vertical fov, f2 = aspect, f3 = near, f4 = far)
extern "C" REX_FUNC(Game_PerspectiveFov) {
  const double target = MgrAspect();
  if (mgr_aspect::IsGameAspect(ctx.f2.f64) && !mgr_aspect::IsMenuCamera(ctx.f3.f64)) {
    ctx.f1.f64 = MgrScaleFov(ctx.f1.f64, MgrFovPercent());
    if (target != mgr_aspect::kGame) {
      ctx.f1.f64 = mgr_aspect::WidenFov(ctx.f1.f64, target);
      ctx.f2.f64 = target;
    }
  }
  MGR_IMP(Game_PerspectiveFov)(ctx, base);
}

// (frustum, f1 = vertical fov, f2 = near, f3 = far, r7 = width, r8 = height)
extern "C" REX_FUNC(Game_FrustumFov) {
  const double target = MgrAspect();
  const uint32_t width = ctx.r7.u32, height = ctx.r8.u32;
  if (height && mgr_aspect::IsGameAspect(double(width) / height)) {
    ctx.f1.f64 = MgrScaleFov(ctx.f1.f64, MgrFovPercent());
    if (target != mgr_aspect::kGame) {
      constexpr uint32_t kHeightUnits = 1000;
      ctx.f1.f64 = mgr_aspect::WidenFov(ctx.f1.f64, target);
      ctx.r7.u64 = uint32_t(target * kHeightUnits + 0.5);
      ctx.r8.u64 = kHeightUnits;
    }
  }
  MGR_IMP(Game_FrustumFov)(ctx, base);
}
