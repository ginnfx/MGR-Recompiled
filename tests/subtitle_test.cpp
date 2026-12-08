#include "mgr_subtitle_math.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
  // Percent is clamped to 100..150, so a bad config can neither shrink nor overflow the text.
  assert(MgrSubtitleClampPercent(0) == 100);
  assert(MgrSubtitleClampPercent(-40) == 100);
  assert(MgrSubtitleClampPercent(100) == 100);
  assert(MgrSubtitleClampPercent(125) == 125);
  assert(MgrSubtitleClampPercent(150) == 150);
  assert(MgrSubtitleClampPercent(400) == 150);
  assert(MgrSubtitleScale(100) == 1.0f);
  assert(std::fabs(MgrSubtitleScale(150) - 1.5f) < 1e-6f);
  assert(std::fabs(MgrSubtitleScale(900) - 1.5f) < 1e-6f);

  // Retail: no change in pivot. Larger: the pivot moves up so the bottom edge stays.
  assert(MgrSubtitlePivotY(592.0f, 1.0f) == 592.0f);
  const float scale = 1.5f;
  const float pivot = MgrSubtitlePivotY(592.0f, scale);
  assert(pivot < 592.0f);
  const float retail_bottom = 592.0f + kSubtitleBlockHeight;
  assert(std::fabs((pivot + scale * kSubtitleBlockHeight) - retail_bottom) < 1e-4f);

  // Only the centred widget at the retail pivot is a subtitle.
  assert(MgrIsSubtitleDraw(3, 640.0f, 592.0f));
  assert(MgrIsSubtitleDraw(3, 640.5f, 591.5f));
  assert(!MgrIsSubtitleDraw(0, 640.0f, 592.0f));  // left aligned text
  assert(!MgrIsSubtitleDraw(1, 640.0f, 592.0f));
  assert(!MgrIsSubtitleDraw(3, 640.0f, 364.0f));  // other centred text
  assert(!MgrIsSubtitleDraw(3, 280.0f, 592.0f));
  assert(!MgrIsSubtitleDraw(3, 650.0f, 592.0f));

  std::puts("subtitle checks passed");
  return 0;
}
