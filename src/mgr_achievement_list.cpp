#include "mgr_achievement_list.h"

#include <rex/system/achievement_store.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>

namespace {

// Layout in 720p units, scaled to the window height.
constexpr float kReferenceHeight = 720.0f;

// Toast: a small capsule at the bottom centre, like the 360's.
constexpr float kToastHeight = 44.0f;
constexpr float kToastBottom = 56.0f;
constexpr float kToastMinWidth = 240.0f;
constexpr float kToastBadgeInset = 5.0f;
constexpr float kToastTextGap = 6.0f;
constexpr float kToastPadRight = 20.0f;
constexpr float kToastTitleSize = 13.0f;
constexpr float kToastTextSize = 17.0f;
constexpr float kToastTitleTop = 6.0f;
constexpr float kToastTextTop = 20.0f;
constexpr float kToastRingWidth = 2.5f;
// Animation (seconds): fade in, grow out of the badge circle, show the text;
// at the end shrink back into the circle and fade out.
constexpr float kToastFadeIn = 0.1f;
constexpr float kToastGrow = 0.25f;
constexpr float kToastTextDelay = 0.15f;
constexpr float kToastTextFade = 0.15f;
constexpr float kToastShrink = 0.3f;
constexpr float kToastFadeOut = 0.15f;

constexpr ImU32 kToastBg = IM_COL32(28, 28, 28, 225);
constexpr ImU32 kToastBorder = IM_COL32(255, 255, 255, 30);
constexpr ImU32 kToastBadge = IM_COL32(64, 64, 64, 255);
constexpr ImU32 kToastRing = IM_COL32(220, 220, 220, 255);
constexpr ImU32 kToastTitle = IM_COL32(185, 185, 185, 255);
constexpr ImU32 kToastText = IM_COL32(245, 245, 245, 255);

// List panel.
constexpr float kPanelWidth = 620.0f;
constexpr float kPanelHeight = 540.0f;
constexpr float kPanelRounding = 10.0f;
constexpr float kPanelPad = 24.0f;
constexpr float kHeaderSize = 22.0f;
constexpr float kSummarySize = 14.0f;
constexpr float kProgressTop = 42.0f;
constexpr float kProgressHeight = 4.0f;
constexpr float kListTop = 58.0f;
constexpr float kListBottomGap = 38.0f;
constexpr float kFooterSize = 13.0f;
constexpr float kFooterBottom = 26.0f;
constexpr float kIconSize = 48.0f;
constexpr float kIconRounding = 6.0f;
constexpr float kIconGap = 14.0f;
constexpr float kRowPad = 7.0f;
constexpr float kRowTitleSize = 17.0f;
constexpr float kRowScoreSize = 15.0f;
constexpr float kRowDescSize = 14.0f;
constexpr float kRowDescTop = 22.0f;
constexpr float kScoreGap = 12.0f;
constexpr float kScrollbarWidth = 3.0f;

constexpr ImU32 kPanelBg = IM_COL32(18, 18, 18, 248);
constexpr ImU32 kHeader = IM_COL32(245, 245, 245, 255);
constexpr ImU32 kMuted = IM_COL32(150, 150, 150, 255);
constexpr ImU32 kProgressBack = IM_COL32(60, 60, 60, 255);
constexpr ImU32 kProgressFill = IM_COL32(230, 230, 230, 255);
constexpr ImU32 kSeparator = IM_COL32(255, 255, 255, 20);
constexpr ImU32 kUnlockedTitle = IM_COL32(245, 245, 245, 255);
constexpr ImU32 kUnlockedDesc = IM_COL32(175, 175, 175, 255);
constexpr ImU32 kLockedTitle = IM_COL32(140, 140, 140, 255);
constexpr ImU32 kLockedDesc = IM_COL32(110, 110, 110, 255);
constexpr ImU32 kLockedIconTint = IM_COL32(255, 255, 255, 70);
constexpr ImU32 kIconPlaceholder = IM_COL32(50, 50, 50, 255);
constexpr ImU32 kScrollbar = IM_COL32(255, 255, 255, 60);

ImU32 WithAlpha(ImU32 color, float alpha) {
  const float base = float((color >> IM_COL32_A_SHIFT) & 0xFF);
  const auto scaled = ImU32(std::clamp(alpha, 0.0f, 1.0f) * base);
  return (color & ~IM_COL32_A_MASK) | (scaled << IM_COL32_A_SHIFT);
}

float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
float EaseOut(float t) {
  const float u = 1.0f - Clamp01(t);
  return 1.0f - u * u * u;
}
float Lerp(float a, float b, float t) { return a + (b - a) * t; }

ImTextureID TextureId(rex::ui::ImmediateTexture* texture) {
  return reinterpret_cast<ImTextureID>(texture);
}

float TextWidth(ImFont* font, float size, const std::string& text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

// Toast envelope at `age`: capsule width share (0 = circle, 1 = full), text
// alpha and overall alpha.
struct ToastPhase {
  float open;
  float text_alpha;
  float alpha;
};

ToastPhase ToastPhaseAt(float age, float duration) {
  const float shrink_start = duration - kToastFadeOut - kToastShrink;
  if (age >= shrink_start) {
    const float t = Clamp01((age - shrink_start) / kToastShrink);
    const float fade = Clamp01((age - shrink_start - kToastShrink) / kToastFadeOut);
    return {1.0f - EaseOut(t), Clamp01(1.0f - 2.0f * t), 1.0f - fade};
  }
  return {EaseOut(age / kToastGrow), Clamp01((age - kToastTextDelay) / kToastTextFade),
          Clamp01(age / kToastFadeIn)};
}

void DrawBadge(ImDrawList* dl, ImVec2 center, float radius, rex::ui::ImmediateTexture* icon,
               float alpha, float s) {
  dl->AddCircleFilled(center, radius, WithAlpha(kToastBadge, alpha));
  if (icon) {
    dl->AddImageRounded(TextureId(icon), ImVec2(center.x - radius, center.y - radius),
                        ImVec2(center.x + radius, center.y + radius), ImVec2(0, 0), ImVec2(1, 1),
                        WithAlpha(IM_COL32_WHITE, alpha), radius);
    return;
  }
  dl->AddCircle(center, radius * 0.62f, WithAlpha(kToastRing, alpha), 0, kToastRingWidth * s);
}

}  // namespace

void MgrDrawToast(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                  const MgrToastView& toast) {
  const float s = display.y / kReferenceHeight;
  const ToastPhase phase = ToastPhaseAt(toast.age, toast.duration);
  const float h = kToastHeight * s;
  const float text_left = h + kToastTextGap * s;
  const float text_w = std::max(TextWidth(fonts.plain, kToastTitleSize * s, toast.title),
                                TextWidth(fonts.strong, kToastTextSize * s, toast.text));
  const float full_w = std::max(kToastMinWidth * s, text_left + text_w + kToastPadRight * s);
  const float w = Lerp(h, full_w, phase.open);
  const ImVec2 p0((display.x - w) * 0.5f, display.y - (kToastBottom + kToastHeight) * s);
  const ImVec2 p1(p0.x + w, p0.y + h);

  dl->AddRectFilled(p0, p1, WithAlpha(kToastBg, phase.alpha), h * 0.5f);
  dl->AddRect(p0, p1, WithAlpha(kToastBorder, phase.alpha), h * 0.5f, 0, 1.0f);
  const float radius = h * 0.5f - kToastBadgeInset * s;
  DrawBadge(dl, ImVec2(p0.x + h * 0.5f, p0.y + h * 0.5f), radius, toast.icon, phase.alpha, s);

  const float text_alpha = phase.alpha * phase.text_alpha;
  if (text_alpha <= 0.0f) return;
  dl->PushClipRect(p0, p1, true);
  dl->AddText(fonts.plain, kToastTitleSize * s, ImVec2(p0.x + text_left, p0.y + kToastTitleTop * s),
              WithAlpha(kToastTitle, text_alpha), toast.title.c_str());
  dl->AddText(fonts.strong, kToastTextSize * s, ImVec2(p0.x + text_left, p0.y + kToastTextTop * s),
              WithAlpha(kToastText, text_alpha), toast.text.c_str());
  dl->PopClipRect();
}

namespace {

struct ListTotals {
  int unlocked = 0;
  int score = 0;
  int total_score = 0;
};

ListTotals Totals(std::span<const MgrAchievementRow> rows) {
  ListTotals totals;
  for (const auto& row : rows) {
    totals.total_score += int(row.info->gamerscore);
    if (!row.unlocked) continue;
    ++totals.unlocked;
    totals.score += int(row.info->gamerscore);
  }
  return totals;
}

void DrawHeader(ImDrawList* dl, ImVec2 p0, float width, const MgrOverlayFonts& fonts,
                std::span<const MgrAchievementRow> rows, float s) {
  const ListTotals totals = Totals(rows);
  const float pad = kPanelPad * s;
  dl->AddText(fonts.strong, kHeaderSize * s, ImVec2(p0.x + pad, p0.y + pad * 0.7f), kHeader,
              "Achievements");
  char summary[96];
  std::snprintf(summary, sizeof(summary), "%d of %zu unlocked    %dG of %dG", totals.unlocked,
                rows.size(), totals.score, totals.total_score);
  const float summary_w = TextWidth(fonts.plain, kSummarySize * s, summary);
  dl->AddText(fonts.plain, kSummarySize * s,
              ImVec2(p0.x + width - pad - summary_w, p0.y + pad * 0.7f + 6.0f * s), kMuted,
              summary);
  const float bar_y = p0.y + kProgressTop * s;
  const float bar_w = width - 2 * pad;
  const float share = rows.empty() ? 0.0f : float(totals.unlocked) / float(rows.size());
  dl->AddRectFilled(ImVec2(p0.x + pad, bar_y),
                    ImVec2(p0.x + pad + bar_w, bar_y + kProgressHeight * s), kProgressBack,
                    kProgressHeight * s);
  if (share > 0.0f)
    dl->AddRectFilled(ImVec2(p0.x + pad, bar_y),
                      ImVec2(p0.x + pad + bar_w * share, bar_y + kProgressHeight * s),
                      kProgressFill, kProgressHeight * s);
}

// Height of one row at width `row_w` (host pixels).
float RowHeight(const MgrAchievementRow& row, const MgrOverlayFonts& fonts, float row_w, float s) {
  const std::string& desc = row.unlocked ? row.info->description : row.info->unachieved_description;
  const float desc_w = row_w - (kIconSize + kIconGap + kScoreGap) * s -
                       TextWidth(fonts.strong, kRowScoreSize * s, "000G");
  const float desc_h =
      fonts.plain->CalcTextSizeA(kRowDescSize * s, FLT_MAX, desc_w, desc.c_str()).y;
  return std::max(kIconSize * s, kRowDescTop * s + desc_h) + 2 * kRowPad * s;
}

void DrawRow(ImDrawList* dl, const MgrAchievementRow& row, const MgrOverlayFonts& fonts, ImVec2 p0,
             float row_w, float row_h, float s) {
  const float icon = kIconSize * s;
  const ImVec2 icon_p0(p0.x, p0.y + kRowPad * s);
  const ImVec2 icon_p1(icon_p0.x + icon, icon_p0.y + icon);
  if (row.icon)
    dl->AddImageRounded(TextureId(row.icon), icon_p0, icon_p1, ImVec2(0, 0), ImVec2(1, 1),
                        row.unlocked ? IM_COL32_WHITE : kLockedIconTint, kIconRounding * s);
  else
    dl->AddRectFilled(icon_p0, icon_p1, kIconPlaceholder, kIconRounding * s);

  char score[16];
  std::snprintf(score, sizeof(score), "%uG", row.info->gamerscore);
  const float score_w = TextWidth(fonts.strong, kRowScoreSize * s, score);
  const float text_x = icon_p1.x + kIconGap * s;
  const float text_top = p0.y + kRowPad * s;
  const ImU32 title_color = row.unlocked ? kUnlockedTitle : kLockedTitle;
  dl->AddText(fonts.strong, kRowTitleSize * s, ImVec2(text_x, text_top), title_color,
              row.info->label.c_str());
  dl->AddText(fonts.strong, kRowScoreSize * s, ImVec2(p0.x + row_w - score_w, text_top + 1.0f * s),
              title_color, score);
  const std::string& desc = row.unlocked ? row.info->description : row.info->unachieved_description;
  const float desc_w = row_w - (kIconSize + kIconGap + kScoreGap) * s -
                       TextWidth(fonts.strong, kRowScoreSize * s, "000G");
  dl->AddText(fonts.plain, kRowDescSize * s, ImVec2(text_x, text_top + kRowDescTop * s),
              row.unlocked ? kUnlockedDesc : kLockedDesc, desc.c_str(), nullptr, desc_w);
  dl->AddLine(ImVec2(p0.x, p0.y + row_h), ImVec2(p0.x + row_w, p0.y + row_h), kSeparator);
}

}  // namespace

float MgrDrawAchievementList(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                             std::span<const MgrAchievementRow> rows, float scroll) {
  const float s = display.y / kReferenceHeight;
  const float width = std::min(kPanelWidth * s, display.x);
  const float height = kPanelHeight * s;
  const ImVec2 p0((display.x - width) * 0.5f, (display.y - height) * 0.5f);
  dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), kPanelBg, kPanelRounding * s);
  DrawHeader(dl, p0, width, fonts, rows, s);

  const float pad = kPanelPad * s;
  const ImVec2 area0(p0.x + pad, p0.y + kListTop * s);
  const ImVec2 area1(p0.x + width - pad, p0.y + height - kListBottomGap * s);
  const float row_w = area1.x - area0.x - 2 * kScrollbarWidth * s;
  float content_h = 0.0f;
  for (const auto& row : rows) content_h += RowHeight(row, fonts, row_w, s);
  const float area_h = area1.y - area0.y;
  const float max_scroll = std::max(0.0f, content_h - area_h) / s;
  const float offset = std::clamp(scroll, 0.0f, max_scroll) * s;

  dl->PushClipRect(area0, area1, true);
  float y = area0.y - offset;
  for (const auto& row : rows) {
    const float row_h = RowHeight(row, fonts, row_w, s);
    if (y + row_h >= area0.y && y <= area1.y)
      DrawRow(dl, row, fonts, ImVec2(area0.x, y), row_w, row_h, s);
    y += row_h;
  }
  dl->PopClipRect();

  if (max_scroll > 0.0f) {
    const float thumb_h = std::max(area_h * area_h / content_h, 24.0f * s);
    const float thumb_y = area0.y + (area_h - thumb_h) * (offset / (max_scroll * s));
    dl->AddRectFilled(ImVec2(area1.x - kScrollbarWidth * s, thumb_y),
                      ImVec2(area1.x, thumb_y + thumb_h), kScrollbar, kScrollbarWidth * s);
  }
  dl->AddText(fonts.plain, kFooterSize * s, ImVec2(p0.x + pad, p0.y + height - kFooterBottom * s),
              kMuted, "F7 or Esc  close        Arrow keys or wheel  scroll");
  return max_scroll;
}
