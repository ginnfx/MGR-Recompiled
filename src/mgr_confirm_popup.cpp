#include "mgr_confirm_popup.h"

#include "mgr_achievement_list.h"

#include <imgui.h>

#include <algorithm>
#include <string>

namespace {
// All sizes in 1280x720 units, scaled to the window.
constexpr float kReferenceWidth = 1280.0f, kReferenceHeight = 720.0f;
constexpr float kWidth = 560.0f, kHeight = 200.0f, kPad = 32.0f;
constexpr float kTitleSize = 30.0f, kTextSize = 20.0f, kButtonTextSize = 22.0f;
constexpr float kTitleTop = 28.0f, kTextTop = 76.0f, kButtonTop = 128.0f;
constexpr float kButtonHeight = 44.0f, kButtonGap = 16.0f, kBorder = 2.0f;
constexpr ImU32 kShade = IM_COL32(0, 0, 0, 150);
constexpr ImU32 kPanel = IM_COL32(6, 20, 28, 245);
constexpr ImU32 kEdge = IM_COL32(108, 235, 250, 200);
constexpr ImU32 kTitle = IM_COL32(120, 236, 250, 255);
constexpr ImU32 kText = IM_COL32(188, 217, 218, 255);
constexpr ImU32 kButton = IM_COL32(24, 52, 66, 255);
constexpr ImU32 kSelected = IM_COL32(120, 236, 250, 255);
constexpr ImU32 kSelectedText = IM_COL32(4, 18, 24, 255);

void Button(ImDrawList* dl, ImFont* font, float s, ImVec2 at, float width, const char* label,
            bool selected) {
  const ImVec2 end(at.x + width, at.y + kButtonHeight * s);
  dl->AddRectFilled(at, end, selected ? kSelected : kButton, 4 * s);
  const float size = kButtonTextSize * s;
  const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label);
  dl->AddText(font, size,
              ImVec2(at.x + (width - text.x) * 0.5f, at.y + (kButtonHeight * s - text.y) * 0.5f),
              selected ? kSelectedText : kText, label);
}
}  // namespace

void MgrDrawConfirmPopup(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                         const MgrConfirmView& view) {
  const float s = std::min(display.x / kReferenceWidth, display.y / kReferenceHeight);
  const ImVec2 p0((display.x - kWidth * s) * 0.5f, (display.y - kHeight * s) * 0.5f);
  const ImVec2 p1(p0.x + kWidth * s, p0.y + kHeight * s);
  dl->AddRectFilled(ImVec2(0, 0), display, kShade);
  dl->AddRectFilled(p0, p1, kPanel, 8 * s);
  dl->AddRect(p0, p1, kEdge, 8 * s, 0, kBorder * s);

  dl->AddText(fonts.strong, kTitleSize * s, ImVec2(p0.x + kPad * s, p0.y + kTitleTop * s), kTitle,
              "Keep these video settings?");
  const std::string countdown = "Reverting to previous settings in " +
                                std::to_string(view.seconds_left) +
                                (view.seconds_left == 1 ? " second." : " seconds.");
  dl->AddText(fonts.plain, kTextSize * s, ImVec2(p0.x + kPad * s, p0.y + kTextTop * s), kText,
              countdown.c_str());

  const float width = (kWidth - 2 * kPad - kButtonGap) * 0.5f * s;
  const ImVec2 keep(p0.x + kPad * s, p0.y + kButtonTop * s);
  Button(dl, fonts.strong, s, keep, width, "Keep changes", view.keep_selected);
  Button(dl, fonts.strong, s, ImVec2(keep.x + width + kButtonGap * s, keep.y), width, "Revert",
         !view.keep_selected);
}
