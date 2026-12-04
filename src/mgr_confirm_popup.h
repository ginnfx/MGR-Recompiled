// The "Keep these settings?" window drawn over Options. Input stays with the
// guest menu (mgr_native_options.cpp); this only shows the state.
#pragma once

struct MgrOverlayFonts;

struct ImDrawList;
struct ImVec2;

struct MgrConfirmView {
  int seconds_left = 0;
  bool keep_selected = true;
};

// Presenting thread. `display` is the drawable size in pixels.
void MgrDrawConfirmPopup(ImDrawList* dl, ImVec2 display, const MgrOverlayFonts& fonts,
                         const MgrConfirmView& view);
