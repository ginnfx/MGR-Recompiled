// Test-only: MGR_TEST_UNLOCK_CHAPTERS=1 reports every chapter as cleared to the
// chapter menu, so scripted runs can open any chapter without finishing the
// story. sub_82C35600(stage, category) reads the cleared-chapter table at
// 0x836D0780 (5 categories per stage); category -1 asks about any category.
//
// Test-only: "<frame> set mgr_test_unlock_achievement <id>" in a test script
// unlocks that achievement through the SDK (save file and toast included), as
// XGIUserWriteAchievements would. Run it on a copied user data root.
#include <rex/ppc/context.h>
#include "mgr_game_addresses.h"
#include <rex/ppc/func.h>
#include <rex/cvar.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

REXCVAR_DEFINE_UINT32(mgr_test_unlock_achievement, 0, "MGR/Test",
                      "Test only: unlock this achievement id now (0 = none)");

namespace {
void UnlockTestAchievement(std::string_view value) {
  const uint32_t id = uint32_t(std::strtoul(std::string(value).c_str(), nullptr, 10));
  auto* runtime = rex::Runtime::instance();
  auto* kernel = runtime ? runtime->kernel_state() : nullptr;
  if (!id || !kernel) return;
  const bool was_unlocked = kernel->IsAchievementUnlocked(id);
  const auto start = std::chrono::steady_clock::now();
  kernel->UnlockAchievement(id);
  const auto ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
  std::fprintf(stderr, "[mgr-test] achievement %u: %s (%.1f ms)\n", id,
               was_unlocked                        ? "already unlocked"
               : kernel->IsAchievementUnlocked(id) ? "unlocked"
                                                   : "unknown id",
               ms.count());
}
}  // namespace

void MgrTestUnlockInstall() {
  rex::cvar::RegisterChangeCallback(
      "mgr_test_unlock_achievement",
      [](std::string_view, std::string_view value) { UnlockTestAchievement(value); });
}

#ifdef Game_IsChapterCleared
REX_EXTERN(MGR_IMP(Game_IsChapterCleared));
#endif

#ifdef Game_IsChapterCleared
extern "C" REX_FUNC(Game_IsChapterCleared) {
  static const bool unlock_all = [] {
    const char* value = std::getenv("MGR_TEST_UNLOCK_CHAPTERS");
    return value && std::string_view(value) == "1";
  }();
  MGR_IMP(Game_IsChapterCleared)(ctx, base);
  // Callers test the entry for non-zero; keep a stored non-zero entry as it is.
  if (unlock_all && ctx.r3.u32 == 0) ctx.r3.u64 = 1;
}
#endif
