// Subtitle size (accessibility), mgr_subtitle_size. Strong override of the UI text widget draw
// sub_829AE0C8 (TU4 sub_829D7FC8), slot 5 of the text vtable kTextVtable; __imp__ is the original.
//
// r3 = widget (+12 alignment), r5 = the 64-byte node transform the draw copies before building
// its items. The voice subtitle is the centred widget drawn at translation (640, 592) of the
// 1280x720 UI space (probe 2026-12-08, v4 tutorial: 799 draws, no other widget matches). Its
// transform is scaled in place for the duration of the call and restored afterwards, so the
// shared node data is never left changed. Other text (HUD, menus, codec names) is untouched.
#include <rex/cvar.h>
#include "mgr_game_addresses.h"
#include "mgr_subtitle_math.h"
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

REX_EXTERN(MGR_IMP(Game_UiTextDraw));

REXCVAR_DEFINE_INT32(mgr_subtitle_size, 100, "MGR/Accessibility",
                     "Accessibility: subtitle size in percent, 100 = retail, up to 150");

namespace {
constexpr uint32_t kWidgetAlignment = 12;
constexpr uint32_t kTransformWords = 16;
// Word indexes of the transform: x and y axes (scale), translation y.
constexpr uint32_t kWordXx = 0, kWordXy = 1, kWordYx = 4, kWordYy = 5, kWordTranslateX = 12,
                   kWordTranslateY = 13;

uint32_t LoadU32(const uint8_t* base, uint32_t address) {
  uint32_t value;
  std::memcpy(&value, base + address, sizeof(value));
  return __builtin_bswap32(value);
}

float LoadF32(const uint8_t* base, uint32_t address) {
  const uint32_t bits = LoadU32(base, address);
  float value;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

void StoreF32(uint8_t* base, uint32_t address, float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, sizeof(bits));
  bits = __builtin_bswap32(bits);
  std::memcpy(base + address, &bits, sizeof(bits));
}

float Word(const uint8_t* base, uint32_t transform, uint32_t index) {
  return LoadF32(base, transform + index * 4);
}

void SetWord(uint8_t* base, uint32_t transform, uint32_t index, float value) {
  StoreF32(base, transform + index * 4, value);
}
}  // namespace

extern "C" REX_FUNC(Game_UiTextDraw) {
  const uint32_t widget = ctx.r3.u32;
  const uint32_t transform = ctx.r5.u32;
  const int percent = MgrSubtitleClampPercent(REXCVAR_GET(mgr_subtitle_size));
  if (percent == kSubtitleMinPercent || !widget || !transform ||
      !MgrIsSubtitleDraw(LoadU32(base, widget + kWidgetAlignment),
                         Word(base, transform, kWordTranslateX),
                         Word(base, transform, kWordTranslateY))) {
    MGR_IMP(Game_UiTextDraw)(ctx, base);
    return;
  }
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true))
    std::fprintf(stderr, "[mgr-subtitle] widget %08X scaled to %d%%\n", widget, percent);

  const float scale = MgrSubtitleScale(percent);
  std::array<uint32_t, kTransformWords> saved;
  for (uint32_t i = 0; i < kTransformWords; ++i) saved[i] = LoadU32(base, transform + i * 4);
  for (uint32_t index : {kWordXx, kWordXy, kWordYx, kWordYy})
    SetWord(base, transform, index, Word(base, transform, index) * scale);
  SetWord(base, transform, kWordTranslateY,
          MgrSubtitlePivotY(Word(base, transform, kWordTranslateY), scale));
  MGR_IMP(Game_UiTextDraw)(ctx, base);
  for (uint32_t i = 0; i < kTransformWords; ++i) {
    const uint32_t swapped = __builtin_bswap32(saved[i]);
    std::memcpy(base + transform + i * 4, &swapped, sizeof(swapped));
  }
}
