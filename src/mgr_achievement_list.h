// Drawing for the achievements list and the unlock toast (mgr_toast.cpp owns
// the state and input). ImGui draw-list calls only, inside an ImGui frame.
#pragma once

#include <span>
#include <string>

#include <imgui.h>

namespace rex::system {
struct AchievementInfo;
}
namespace rex::ui {
class ImmediateTexture;
}

struct MgrOverlayFonts {
  ImFont* strong = nullptr;  // titles
  ImFont* plain = nullptr;   // running text
};

struct MgrAchievementRow {
  const rex::system::AchievementInfo* info = nullptr;
  bool unlocked = false;
  rex::ui::ImmediateTexture* icon = nullptr;  // null while missing
};

// One toast at `age` seconds of `duration`: a capsule that grows out of its
// icon circle, holds, then shrinks back and fades. icon may be null.
struct MgrToastView {
  std::string title;
  std::string text;
  rex::ui::ImmediateTexture* icon = nullptr;
  float age = 0.0f;
  float duration = 0.0f;
};
void MgrDrawToast(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                  const MgrToastView& toast);

// The list panel, scrolled down by `scroll` (720p units). Returns the largest
// useful scroll for this content, for the caller to clamp to.
float MgrDrawAchievementList(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                             std::span<const MgrAchievementRow> rows, float scroll);
