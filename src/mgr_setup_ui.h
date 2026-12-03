// Drawing kit for the first-run setup screen: fonts, palette, the key-art
// backdrop and a menu laid out like the game's own (title bar, list, help line).
#pragma once

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rex::ui {
class ImmediateDrawer;
class ImmediateTexture;
}  // namespace rex::ui

namespace mgr_setup_ui {

// Palette (matches the HTML prototype).
inline constexpr ImU32 kVoid = IM_COL32(11, 16, 20, 255);
inline constexpr ImU32 kStorm = IM_COL32(27, 38, 45, 255);
inline constexpr ImU32 kBone = IM_COL32(235, 232, 227, 255);
inline constexpr ImU32 kBody = IM_COL32(207, 203, 197, 255);
inline constexpr ImU32 kAsh = IM_COL32(138, 151, 159, 255);
inline constexpr ImU32 kRed = IM_COL32(196, 20, 29, 255);
inline constexpr ImU32 kRedHot = IM_COL32(255, 42, 53, 255);
// The in-game Options highlight (strip and value arrows, sampled from a 1080p capture).
inline constexpr ImU32 kIce = IM_COL32(133, 255, 255, 255);
inline constexpr ImU32 kLine = IM_COL32(235, 232, 227, 41);
// The light band behind the selected row of the game's lists.
inline constexpr ImU32 kBand = IM_COL32(150, 205, 235, 56);

struct Fonts {
  ImFont* big = nullptr;     // install percentage
  ImFont* bar = nullptr;     // page title up the bar
  ImFont* row = nullptr;     // list rows
  ImFont* help = nullptr;    // help line, bottom right
  ImFont* prompt = nullptr;  // prompt labels
  ImFont* body = nullptr;
  ImFont* label = nullptr;   // small caps labels and hints
  ImFont* mono = nullptr;
  ImFont* mono_small = nullptr;
};
const Fonts& GetFonts();
// Adds the setup faces to the atlas (from Resources/setup/fonts or the build
// dir). Missing files fall back to ImGui's default font.
void LoadFonts(ImFontAtlas* atlas);

// setup/ beside the executable (dev builds) or in Contents/Resources (.app).
std::filesystem::path AssetDir();

// The screen is laid out in design units (kDesignHeight tall) and scaled up
// to the display afterwards; this converts the mouse back for hit tests.
inline constexpr float kDesignHeight = 900.0f;
void SetScale(float scale);
bool MouseIn(ImVec2 a, ImVec2 b);

// Key art behind the panel. Created lazily: textures can only be made while
// the drawer has a frame open.
class Backdrop {
 public:
  void Draw(ImDrawList* dl, ImVec2 size, rex::ui::ImmediateDrawer* drawer);

 private:
  bool tried_ = false;
  int width_ = 0;
  int height_ = 0;
  std::unique_ptr<rex::ui::ImmediateTexture> texture_;
};

// Text helpers. Spaced text adds letter spacing (uppercase labels).
void Text(ImDrawList* dl, ImFont* font, ImVec2 pos, ImU32 color, std::string_view text);
// size 0 draws at the font's loaded size.
float SpacedWidth(ImFont* font, std::string_view text, float spacing, float size = 0);
void SpacedText(ImDrawList* dl, ImFont* font, ImVec2 pos, ImU32 color, std::string_view text,
                float spacing, float size = 0);

// One row of a key/value list.
struct Fact {
  std::string label;
  std::string value;
  bool mono = false;
};

// A check-list row: state 0 pending, 1 passed, 2 failed.
struct CheckRow {
  std::string label;
  std::string value;
  int state = 0;
};

// Lays out a screen's content as the game lays out its menus. The content
// function runs twice per frame: once to measure, once to draw, so it must not
// change state itself; it reports activations through Draw's result.
class Panel {
 public:
  using Content = std::function<void(Panel&)>;

  // Draws the screen and returns the id of the option activated this frame
  // (empty if none). fallback_title goes up the bar when the content sets no Heading.
  std::string Draw(ImDrawList* dl, ImVec2 screen, std::string_view fallback_title, const Content& content,
                   int& focus, bool confirm, bool mouse_enabled);

  // The page title, shown up the bar on the left.
  void Heading(std::string_view text);
  // A line of the help text, shown bottom right.
  void Help(std::string_view text);
  void Paragraph(std::string_view text, ImU32 color = kBody, ImFont* font = nullptr);
  void Facts(const std::vector<Fact>& facts);
  void Checks(const std::vector<CheckRow>& rows);
  void Alert(std::string_view text, ImU32 accent = kRedHot);
  void Progress(float fraction, std::string_view big, std::string_view caption);
  void Stats(const std::vector<Fact>& stats);
  void Log(const std::vector<std::pair<std::string, bool>>& lines);  // (text, current)
  void Option(std::string id, std::string_view label, std::string_view hint = {},
              bool quiet = false);
  void Gap(float height) { y_ += height; }

  float width() const { return width_; }
  int option_count() const { return option_count_; }
  // Left end of the prompt row's baseline, for Prompts().
  ImVec2 FooterAnchor() const { return footer_anchor_; }

 private:
  // Layout in design units: the game's 1280x720 menu positions times 1.25.
  static constexpr float kMenuLeft = 120.0f;
  static constexpr float kMenuTop = 66.0f;
  static constexpr float kBarWidth = 26.0f;
  static constexpr float kBarGap = 16.0f;
  static constexpr float kBarInset = 14.0f;
  static constexpr float kMinBarHeight = 330.0f;
  static constexpr float kColumnWidth = 625.0f;
  static constexpr float kRowHeight = 50.0f;
  static constexpr float kRowSpacing = 3.0f;
  static constexpr float kHelpBottom = 190.0f;  // help top, from the bottom edge
  static constexpr float kHelpWidth = 720.0f;
  static constexpr float kPromptBottom = 70.0f;

  void Begin(ImDrawList* dl, float x, float y, float width, bool measure);
  static void DrawBar(ImDrawList* dl, ImVec2 top_left, float height, const std::string& title);
  static void DrawHelp(ImDrawList* dl, ImVec2 top_right, float wrap, const std::string& text);

  ImDrawList* dl_ = nullptr;
  bool measure_ = true;
  float x_ = 0, y_ = 0, width_ = 0;
  int option_count_ = 0;
  int* focus_ = nullptr;
  bool confirm_ = false;
  bool mouse_enabled_ = true;
  std::string activated_;
  std::string title_;
  std::string help_;
  ImVec2 footer_anchor_{0, 0};
};

// Which keys the bottom-row prompts show.
enum class PromptKeys { kKeyboard, kXbox, kPlayStation };
// Bottom-row input prompts from left_baseline.
void Prompts(ImDrawList* dl, ImVec2 left_baseline, PromptKeys keys, bool with_back);

}  // namespace mgr_setup_ui
