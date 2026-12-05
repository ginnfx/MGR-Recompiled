#include "mgr_confirm_popup.h"

#include "mgr_achievement_list.h"

#include <imgui.h>

#include <algorithm>
#include <string>

namespace {
// All sizes in 1280x720 units, scaled to the window. The look follows the
// game's own PAUSE menu: square outlined buttons, wide-spaced capitals, the
// selected button filled cyan with scanlines.
constexpr float kReferenceWidth = 1280.0f, kReferenceHeight = 720.0f;
constexpr float kWidth = 520.0f, kHeight = 196.0f, kPad = 36.0f;
constexpr float kTitleSize = 26.0f, kTextSize = 17.0f, kButtonTextSize = 19.0f;
constexpr float kTitleTop = 30.0f, kTextTop = 76.0f, kButtonTop = 122.0f;
constexpr float kButtonHeight = 34.0f, kButtonGap = 24.0f, kBorder = 1.5f;
constexpr float kTitleSpacing = 0.45f, kButtonSpacing = 0.55f;  // of the text size
constexpr float kScanlineStep = 3.0f;
constexpr ImU32 kShade = IM_COL32(0, 8, 10, 170);
constexpr ImU32 kPanel = IM_COL32(4, 22, 26, 235);
constexpr ImU32 kPanelLine = IM_COL32(120, 236, 250, 14);
constexpr ImU32 kEdge = IM_COL32(150, 240, 250, 210);
constexpr ImU32 kTitle = IM_COL32(205, 250, 255, 255);
constexpr ImU32 kText = IM_COL32(170, 214, 218, 255);
constexpr ImU32 kSelected = IM_COL32(110, 226, 238, 255);
constexpr ImU32 kSelectedLine = IM_COL32(60, 170, 186, 255);
constexpr ImU32 kSelectedText = IM_COL32(4, 22, 26, 255);

void Scanlines(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float s, ImU32 color) {
  for (float y = p0.y; y < p1.y; y += kScanlineStep * s)
    dl->AddLine(ImVec2(p0.x, y), ImVec2(p1.x, y), color, s);
}

float SpacedWidth(ImFont* font, float size, float spacing, const std::string& text) {
  float width = 0.0f;
  for (const char c : text) {
    const char glyph[2] = {c, 0};
    width += font->CalcTextSizeA(size, FLT_MAX, 0.0f, glyph).x + spacing;
  }
  return text.empty() ? 0.0f : width - spacing;
}

// Draws 'text' one glyph at a time with 'spacing' pixels between glyphs.
void SpacedText(ImDrawList* dl, ImFont* font, float size, float spacing, ImVec2 at, ImU32 color,
                const std::string& text) {
  for (const char c : text) {
    const char glyph[2] = {c, 0};
    dl->AddText(font, size, at, color, glyph);
    at.x += font->CalcTextSizeA(size, FLT_MAX, 0.0f, glyph).x + spacing;
  }
}

void Button(ImDrawList* dl, ImFont* font, float s, ImVec2 at, float width, const char* label,
            bool selected) {
  const ImVec2 end(at.x + width, at.y + kButtonHeight * s);
  if (selected) {
    dl->AddRectFilled(at, end, kSelected);
    Scanlines(dl, at, end, s, kSelectedLine);
  }
  dl->AddRect(at, end, kEdge, 0.0f, 0, kBorder * s);
  const float size = kButtonTextSize * s, spacing = size * kButtonSpacing;
  const float text_width = SpacedWidth(font, size, spacing, label);
  const ImVec2 text(at.x + (width - text_width) * 0.5f, at.y + (kButtonHeight * s - size) * 0.5f);
  SpacedText(dl, font, size, spacing, text, selected ? kSelectedText : kText, label);
}
}  // namespace

void MgrDrawConfirmPopup(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                         const MgrConfirmView& view) {
  const float s = std::min(display.x / kReferenceWidth, display.y / kReferenceHeight);
  const ImVec2 p0((display.x - kWidth * s) * 0.5f, (display.y - kHeight * s) * 0.5f);
  const ImVec2 p1(p0.x + kWidth * s, p0.y + kHeight * s);
  dl->AddRectFilled(ImVec2(0, 0), display, kShade);
  dl->AddRectFilled(p0, p1, kPanel);
  Scanlines(dl, p0, p1, s, kPanelLine);
  dl->AddRect(p0, p1, kEdge, 0.0f, 0, kBorder * s);

  const float title_size = kTitleSize * s, title_spacing = title_size * kTitleSpacing;
  const std::string title = "KEEP SETTINGS?";
  const float title_width = SpacedWidth(fonts.strong, title_size, title_spacing, title);
  SpacedText(dl, fonts.strong, title_size, title_spacing,
             ImVec2(p0.x + (kWidth * s - title_width) * 0.5f, p0.y + kTitleTop * s), kTitle, title);

  const std::string countdown = "Reverting in " + std::to_string(view.seconds_left) +
                                (view.seconds_left == 1 ? " second." : " seconds.");
  const float text_size = kTextSize * s;
  const float text_width =
      fonts.plain->CalcTextSizeA(text_size, FLT_MAX, 0.0f, countdown.c_str()).x;
  dl->AddText(fonts.plain, text_size,
              ImVec2(p0.x + (kWidth * s - text_width) * 0.5f, p0.y + kTextTop * s), kText,
              countdown.c_str());

  const float width = (kWidth - 2 * kPad - kButtonGap) * 0.5f * s;
  const ImVec2 keep(p0.x + kPad * s, p0.y + kButtonTop * s);
  Button(dl, fonts.strong, s, keep, width, "KEEP", view.keep_selected);
  Button(dl, fonts.strong, s, ImVec2(keep.x + width + kButtonGap * s, keep.y), width, "REVERT",
         !view.keep_selected);
}
