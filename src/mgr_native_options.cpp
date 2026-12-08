// Native Xbox 360 Options extension, executable 4B4E080A / 0.0.0.4.
// Reuses the retail UID instances, MCD renderer, row animation states and audio.
// No host UI rendering or host input polling is used by this menu.
#include "mgr_native_options.h"
#include "mgr_game_addresses.h"
#include "mgr_image_mac.h"
#include "mgr_key_capture.h"
#include "mgr_aa_choice.h"
#include "mgr_crash_export.h"
#include "mgr_options_i18n.h"
#include "mgr_option_locks.h"
#include "mgr_quality_preset.h"
#include "mgr_keybind_text.h"
#include "mgr_mods.h"
#include "mgr_mods_paths.h"
#include "mgr_confirm_popup.h"
#include "mgr_display.h"
#include "mgr_display_scale.h"
#include "mgr_options_choice.h"
#include "mgr_options_confirm.h"
#include "mgr_options_dump.h"
#include "mgr_options_pictures.h"
#include "mgr_options_guest.h"
#include "mgr_options_rows.h"
#include "mgr_options_sprite.h"
#include "mgr_options_text.h"
#include "mgr_settings.h"
#include "mgr_toast.h"
#include "mgr_window_mode.h"
#include "native/mgr_native.h"
#include "mgr_pch.h"

#include <rex/cvar.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <cctype>
#include <array>
#include <atomic>
#include <thread>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

REX_EXTERN(Game_UiPlayAnimation);  // Ui::playAnimation(ui, node, state)
REX_EXTERN(Game_OptionGroupSelectRow);  // OptionGroup::selectRow(group, absolute row, selected)
REX_EXTERN(Game_OptionGroupSetActive);  // OptionGroup::setActive(group, active)
REX_EXTERN(Game_PlayMenuSound);  // native menu sound, shared-string argument
REX_EXTERN(Game_OptionsControllerDiagram);  // legend of a controller type
REX_EXTERN(Game_OptionsDescriptionUpdate);  // existing description animation/update
REX_EXTERN(Game_OptionsRowHelpText);        // existing help text for a retail row
REX_EXTERN(Game_OptionGroupExit);  // OptionGroup exit: commit working bytes (r4 = 1) or restore the
                                   // entry copy (r4 = 0)
REX_EXTERN(Game_SaveDataRequest);  // save-data request (mode r3, flag r4); the retail YES path uses
                                   // (6, -1)
REX_EXTERN(Game_UiSetNodeY);  // Ui::setNodeY(owner, node, f1 = y), rounded like the retail cursor

namespace {
using namespace mgr_options_guest;
using mgr_options_rows::Choice;
using mgr_options_rows::ChoiceIndex;
using mgr_options_rows::Option;
using mgr_options_rows::kInternalResolution;
constexpr uint32_t kInput = mgr::game::kMenuInput; // verified lis/addi in 82C71590
constexpr uint32_t kGroupOffsets[] = {28, 296, 564};
// Selection cursor (traced from the retail update, 82C718B0..82C71968): its node
// at +860 animates toward the float target at +956 while +964 is set. Targets
// are row * 44, plus 6 past each group header (rows 6 and 9).
constexpr uint32_t kCursorNode = mgr::game::OptionMenuField(860),
                   kCursorTarget = mgr::game::OptionMenuField(956),
                   kCursorMoving = mgr::game::OptionMenuField(964);
// Group containers (one per OptionGroup) and the node Y that 8293F530 writes
// (node+672+196, a rounded float).
constexpr uint32_t kGroupContainers = mgr::game::OptionMenuField(848);
constexpr uint32_t kNodeX = 864, kNodeY = 868;  // UI node fields (same layout in TU4)
constexpr float kCursorRowStep = 44.0f, kCursorGroupGap = 6.0f;
// Node scale Y (+20, mirrored at +100): the selection band is a 44 unit sprite.
constexpr uint32_t kNodeScaleY = 20, kNodeScaleYMirror = 100;
constexpr int kDisplayFirstRow = 6, kSoundFirstRow = 9;
// cOptionMenu keeps the retail rows as 14 bytes: working values at +925, and the copy
// taken on entry at +939 that Cancel restores (82C40728 with r4 = 0).
constexpr uint32_t kWorkOptions = mgr::game::OptionMenuField(925),
                   kEntryOptions = mgr::game::OptionMenuField(939), kOptionBytes = 14;
// cOptionMenu state: phase (1 = rows active, 4 = leaving), selected row and its
// changed flag, the description widget and its text node.
constexpr uint32_t kPhase = mgr::game::OptionMenuField(920), kRow = mgr::game::OptionMenuField(921),
                   kRowChanged = mgr::game::OptionMenuField(922);
constexpr uint32_t kDescription = mgr::game::OptionMenuField(840),
                   kDescriptionNode = mgr::game::OptionMenuField(864);
constexpr uint32_t kLanguageByte = 6;  // retail LANGUAGE row (see mgr_options_rows.cpp)
constexpr uint32_t kSaveSettingsMode = 6, kSaveNoFlag = 0xFFFFFFFFu;
// Widget pointer of a UI node (all node types), traced 2026-11-26.
constexpr uint32_t kNodeWidget = 1008;
// Sounds played through Sound() (guest addresses of the retail cue ids).
constexpr uint32_t kSoundMove = mgr::game::kSoundMove, kSoundBack = mgr::game::kSoundBack,
                   kSoundSelect = mgr::game::kSoundSelect;
// Bits of the retail input words (tap at kInput+4, repeat at kInput+12).
constexpr uint32_t kTapConfirm = 0x10, kTapCancel = 0x20;
constexpr uint32_t kRepeatUp = 0x8 | 0x40000, kRepeatDown = 0x4 | 0x80000;
constexpr uint32_t kRepeatLeft = 0x1 | 0x10000, kRepeatRight = 0x2 | 0x20000;
// Retail lays most value texts out at x=3 but some slots (group 0 rows 4-5, group 2
// rows 0-2) at x=13, which shows as a stray leading space; all use x=3 here.
constexpr float kValueLayoutX = 3.0f;
// The help text grows upward from its bottom edge, so a 3-line text reaches the
// picture box; it is moved down by one line (UI units) then.
constexpr int kHelpTallLines = 3;
constexpr float kHelpTallShift = 26.0f;
// OptionGroup node ids for the two System slider bars (built by 82C44810).
// Audio has three sliders, so up to 30 segments (the group struct ends at +268).
constexpr uint32_t kSliderSegmentIds = 136, kSliderSegments = 30;
enum class Page { Categories, Retail, Game, Video, Controls, Cheats, Mods };
// AUDIO is the retail sound group (sliders); the retail System and Display rows
// are on the Game page (mgr_options_rows.cpp).
constexpr const char* kCategories[] = {"GAME", "VIDEO", "AUDIO", "CONTROLS", "CHEATS", "MODS"};
constexpr Page kCategoryPages[] = {Page::Game,     Page::Video,  Page::Retail,
                                   Page::Controls, Page::Cheats, Page::Mods};
static_assert(std::size(kCategories) == std::size(kCategoryPages));
constexpr int kAudioCategory = 2, kAudioGroup = 2;
constexpr std::string_view kControllerRow = "retail_controller";
// Row slots per page, stacked in the retail list's three groups. System has 6;
// Display and Audio each have 5 text slots, of which retail uses 3. Longer pages
// scroll through them.
// Display's first row used to draw dark from the pause menu: the retail init greys
// it (mgr_game_options.cpp skips that call while this menu is installed).
constexpr int kGroupRows[] = {6, 5, 5};
constexpr int kGroupSkip[] = {0, 0, 0};
constexpr int kGroupFirstRow[] = {0, 6, 11};
constexpr int kVisibleRows = 16;
// Pages that fill more than the retail 12 rows use closer rows, and sit higher,
// so every slot fits above the button legend.
constexpr int kRetailSlots = 12;
constexpr float kCompactPitch = 36.0f, kCompactShift = -18.0f;
// OptionGroup byte +260 is its row count; selectRow ignores rows past it.
constexpr uint32_t kGroupRowCount = 260;
// Side-strip text node ids per group (Audio's are shifted by one).
constexpr uint32_t kStripIds[][2] = {{5, 6}, {5, 6}, {4, 5}};
// Help text wraps narrow enough to stay right of the bottom row's highlight band.
constexpr size_t kHelpWidth = 40;
// The retail group (0..2) that owns a slot, and the slot's row inside it.
int SlotGroup(int slot) { return slot < kGroupFirstRow[1] ? 0 : slot < kGroupFirstRow[2] ? 1 : 2; }
int SlotLocal(int slot) { return slot - kGroupFirstRow[SlotGroup(slot)]; }
// The retail row (inside its group) that shows a slot.
int RetailLocal(int slot) { return SlotLocal(slot) + kGroupSkip[SlotGroup(slot)]; }

struct Menu {
  uint32_t object = 0;
  uint8_t* base = nullptr;  // guest memory, for rows that edit retail bytes
  Page page = Page::Categories;
  // row indexes Options(); scroll is the option shown in the first slot.
  int row = 0, category = 0, scroll = 0;
  bool ready = false, dirty = false;
  uint32_t scratch = 0;
  // Internal resolution chosen while Options is open, applied when it closes:
  // the rebuild drops the paused game's GPU-only backdrop and takes seconds.
  std::string pending_scale;
  // Retail category view: the selected group's container is lifted into the
  // first slot (raw float bits of its original Y saved), and the cursor targets
  // are offset by the same amount.
  uint32_t lifted_node = 0, lifted_y = 0;
  // Nodes whose Y offset (+868) a custom page changed, with the original bits.
  std::unordered_map<uint32_t, uint32_t> moved;    // node -> original Y offset bits
  std::unordered_map<uint32_t, uint32_t> moved_x;  // node -> original X offset bits
  // The selection node whose scale Y a compact page changed, with the original bits.
  std::unordered_map<uint32_t, uint32_t> cursor_scale;
  // Groups whose row count (+260) a custom page raised, with the original.
  std::unordered_map<uint32_t, uint8_t> row_counts;
  float cursor_bias = 0;
  std::unordered_map<uint32_t, uint32_t> visibility;
  mgr_options_text::TextOverrides text;
  // Side picture: the controller diagram sprite's texture, swapped while a custom
  // page is open. shown_* is the row it currently illustrates.
  mgr_options_sprite::SpriteTexture picture;
  std::string shown_key, shown_value;
  std::filesystem::path config;
  // Video values on entering the page, and the prompt shown when leaving it
  // with any of them changed (mgr_options_confirm.h).
  mgr_options_confirm::Settings video_entry;
  mgr_options_confirm::Confirm confirm;
  // Controls page: the row waiting for a key press (-1 when none), and whether
  // the key replaces the row's keys or is added to them.
  int binding_row = -1;
  bool binding_adds = false;
  // RESET PAGE waits for a second press on its row (-1 when not armed); the
  // result of the last EXPORT LOGS shows as that row's value.
  int armed_row = -1;
  int status_row = -1;
} menu;

void Visible(uint8_t* base, uint32_t owner, uint32_t id, bool visible) {
  const uint32_t node = Node(base, owner, id);
  if (!node) return;
  menu.visibility.try_emplace(node, U32(base, node + 944));
  // Slots retail leaves hidden (original 0) are shown as 1.
  const uint32_t original = menu.visibility.at(node);
  W32(base, node + 944, visible ? (original ? original : 1) : 0);
}
void Restore(uint8_t* base) {
  for (const auto& [node, value] : menu.visibility) W32(base, node + 944, value);
  for (const auto& [node, bits] : menu.moved) W32(base, node + kNodeY, bits);
  menu.moved.clear();
  for (const auto& [node, bits] : menu.moved_x) W32(base, node + kNodeX, bits);
  menu.moved_x.clear();
  for (const auto& [node, bits] : menu.cursor_scale) { W32(base, node + kNodeScaleY, bits); W32(base, node + kNodeScaleYMirror, bits); }
  menu.cursor_scale.clear();
  for (const auto& [group, count] : menu.row_counts) base[group + kGroupRowCount] = count;
  menu.row_counts.clear();
  if (menu.lifted_node) W32(base, menu.lifted_node + kNodeY, menu.lifted_y);
  menu.lifted_node = 0; menu.cursor_bias = 0;
  menu.picture.Restore(base);
  menu.shown_key.clear(); menu.shown_value.clear();
  menu.text.Restore(base);
}

void Sound(PPCContext& ctx, uint8_t* base, uint32_t name) {
  if (!menu.scratch) menu.scratch = REX_KERNEL_STATE()->memory()->SystemHeapAlloc(64);
  if (!menu.scratch) return;
  W32(base, menu.scratch, name); W32(base, menu.scratch + 4, 0); W32(base, menu.scratch + 8, 0);
  Call(ctx, base, Game_PlayMenuSound, menu.scratch);
}
float CursorY(int absolute_row) {
  return absolute_row * kCursorRowStep + (absolute_row >= kDisplayFirstRow ? kCursorGroupGap : 0) +
         (absolute_row >= kSoundFirstRow ? kCursorGroupGap : 0);
}
// The retail page update reads these each frame (82C71DE4); custom pages skip
// that update, so PlaceCursor repeats its positioning call.
int RowCount();
bool Compact() { return RowCount() > kRetailSlots; }
float SlotPitch() { return Compact() ? kCompactPitch : kCursorRowStep; }
// Custom pages stack the three groups without the retail header gap, so every
// row is one pitch below the last (CONTROLS to CHEATS included).
// Category rows are one line, not a label over a value: the band moves up to sit on it.
constexpr float kCategoryBandShift = -8.0f;
float CustomCursorY(int slot) {
  const float shift = menu.page == Page::Categories ? kCategoryBandShift
                      : Compact()                   ? kCompactShift
                                                    : 0.0f;
  return shift + slot * SlotPitch();
}
// Fits the selection band to the row pitch so it does not overlap its neighbours.
void ScaleCursor(uint8_t* base) {
  const uint32_t node = Node(base, menu.object, U32(base, menu.object + kCursorNode));
  if (!node) return;
  menu.cursor_scale.try_emplace(node, U32(base, node + kNodeScaleY));
  const uint32_t bits = Compact() ? std::bit_cast<uint32_t>(kCompactPitch / kCursorRowStep) : menu.cursor_scale.at(node);
  W32(base, node + kNodeScaleY, bits); W32(base, node + kNodeScaleYMirror, bits);
}
void MoveCursor(uint8_t* base, float y) {
  W32(base, menu.object + kCursorTarget, std::bit_cast<uint32_t>(y - menu.cursor_bias));
  W32(base, menu.object + kCursorMoving, 1);
}
void PlaceCursor(PPCContext& ctx, uint8_t* base) {
  PPCContext call = ctx;
  call.r3.u64 = menu.object;
  call.r4.u64 = U32(base, menu.object + kCursorNode);
  call.f1.f64 = std::bit_cast<float>(U32(base, menu.object + kCursorTarget));
  Game_UiSetNodeY(call, base);
}
// Retail keeps only the group holding the cursor active; a selected row of an
// inactive group draws in its dark style. Custom pages span all three groups,
// so the active group follows the selected slot.
void ActivateGroupOf(PPCContext& ctx, uint8_t* base, int slot) {
  for (int i = 0; i < 3; ++i)
    Call(ctx, base, Game_OptionGroupSetActive, menu.object + kGroupOffsets[i], i == SlotGroup(slot));
}
void Highlight(PPCContext& ctx, uint8_t* base, int slot, bool selected) {
  constexpr int kRetailFirstRow[] = {0, kDisplayFirstRow, kSoundFirstRow};
  const int group = SlotGroup(slot);
  Call(ctx, base, Game_OptionGroupSelectRow, menu.object + kGroupOffsets[group],
       uint32_t(kRetailFirstRow[group] + RetailLocal(slot)), selected);
}
struct ModsPageState {
  std::vector<mgr_mods::ModSummary> mods;
  std::vector<std::string> keys, labels, helps;
  std::vector<Option> rows;
  bool loaded = false;
};
// The row label font draws capitals, digits and spaces only; longer names would
// run under the value arrows ("MOUSE SENSITIVITY" is 17 characters).
constexpr size_t kModLabelChars = 28;
ModsPageState& ModsPage() {
  static ModsPageState page;
  return page;
}
// The help draws 4 lines of up to kHelpWidth characters (mgr_options_text.cpp); word wrap
// loses a few per line.
constexpr size_t kModHelpChars = 150;
std::string ModHelp(const mgr_mods::ModSummary& mod) { return mgr_mods::ModHelpText(mod, kModHelpChars); }
void RefreshMods() {
  auto& page = ModsPage();
  page.mods.clear(); page.keys.clear(); page.labels.clear(); page.helps.clear(); page.rows.clear();
  const auto root = MgrModsRoot();
  if (!root.empty()) {
    std::string disabled = mgr_mods::ReadDisabledFile(root);
    const std::string config = rex::cvar::GetFlagByName("mgr_mods_disabled");
    if (!config.empty()) disabled += (disabled.empty() ? "" : ",") + config;
    page.mods = mgr_mods::ListMods(root, disabled);
  }
  for (const auto& mod : page.mods) {
    page.keys.push_back("mod:" + mod.name);
    page.labels.push_back(mgr_mods::DisplayName(mod.name, kModLabelChars));
    page.helps.push_back(ModHelp(mod));
  }
  if (page.mods.empty()) {
    page.keys.emplace_back();
    page.labels.push_back("NO MODS");
    page.helps.push_back(root.empty() ? "No mods folder."
                                      : "Put mod folders under " + root.string() + ".");
  }
  for (size_t i = 0; i < page.labels.size(); ++i)
    page.rows.push_back(Option{page.keys[i].c_str(), page.labels[i].c_str(),
                               page.helps[i].c_str(), {}});
  page.loaded = true;
}
std::span<const Option> Options() {
  switch (menu.page) {
    case Page::Video: return mgr_options_rows::VideoRows();
    case Page::Game: return mgr_options_rows::GameRows();
    case Page::Controls: return mgr_options_rows::ControlRows();
    case Page::Cheats: return mgr_options_rows::CheatRows();
    case Page::Mods:
      if (!ModsPage().loaded) RefreshMods();
      return ModsPage().rows;
    default: return {};
  }
}
const char* PageTitle() {
  switch (menu.page) {
    case Page::Video: return "VIDEO";
    case Page::Game: return "GAME";
    case Page::Controls: return "CONTROLS";
    case Page::Cheats: return "CHEATS";
    case Page::Mods: return "MODS";
    default: return "OPTIONS";
  }
}
int RowCount() {
  return menu.page == Page::Categories ? int(std::size(kCategories)) : int(Options().size());
}
// The retail slot (0..5) that shows the selected row.
int Slot() { return menu.row - menu.scroll; }
// Scrolls just far enough to keep the selected row on screen.
void ScrollToRow() {
  menu.scroll = std::clamp(menu.scroll, std::max(0, menu.row - kVisibleRows + 1), menu.row);
}
bool OnRow(std::string_view key) {
  return menu.row < int(Options().size()) && Options()[menu.row].key == key;
}
bool IsDeferred(const Option& option) { return std::string_view(option.key) == "mgr_resolution_scale"; }
std::string RequestedScale() {
  return menu.pending_scale.empty() ? rex::cvar::GetFlagByName("mgr_resolution_scale") : menu.pending_scale;
}
// A row's current value. ANTI-ALIASING has no cvar of its own: it is read from
// mgr_msaa and mgr_upscaler (mgr_aa_choice.h).
std::string OptionValue(const Option& option) {
  if (option.retail_byte != mgr_options_rows::kNoRetailByte)
    return std::to_string(menu.base[menu.object + kWorkOptions + option.retail_byte]);
  if (IsDeferred(option)) return RequestedScale();
  if (option.key == mgr_quality_preset::kKey)
    return mgr_quality_preset::ValueOf(
        [](std::string_view key) {
          const std::string name(key);
          return OptionValue(Option{name.c_str(), "", "", {}});
        },
        mgrn::MgrNativeMaxMSAA());
  if (option.key == mgr_aa_choice::kKey)
    return mgr_aa_choice::ValueOf(rex::cvar::GetFlagByName("mgr_msaa"),
                                  rex::cvar::GetFlagByName("mgr_upscaler"));
  if (option.key == mgr_window_mode::kKey)
    return mgr_window_mode::ValueOf(rex::cvar::GetFlagByName("fullscreen"),
                                    rex::cvar::GetFlagByName("mgr_fullscreen_spaces"));
  return rex::cvar::GetFlagByName(option.key);
}
// A row's value by key: the Game and Video rows (retail bytes included), else a cvar.
std::string ValueByKey(std::string_view key) {
  for (const auto rows : {mgr_options_rows::GameRows(), mgr_options_rows::VideoRows()})
    for (const auto& option : rows)
      if (std::string_view(option.key) == key) return OptionValue(option);
  return rex::cvar::GetFlagByName(std::string(key));
}
// Why a row cannot be changed right now (mgr_option_locks.h), or empty. Only the settings pages
// lock.
std::string_view LockReason(const Option& option) {
  if (menu.page != Page::Video && menu.page != Page::Game) return {};
  return mgr_option_locks::Reason(option.key, ValueByKey);
}
// Sets a row's cvar (both cvars for ANTI-ALIASING). True when anything changed.
bool SetOptionValue(std::string_view key, std::string_view value) {
  if (key == mgr_quality_preset::kKey) {
    bool changed = false;
    for (const auto& [row, setting] : mgr_quality_preset::SettingsFor(value, mgrn::MgrNativeMaxMSAA()))
      changed = SetOptionValue(row, setting) || changed;
    return changed;
  }
  if (key == mgr_window_mode::kKey) {
    const auto mode = mgr_window_mode::SettingsFor(value);
    // The Space choice first, so entering fullscreen already sees it.
    const bool spaces =
        !mode.spaces.empty() && rex::cvar::SetFlagByName("mgr_fullscreen_spaces", mode.spaces);
    const bool fullscreen = rex::cvar::SetFlagByName("fullscreen", mode.fullscreen);
    return spaces || fullscreen;
  }
  if (key != mgr_aa_choice::kKey)
    return rex::cvar::SetFlagByName(std::string(key), std::string(value));
  const auto settings = mgr_aa_choice::SettingsFor(value);
  const bool msaa = rex::cvar::SetFlagByName("mgr_msaa", settings.msaa);
  const bool upscaler = rex::cvar::SetFlagByName("mgr_upscaler", settings.upscaler);
  return msaa || upscaler;
}
void ApplyPendingScale() {
  if (menu.pending_scale.empty()) return;
  if (rex::cvar::SetFlagByName("mgr_resolution_scale", menu.pending_scale)) {
    menu.dirty = true;
    std::fprintf(stderr, "[mgr-native-options] set mgr_resolution_scale=%s\n", menu.pending_scale.c_str());
  }
  menu.pending_scale.clear();
}
// The row's index in the shown page, or -1.
int IndexOf(const Option& option) {
  const auto index = &option - Options().data();
  return index >= 0 && index < std::ptrdiff_t(Options().size()) ? int(index) : -1;
}
// EXPORT LOGS runs on its own thread (it copies files and waits for ditto);
// the row shows the state it reaches.
enum ExportState : int { kExportIdle, kExportRunning, kExportDone, kExportFailed };
std::atomic<int> exportState{kExportIdle};
// RESET PAGE asks for a second press; EXPORT LOGS shows how it went.
std::string ActionValue(const Option& option) {
  const int index = IndexOf(option);
  if (option.action == mgr_options_rows::Action::ResetPage && index == menu.armed_row)
    return "PRESS AGAIN TO RESET";
  if (option.action != mgr_options_rows::Action::ExportLogs || index != menu.status_row) return {};
  switch (exportState.load()) {
    case kExportRunning: return "EXPORTING";
    case kExportDone: return "EXPORTED TO DESKTOP";
    case kExportFailed: return "EXPORT FAILED";
    default: return {};
  }
}
// Added text in the game's language (the retail LANGUAGE byte).
std::string Tr(std::string_view text) {
  const int language = menu.base ? menu.base[menu.object + kWorkOptions + kLanguageByte] : 1;
  return mgr_options_i18n::Translate(text, language);
}
std::string Value(const Option& option) {
  if (option.action != mgr_options_rows::Action::None) return ActionValue(option);
  if (menu.page == Page::Mods) {
    const std::string_view key(option.key);
    if (key.starts_with("mod:")) {
      const std::string_view name = key.substr(4);
      for (const auto& mod : ModsPage().mods)
        if (mod.name == name) return mod.enabled ? "ON" : "OFF";
    }
    return {};
  }
  if (menu.page == Page::Controls && mgr_options_rows::IsKeyRow(option)) {
    if (menu.binding_row >= 0 && Options()[menu.binding_row].key == option.key) return "PRESS A KEY";
    return mgr_keybind_text::Display(rex::cvar::GetFlagByName(option.key));
  }
  if (!LockReason(option).empty()) return "LOCKED";
  const auto value = OptionValue(option);
  const int index = ChoiceIndex(option.choices, value);
  return index >= 0 ? option.choices[index].label : value;
}
// The retail controller diagram sprite (outer node 9) shows a diagram of the selected
// option on custom pages. Its texture is swapped in guest memory; the blocks outside
// kPictureRegion belong to other sprites of the same texture and are never touched.
constexpr uint32_t kPictureNode = 9;
constexpr mgr_pictures::Region kPictureRegion{0, 0, mgr_pictures::kRegionWidth, mgr_pictures::kRegionHeight};
// The retail diagram box sits at screen x=700; the option list ends near x=630 and the help
// text is right aligned to x=1183, so the box moves right to centre in the free area.
constexpr float kPictureShiftX = 50.0f;
// The in-game crop for the choice matching `value` (assets/options), if one ships.
std::optional<mgr_pictures::Photo> LoadPhoto(const Option& option, const std::string& value) {
  const int index = ChoiceIndex(option.choices, value);
  const std::string_view choice = index >= 0 ? std::string_view(option.choices[index].value) : std::string_view(value);
  const std::string name = mgr_pictures::PhotoFileName(option.key, choice);
  if (name.empty()) return std::nullopt;
  static const std::filesystem::path dir = mgr_image::AssetDir("options");
  mgr_pictures::Photo photo;
  photo.rgba = mgr_image::LoadRgba(dir / name, mgr_pictures::kPictureSize, photo.width, photo.height);
  if (photo.rgba.empty()) return std::nullopt;
  return photo;
}
// The row and value a picture shows: ANTI-ALIASING uses the MSAA or MetalFX
// picture of the setting underneath.
std::pair<Option, std::string> PictureRow(const Option& row) {
  const std::string value = OptionValue(row);
  if (row.key != mgr_aa_choice::kKey) return {row, value};
  const auto settings = mgr_aa_choice::SettingsFor(value);
  Option shown = row;
  const bool metalfx = settings.upscaler != "off";
  shown.key = metalfx ? "mgr_upscaler" : "mgr_msaa";
  return {shown, metalfx ? settings.upscaler : settings.msaa};
}
void UpdatePicture(uint8_t* base) {
  // Mods have nothing to picture, and the cheats need none.
  if (menu.page == Page::Mods || menu.page == Page::Cheats) {
    Visible(base, menu.object, kPictureNode, false);
    return;
  }
  const bool wanted = menu.page != Page::Categories && menu.row < int(Options().size());
  if (!wanted) { Visible(base, menu.object, kPictureNode, false); return; }
  if (OnRow(kControllerRow)) return;  // ShowControllerRow draws the retail diagram
  if (!menu.picture.Attached()) {
    const uint32_t node = Node(base, menu.object, kPictureNode);
    if (!node || !menu.picture.Attach(base, U32(base, node + kNodeWidget))) return;
  }
  const auto [option, value] = PictureRow(Options()[menu.row]);
  if (menu.shown_key != option.key || menu.shown_value != value) {
    // Hiding the sprite node does not stop it drawing and the frame is part of
    // the image, so a row with nothing to show gets a clear image.
    const bool allowed = mgr_pictures::HasPicture(option.key);
    const auto photo = allowed ? LoadPhoto(option, value) : std::nullopt;
    const bool pictured = photo || (allowed && mgr_pictures::HasDiagram(option.key));
    menu.picture.Write(
        base,
        pictured ? mgr_pictures::RenderOptionPicture(option.key, value, photo ? &*photo : nullptr)
                 : mgr_pictures::BlankPicture(),
        kPictureRegion);
    menu.shown_key = option.key; menu.shown_value = value;
  }
  Visible(base, menu.object, kPictureNode, true);
}
float NodeFloat(const uint8_t* base, uint32_t node, uint32_t offset);
void OffsetNodeTo(uint8_t* base, uint32_t node, float target_y);
// Moves a text node so its X lands `target_x` units from its layout X.
void OffsetNodeXTo(uint8_t* base, uint32_t node, float target_x) {
  menu.moved_x.try_emplace(node, U32(base, node + kNodeX));
  W32(base, node + kNodeX, std::bit_cast<uint32_t>(target_x - NodeFloat(base, node, 0)));
}
void PlaceHelp(uint8_t* base, int lines) {
  const uint32_t node = Node(base, menu.object, U32(base, menu.object + kDescriptionNode));
  if (!node) return;
  const auto moved = menu.moved.find(node);
  if (lines >= kHelpTallLines) { OffsetNodeTo(base, node, NodeFloat(base, node, 4) + kHelpTallShift); return; }
  if (moved == menu.moved.end()) return;
  W32(base, node + kNodeY, moved->second);
  menu.moved.erase(moved);
}
// Controls rows: what the keys do, and a key or button another action of the
// same kind (keyboard or controller) also uses.
std::string ControlsHelp(const std::string& help) {
  if (menu.binding_row >= 0) return "Press a key or mouse button. Esc cancels.";
  const auto rows = Options();
  if (menu.row >= int(rows.size())) return help;
  const bool key_row = mgr_options_rows::IsKeyRow(rows[menu.row]);
  std::vector<std::string> values;
  for (const auto& row : rows)
    values.push_back(mgr_options_rows::IsKeyRow(row) == key_row ? rex::cvar::GetFlagByName(row.key)
                                                                : "");
  const int shared = mgr_keybind_text::SharedWith(values, size_t(menu.row));
  std::string text = shared >= 0 ? std::string("Also used by ") + rows[shared].label + ". " : help + (help.empty() ? "" : " ");
  return text + (key_row ? "Enter: change. Right: add a key. Left: default."
                         : "Controller button for this action.");
}
void Labels(uint8_t* base) {
  for (int i = 0; i < kVisibleRows; ++i) {
    const uint32_t group = menu.object + kGroupOffsets[SlotGroup(i)];
    const int slot = RetailLocal(i);
    std::string label, value;
    const int index = menu.scroll + i;
    if (menu.page == Page::Categories) {
      if (i < int(std::size(kCategories))) label = Tr(kCategories[i]);
    } else if (index < int(Options().size())) {
      const auto& option = Options()[index]; label = Tr(option.label); value = Tr(Value(option));
    }
    const bool shown = !label.empty();
    Visible(base, group, U32(base, group + 40 + slot * 4), shown);
    Visible(base, group, U32(base, group + 64 + slot * 4), shown);
    menu.text.Set(base, menu.object, group, U32(base, group + 64 + slot * 4), label, 8);
    Visible(base, group, U32(base, group + 88 + slot * 4), !value.empty());
    if (!value.empty()) menu.text.Set(base, menu.object, group, U32(base, group + 88 + slot * 4), value);
    Visible(base, group, U32(base, group + 112 + slot * 4), menu.page != Page::Categories && index < int(Options().size()));
  }
  // Retail System rows 4 and 5 and the Audio rows are 0-10 sliders (82C4DE90 /
  // 82C4DB40) with ten bar segments each at group+136..; custom rows are choices only.
  for (uint32_t offset : kGroupOffsets) {
    const uint32_t group = menu.object + offset;
    for (uint32_t k = 0; k < kSliderSegments; ++k) {
      const uint32_t id = U32(base, group + kSliderSegmentIds + k * 4);
      if (id) Visible(base, group, id, false);
    }
  }
  // Pages longer than the slots show the selected row's position.
  std::string title = PageTitle();
  if (RowCount() > kVisibleRows)
    title += "  " + std::to_string(menu.row + 1) + "/" + std::to_string(RowCount());
  // Group 0's side strip names the page; group 1's (when shown) holds the
  // position, and group 2's is left blank instead of its retail name.
  const std::string position = title.substr(std::string_view(PageTitle()).size());
  const std::string names[] = {Tr(PageTitle()), position.empty() ? "" : position.substr(2), ""};
  for (int k = 0; k < 3; ++k) {
    const uint32_t strip_group = menu.object + kGroupOffsets[k];
    menu.text.Set(base, menu.object, strip_group, kStripIds[k][0], names[k], 8);
    menu.text.Set(base, menu.object, strip_group, kStripIds[k][1], names[k], 8);
  }
  const char* help = menu.page == Page::Categories ? "" :
      menu.row < int(Options().size()) ? Options()[menu.row].help : "";
  std::string wrapped(help);
  if (OnRow("mgr_resolution_scale")) {
    const auto status = MgrGetResolutionStatus();
    const auto resolution = [](const std::string& scale) -> std::string {
      const double value = std::strtod(scale.c_str(), nullptr);
      return value >= 1.0 ? mgr_display_scale::SizeLabel(value) : "UNAVAILABLE";
    };
    if (!menu.pending_scale.empty())
      wrapped = Value(kInternalResolution) + " when you close Options. Now: " + resolution(status.active) + ".";
    else if (status.state == "active" && (status.requested == status.active || status.requested == "display"))
      wrapped = "Now: " + std::string(resolution(status.active)) + ".";
    else
      wrapped = "Requested: " + Value(kInternalResolution) + ". Active: " + resolution(status.active) + ". " + status.state + ".";
    if (status.state == "failed") wrapped += " " + status.reason.substr(0, 55);
  }
  if (OnRow("mgr_render_target_precision") &&
      rex::cvar::GetFlagByName("mgr_render_target_precision") != MgrActiveRenderTargetPrecision())
    wrapped = "Restart to apply.";
  if (OnRow("mgr_frame_rate") && rex::cvar::GetFlagByName("mgr_frame_rate") == "display")
    wrapped = "This screen: " + std::to_string(MgrDisplayRefreshHz()) + " Hz.";
  // The renderer drops MetalFX when it can't upscale to this resolution, and
  // MSAA while it upscales; say so instead of showing a choice that is not used.
  if (mgrn::NativeRendererActive()) {
    const bool upscaler_wanted = rex::cvar::GetFlagByName("mgr_upscaler") != "off";
    if (OnRow("mgr_anti_aliasing") && upscaler_wanted && !mgrn::MgrNativeUpscalerActive())
      wrapped = "MetalFX off: not available at this resolution.";
    if (OnRow("mgr_global_illumination") &&
        rex::cvar::GetFlagByName("mgr_global_illumination") != "off" &&
        !mgrn::MgrNativeUpscalerActive() && rex::cvar::GetFlagByName("mgr_msaa") != "0")
      wrapped = "Off: needs MetalFX, or anti-aliasing off.";
  }
  if (menu.page != Page::Categories && menu.row < int(Options().size()))
    if (const auto reason = LockReason(Options()[menu.row]); !reason.empty())
      wrapped = "Locked. " + std::string(reason);
  if (menu.page == Page::Controls) wrapped = ControlsHelp(wrapped);
  size_t start = 0;
  while (wrapped.size() - start > kHelpWidth) {
    const size_t at = wrapped.rfind(' ', start + kHelpWidth);
    if (at == std::string::npos || at < start) break;
    wrapped[at] = '\n'; start = at + 1;
  }
  const uint32_t description = U32(base, menu.object + kDescriptionNode);
  Visible(base, menu.object, description, !wrapped.empty());
  if (!wrapped.empty()) menu.text.Set(base, menu.object, menu.object, description, wrapped);
  PlaceHelp(base, 1 + int(std::count(wrapped.begin(), wrapped.end(), '\n')));
  UpdatePicture(base);
}
float NodeFloat(const uint8_t* base, uint32_t node, uint32_t offset) {
  return std::bit_cast<float>(U32(base, node + offset));
}
// Moves a node by writing its Y offset so it lands `y` units from its layout Y.
void OffsetNodeTo(uint8_t* base, uint32_t node, float target_y) {
  menu.moved.try_emplace(node, U32(base, node + kNodeY));
  W32(base, node + kNodeY, std::bit_cast<uint32_t>(target_y - NodeFloat(base, node, 4)));
}
// Packs the slots at kSlotPitch and the groups below one another, so a page can
// use every slot. Restore() puts the retail offsets back.
void LayoutSlots(uint8_t* base) {
  const uint32_t first = Node(base, menu.object, U32(base, menu.object + kGroupContainers));
  if (!first) return;
  const float top = NodeFloat(base, first, 4);
  for (int k = 0; k < 3; ++k) {
    const uint32_t group = menu.object + kGroupOffsets[k];
    menu.row_counts.try_emplace(group, base[group + kGroupRowCount]);
    base[group + kGroupRowCount] = uint8_t(kGroupSkip[k] + kGroupRows[k]);
    for (int i = 0; i < kGroupSkip[k]; ++i)
      for (uint32_t array : {40u, 64u, 88u, 112u})
        Visible(base, group, U32(base, group + array + i * 4), false);
    const uint32_t container = Node(base, menu.object, U32(base, menu.object + kGroupContainers + k * 4));
    if (container) OffsetNodeTo(base, container, top + CustomCursorY(kGroupFirstRow[k]));
    for (int i = kGroupSkip[k]; i < kGroupSkip[k] + kGroupRows[k]; ++i) {
      const uint32_t row = Node(base, group, U32(base, group + 40 + i * 4));
      if (row) OffsetNodeTo(base, row, (i - kGroupSkip[k]) * SlotPitch());
      const uint32_t value = Node(base, group, U32(base, group + 88 + i * 4));
      if (value) OffsetNodeXTo(base, value, kValueLayoutX);
    }
  }
}
// The controller diagram and its legend belong to the retail System page.
void ControllerDiagram(uint8_t* base, bool shown) {
  Visible(base, menu.object, 9, shown);
  for (uint32_t id = 12; id <= 34; ++id) Visible(base, menu.object, id, shown);
}
// Shifts the side picture right of its retail X (restored with the other moved nodes).
void PlacePicture(uint8_t* base) {
  const uint32_t node = Node(base, menu.object, kPictureNode);
  if (!node) return;
  const uint32_t retail = menu.moved_x.try_emplace(node, U32(base, node + kNodeX)).first->second;
  W32(base, node + kNodeX, std::bit_cast<uint32_t>(std::bit_cast<float>(retail) + kPictureShiftX));
}
// The CONTROLLER row shows the retail controller diagram and legend where the
// other rows show their picture.
void ShowControllerRow(PPCContext& ctx, uint8_t* base) {
  const bool shown = menu.page == Page::Game && OnRow(kControllerRow);
  if (shown) {
    menu.picture.Restore(base);
    menu.shown_key.clear();
    menu.shown_value.clear();
    const uint32_t node = Node(base, menu.object, kPictureNode);
    const auto moved = menu.moved_x.find(node);
    if (moved != menu.moved_x.end()) W32(base, node + kNodeX, moved->second);
    ControllerDiagram(base, true);
    Call(ctx, base, Game_OptionsControllerDiagram, menu.object, base[menu.object + kWorkOptions]);
    return;
  }
  ControllerDiagram(base, false);
  PlacePicture(base);
  UpdatePicture(base);
}
// MGR_OPTIONS_START_PAGE=<game|video|controls|cheats|mods> (scripted test runs)
// opens Options on that page instead of the category list.
Page StartPage() {
  const char* name = std::getenv("MGR_OPTIONS_START_PAGE");
  if (!name) return Page::Categories;
  for (size_t i = 0; i < std::size(kCategories); ++i) {
    if (kCategoryPages[i] == Page::Retail) continue;
    std::string label = kCategories[i];
    std::transform(label.begin(), label.end(), label.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    if (label == name) return kCategoryPages[i];
  }
  return Page::Categories;
}
void CustomPage(PPCContext& ctx, uint8_t* base, Page page, int row = 0) {
  if (page == Page::Mods) RefreshMods();
  Restore(base);
  menu.armed_row = menu.status_row = -1;
  menu.page = page; menu.row = row; menu.scroll = 0; ScrollToRow();
  // Groups 1 and 2 only hold the slots past the first six and nine rows.
  for (int k = 0; k < 3; ++k)
    Visible(base, menu.object, U32(base, menu.object + kGroupContainers + k * 4), RowCount() > kGroupFirstRow[k]);
  ControllerDiagram(base, false);
  LayoutSlots(base);
  PlacePicture(base);
  ActivateGroupOf(ctx, base, Slot());
  for (int i = 0; i < kVisibleRows; ++i) Highlight(ctx, base, i, false);
  Highlight(ctx, base, Slot(), true);
  Labels(base);
  ShowControllerRow(ctx, base);
  ScaleCursor(base);
  MoveCursor(base, CustomCursorY(Slot()));
  base[menu.object + kRow] = uint8_t(Slot()); base[menu.object + kRowChanged] = 1;
  std::fprintf(stderr, "[mgr-native-options] page=%d row=%d\n", int(page), row);
}
// The retail Audio view: its rows and sliders stay retail.
void RetailPage(PPCContext& ctx, uint8_t* base) {
  Restore(base); menu.page = Page::Retail;
  constexpr int row = kSoundFirstRow;
  base[menu.object + kRow] = uint8_t(row); base[menu.object + kRowChanged] = 1;
  // Keep the retail view and handlers intact, including its original scrolling.
  for (int i = 0; i < 3; ++i)
    Call(ctx, base, Game_OptionGroupSetActive, menu.object + kGroupOffsets[i], i == kAudioGroup);
  for (int i = 0; i < 12; ++i) {
    const int group = i < 6 ? 0 : i < 9 ? 1 : 2;
    Call(ctx, base, Game_OptionGroupSelectRow, menu.object + kGroupOffsets[group], i, i == row);
  }
  // Show only the sound group: hide the others and lift it into the first
  // group's slot. Restore() puts both back.
  for (int k = 0; k < 3; ++k)
    Visible(base, menu.object, U32(base, menu.object + kGroupContainers + k * 4), k == kAudioGroup);
  ControllerDiagram(base, false);
  // The category list says AUDIO; the retail strip says SOUND.
  const uint32_t strip_group = menu.object + kGroupOffsets[kAudioGroup];
  for (uint32_t id : kStripIds[kAudioGroup])
    menu.text.Set(base, menu.object, strip_group, id, Tr("AUDIO"), 8);
  const uint32_t container =
      Node(base, menu.object, U32(base, menu.object + kGroupContainers + kAudioGroup * 4));
  if (container) {
    menu.lifted_node = container; menu.lifted_y = U32(base, container + kNodeY);
    menu.cursor_bias = CursorY(row);
    W32(base, container + kNodeY,
        std::bit_cast<uint32_t>(std::bit_cast<float>(menu.lifted_y) - menu.cursor_bias));
  }
  Call(ctx, base, Game_OptionsRowHelpText, menu.object, row);
  MoveCursor(base, CursorY(row));
  PlaceCursor(ctx, base);
  std::fprintf(stderr, "[mgr-native-options] retail audio row=%d lift=%.1f\n", row,
               menu.cursor_bias);
}
// Retail up/down crosses into the neighbouring group at its first/last row;
// wrap inside the shown category instead. In-group moves stay retail.
bool RetailWrap(PPCContext& ctx, uint8_t* base, bool up, bool down) {
  if (!up && !down) return false;
  constexpr int first = kSoundFirstRow, last = 11;
  const int row = int8_t(base[menu.object + kRow]);
  if (!((down && row == last) || (up && row == first))) return false;
  const int next = down ? first : last;
  const uint32_t group = menu.object + kGroupOffsets[kAudioGroup];
  Call(ctx, base, Game_OptionGroupSelectRow, group, uint32_t(row), 0);
  Call(ctx, base, Game_OptionGroupSelectRow, group, uint32_t(next), 1);
  base[menu.object + kRow] = uint8_t(next); base[menu.object + kRowChanged] = 1;
  MoveCursor(base, CursorY(next));
  PlaceCursor(ctx, base);
  Call(ctx, base, Game_OptionsRowHelpText, menu.object, uint32_t(next));
  Call(ctx, base, Game_OptionsDescriptionUpdate, U32(base, menu.object + kDescription));
  Sound(ctx, base, kSoundMove);
  std::fprintf(stderr, "[mgr-native-options] retail wrap row=%d\n", next);
  return true;
}
// Retail Confirm shows "Options updated. Proceed?"; YES runs 82C40728(obj, 1) then
// the save request 82C39DD8(6, -1) (82C71448, 82C72208). Cancel, which is also how
// this menu is left, restores the entry copy and saves nothing, so a changed retail
// row was lost. Leaving with changes pending now takes the YES path; the entry copy
// is updated so the retail Cancel that follows restores the same values.
bool RetailChangesPending(const uint8_t* base) {
  return std::memcmp(Guest(base, menu.object + kWorkOptions), Guest(base, menu.object + kEntryOptions), kOptionBytes) != 0;
}
void CommitRetailOptions(PPCContext& ctx, uint8_t* base) {
  if (!RetailChangesPending(base)) return;
  Call(ctx, base, Game_OptionGroupExit, menu.object, 1);
  // 82C39DD8 returns 0 when the write could not be started (82C39E88), else 1.
  const uint32_t accepted = Call(ctx, base, Game_SaveDataRequest, kSaveSettingsMode, kSaveNoFlag);
  std::memcpy(Guest(base, menu.object + kEntryOptions), Guest(base, menu.object + kWorkOptions), kOptionBytes);
  std::fprintf(stderr, "[mgr-native-options] committed retail options; %s\n",
               accepted ? "save requested" : "SAVE REQUEST FAILED");
}
void FreeSession() {
  auto* memory = REX_KERNEL_STATE()->memory();
  menu.text.Free();
  if (menu.scratch) memory->SystemHeapFree(menu.scratch);
  menu.visibility.clear(); menu.moved.clear(); menu.moved_x.clear(); menu.cursor_scale.clear(); menu.row_counts.clear(); menu.scratch = 0; menu.object = 0; menu.ready = false;
  menu.lifted_node = 0; menu.cursor_bias = 0;
  menu.picture.Forget(); menu.shown_key.clear(); menu.shown_value.clear();
}
// MGR_NATIVE_OPTIONS=0 (diagnostic): leave the retail Options menu untouched.
bool Enabled() {
  static const bool enabled = [] {
    const char* value = std::getenv("MGR_NATIVE_OPTIONS");
    return !value || value[0] != '0';
  }();
  return enabled;
}
// The Video page's current values; the deferred internal resolution counts as
// the one that will apply.
mgr_options_confirm::Settings VideoValues() {
  mgr_options_confirm::Settings values;
  for (const auto& option : mgr_options_rows::VideoRows())
    if (option.retail_byte == mgr_options_rows::kNoRetailByte &&
        option.action == mgr_options_rows::Action::None && option.key != mgr_quality_preset::kKey)
      values.push_back({option.key, OptionValue(option)});
  return values;
}
void Undo(const mgr_options_confirm::Settings& changes) {
  for (const auto& change : changes) {
    if (change.key == mgr_options_rows::kInternalResolution.key) {
      menu.pending_scale = change.value == rex::cvar::GetFlagByName(change.key) ? "" : change.value;
    } else if (SetOptionValue(change.key, change.value)) {
      menu.dirty = true;
    }
    std::fprintf(stderr, "[mgr-native-options] reverted %s=%s\n", change.key.c_str(),
                 change.value.c_str());
  }
}
void ShowPopup() {
  const MgrConfirmView view{menu.confirm.SecondsLeft(mgr_options_confirm::Confirm::Clock::now()),
                            menu.confirm.KeepSelected()};
  MgrSetConfirmPopup(&view);
}
void Save() {
  if (menu.dirty) {
    MgrSaveConfig(menu.config);
    menu.dirty = false;
  }
}
void LeavePage(PPCContext& ctx, uint8_t* base) {
  Save();
  CustomPage(ctx, base, Page::Categories, menu.category);
  Sound(ctx, base, kSoundBack);
}
// Leaving Video with changes: asks first. Without a host to draw the window
// (Xenos renderer) the changes are simply kept.
bool AskToKeep() {
  if (menu.page != Page::Video) return false;
  auto changes = mgr_options_confirm::Changed(menu.video_entry, VideoValues());
  if (changes.empty() ||
      !menu.confirm.Open(std::move(changes), mgr_options_confirm::Confirm::Clock::now()))
    return false;
  const MgrConfirmView view{mgr_options_confirm::kConfirmSeconds, true};
  if (MgrSetConfirmPopup(&view)) return true;
  menu.confirm.Keep();
  return false;
}
// While the window is up: left/right choose, confirm takes the choice, cancel or
// the timeout reverts. Either way the page is then left. True when handled.
bool HandleConfirm(PPCContext& ctx, uint8_t* base, uint32_t tapped, uint32_t repeat) {
  if (!menu.confirm.Pending()) return false;
  if (repeat & (kRepeatLeft | kRepeatRight)) {
    menu.confirm.Select(repeat & kRepeatLeft);
    Sound(ctx, base, kSoundMove);
  }
  const bool expired = menu.confirm.Expired(mgr_options_confirm::Confirm::Clock::now());
  if (!expired && !(tapped & (kTapConfirm | kTapCancel))) {
    ShowPopup();
    return true;
  }
  if (!expired && !(tapped & kTapCancel) && menu.confirm.KeepSelected()) {
    menu.confirm.Keep();
    std::fprintf(stderr, "[mgr-native-options] kept changes\n");
  } else {
    Undo(menu.confirm.Revert());
  }
  MgrSetConfirmPopup(nullptr);
  LeavePage(ctx, base);
  return true;
}
// Retail B (82C40728(obj, 0), phase 4 -> 5) then fades out over the Categories page;
// End() restores the retail text before the destructor runs.
bool HandleCancel(PPCContext& ctx, uint8_t* base) {
  if (menu.page == Page::Categories) { CommitRetailOptions(ctx, base); return false; }
  if (!AskToKeep()) LeavePage(ctx, base);
  return true;
}
void Navigate(PPCContext& ctx, uint8_t* base, bool down) {
  const int count = RowCount();
  menu.armed_row = menu.status_row = -1;
  const int previous = Slot();
  Highlight(ctx, base, previous, false);
  menu.row = (menu.row + (down ? 1 : count - 1)) % count;
  ScrollToRow();
  std::fprintf(stderr, "[mgr-native-options] select page=%d row=%d slot=%d\n", int(menu.page), menu.row, Slot());
  if (SlotGroup(Slot()) != SlotGroup(previous)) ActivateGroupOf(ctx, base, Slot());
  Highlight(ctx, base, Slot(), true); base[menu.object + kRow] = uint8_t(Slot());
  MoveCursor(base, CustomCursorY(Slot()));
  Sound(ctx, base, kSoundMove);
}
void EnterCategory(PPCContext& ctx, uint8_t* base) {
  menu.category = menu.row;
  if (menu.row == kAudioCategory)
    RetailPage(ctx, base);
  else
    CustomPage(ctx, base, kCategoryPages[menu.row]);
  if (menu.page == Page::Video) menu.video_entry = VideoValues();
  Sound(ctx, base, kSoundSelect);
}
// Controls page: Enter replaces the row's keys with the next press, Right adds
// the press as another key, Left puts the row's default back.
void StartBinding(PPCContext& ctx, uint8_t* base, bool adds) {
  if (menu.row >= int(Options().size())) return;
  menu.binding_row = menu.row; menu.binding_adds = adds;
  MgrKeyCaptureStart();
  Sound(ctx, base, kSoundSelect);
}
void StopBinding() {
  if (menu.binding_row >= 0) MgrKeyCaptureCancel();
  menu.binding_row = -1;
}
void ResetBinding(PPCContext& ctx, uint8_t* base) {
  if (menu.row >= int(Options().size())) return;
  const char* key = Options()[menu.row].key;
  const auto* info = rex::cvar::GetFlagInfo(key);
  if (info && rex::cvar::SetFlagByName(key, info->default_value)) {
    menu.dirty = true; Sound(ctx, base, kSoundMove);
    std::fprintf(stderr, "[mgr-native-options] reset %s=%s\n", key, info->default_value.c_str());
  }
}
// Gives `key` to the row being bound. A row that used it gets the replaced key
// (mgr_keybind_text::Bind); false when that would leave a row with no key.
bool ApplyBinding(const std::string& key) {
  const auto& rows = Options();
  std::vector<std::string> values;
  for (const auto& row : rows)
    values.push_back(mgr_options_rows::IsKeyRow(row) ? rex::cvar::GetFlagByName(row.key) : "");
  const auto next =
      mgr_keybind_text::Bind(values, size_t(menu.binding_row), key, menu.binding_adds);
  if (next.empty()) {
    std::fprintf(stderr, "[mgr-native-options] refused %s: it is the only key of another action\n",
                 key.c_str());
    return false;
  }
  for (size_t i = 0; i < next.size(); ++i) {
    if (next[i] == values[i] || !rex::cvar::SetFlagByName(rows[i].key, next[i])) continue;
    menu.dirty = true;
    std::fprintf(stderr, "[mgr-native-options] set %s=%s\n", rows[i].key, next[i].c_str());
  }
  return true;
}
// While a key is awaited every menu input is ignored; the controller's cancel
// stops waiting. True when handled.
bool HandleBinding(PPCContext& ctx, uint8_t* base, uint32_t tapped) {
  if (menu.binding_row < 0) return false;
  if (const auto key = MgrKeyCaptureTake()) {
    const bool bound = !key->empty() && ApplyBinding(*key);
    Sound(ctx, base, bound ? kSoundSelect : kSoundBack);
    menu.binding_row = -1;
  } else if (tapped & kTapCancel) {
    StopBinding();
    Sound(ctx, base, kSoundBack);
  }
  return true;
}
// Puts one row's setting back to its default. A retail byte row takes its
// reset value (the first choice unless the row names one); ANTI-ALIASING,
// WINDOW MODE stand for the cvars underneath; the deferred resolution is set pending.
bool ResetRow(const Option& option, uint8_t* base) {
  using mgr_options_rows::kKeepOnReset;
  if (option.action != mgr_options_rows::Action::None || option.key == mgr_quality_preset::kKey)
    return false;
  if (option.retail_byte != mgr_options_rows::kNoRetailByte) {
    if (option.retail_default == kKeepOnReset || option.choices.empty()) return false;
    const int value = option.retail_default >= 0 ? option.retail_default : std::atoi(option.choices[0].value);
    uint8_t& byte = base[menu.object + kWorkOptions + option.retail_byte];
    const bool changed = byte != uint8_t(value);
    byte = uint8_t(value);
    return changed;
  }
  if (IsDeferred(option)) {
    // The size applies when Options closes, like choosing it by hand.
    const auto* info = rex::cvar::GetFlagInfo(option.key);
    if (!info) return false;
    const std::string before = RequestedScale();
    menu.pending_scale = info->default_value == rex::cvar::GetFlagByName(option.key) ? "" : info->default_value;
    return before != RequestedScale();
  }
  std::vector<std::string_view> cvars{option.key};
  if (option.key == mgr_aa_choice::kKey) cvars = {"mgr_msaa", "mgr_upscaler"};
  if (option.key == mgr_window_mode::kKey) cvars = {"fullscreen", "mgr_fullscreen_spaces"};
  bool changed = false;
  for (const std::string_view cvar : cvars) {
    changed = rex::cvar::HasNonDefaultValue(cvar) || changed;
    rex::cvar::ResetToDefault(cvar);
  }
  return changed;
}
void ResetPage(uint8_t* base) {
  bool changed = false;
  for (const Option& option : Options()) changed = ResetRow(option, base) || changed;
  if (changed) menu.dirty = true;
  std::fprintf(stderr, "[mgr-native-options] reset page=%d changed=%d\n", int(menu.page), int(changed));
}
void ExportLogs() {
  if (exportState.exchange(kExportRunning) == kExportRunning) return;  // already running
  char stamp[32];
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
  std::thread([stamp = std::string(stamp)] {
    const auto zip = mgr_crash_export::Export(
        mgr_crash_export::LogsDir(), mgr_crash_export::CrashReportsDir(),
        mgr_crash_export::DesktopDir(), std::filesystem::temp_directory_path(), stamp);
    std::fprintf(stderr, "[mgr-native-options] export logs: %s\n",
                 zip.empty() ? "failed" : zip.string().c_str());
    exportState = zip.empty() ? kExportFailed : kExportDone;
  }).detach();
}
bool OnActionRow() {
  return menu.page != Page::Categories && menu.page != Page::Retail && menu.page != Page::Mods &&
         menu.row < int(Options().size()) &&
         Options()[menu.row].action != mgr_options_rows::Action::None;
}
// Confirm on an action row. RESET PAGE needs a second press on the same row.
void RunAction(PPCContext& ctx, uint8_t* base) {
  using mgr_options_rows::Action;
  const Action action = Options()[menu.row].action;
  if (action == Action::ResetPage && menu.armed_row != menu.row) {
    menu.armed_row = menu.row;
    Sound(ctx, base, kSoundMove);
    return;
  }
  menu.armed_row = -1;
  if (action == Action::ResetPage) ResetPage(base);
  if (action == Action::ExportLogs) { ExportLogs(); menu.status_row = menu.row; }
  Sound(ctx, base, kSoundSelect);
}
// An action can change the row count (MSAA rows, RESET PAGE, a quality preset): keep the highlight
// on a real row.
void ClampRow(PPCContext& ctx, uint8_t* base) {
  if (menu.page == Page::Retail || menu.row < RowCount()) return;
  Highlight(ctx, base, Slot(), false);
  menu.row = std::max(0, RowCount() - 1);
  ScrollToRow();
  Highlight(ctx, base, Slot(), true);
  base[menu.object + kRow] = uint8_t(Slot());
}
void AdjustOption(PPCContext& ctx, uint8_t* base, bool right) {
  if (menu.page == Page::Controls && menu.row < int(Options().size()) &&
      mgr_options_rows::IsKeyRow(Options()[menu.row])) {
    if (right) StartBinding(ctx, base, true);
    else ResetBinding(ctx, base);
    return;
  }
  if (menu.page == Page::Mods) {
    auto& page = ModsPage();
    if (menu.row >= int(page.mods.size())) return;
    const std::string name = page.mods[menu.row].name;
    const auto root = MgrModsRoot();
    if (root.empty()) return;
    const mgr_mods::DisabledLists lists{mgr_mods::ReadDisabledFile(root), rex::cvar::GetFlagByName("mgr_mods_disabled")};
    const auto next = mgr_mods::ToggleMod(lists, name);
    // The file is written first: the config only changes when the file did, so the menu and the
    // next launch agree.
    if (next.file != lists.file && !mgr_mods::WriteDisabledFile(root, next.file)) {
      std::fprintf(stderr, "[mgr-native-options] mods: could not write the disabled list\n");
      MgrShowToast({"Mods", "Could not save the mod list"});
      return;
    }
    // A mod turned off in the config comes back on through the cvar, saved like every other row.
    if (next.config != lists.config && rex::cvar::SetFlagByName("mgr_mods_disabled", next.config)) menu.dirty = true;
    RefreshMods();
    Sound(ctx, base, kSoundMove);
    menu.row = std::min(menu.row, std::max(0, int(Options().size()) - 1));
    return;
  }
  if (menu.row >= int(Options().size()) || Options()[menu.row].choices.empty()) return;
  const auto& option = Options()[menu.row];
  if (!LockReason(option).empty()) return Sound(ctx, base, kSoundBack);
  const bool deferred = IsDeferred(option);
  const std::string current = OptionValue(option);
  const size_t i = size_t(std::max(0, ChoiceIndex(option.choices, current)));
  size_t next = (i + (right ? 1 : option.choices.size() - 1)) % option.choices.size();
  // CUSTOM only reports that the rows below match no preset.
  if (option.key == mgr_quality_preset::kKey && option.choices[next].value == mgr_quality_preset::kCustom)
    next = (next + (right ? 1 : option.choices.size() - 1)) % option.choices.size();
  if (option.retail_byte != mgr_options_rows::kNoRetailByte) {
    // Retail saves and applies the changed bytes when Options is left.
    base[menu.object + kWorkOptions + option.retail_byte] =
        uint8_t(std::atoi(option.choices[next].value));
    Sound(ctx, base, kSoundMove);
    std::fprintf(stderr, "[mgr-native-options] set %s=%s\n", option.key,
                 option.choices[next].value);
  } else if (deferred) {
    const std::string_view value = option.choices[next].value;
    menu.pending_scale = value == rex::cvar::GetFlagByName(option.key) ? "" : std::string(value);
    Sound(ctx, base, kSoundMove);
    std::fprintf(stderr, "[mgr-native-options] pending %s=%s\n", option.key, option.choices[next].value);
  } else if (SetOptionValue(option.key, option.choices[next].value)) {
    menu.dirty = true; Sound(ctx, base, kSoundMove);
    std::fprintf(stderr, "[mgr-native-options] set %s=%s\n", option.key,
                 option.choices[next].value);
  }
}
} // namespace

void MgrNativeOptionsConfigure(const std::filesystem::path& config_path) { menu.config = config_path; }

void MgrNativeOptionsBegin(PPCContext&, uint8_t* base, uint32_t object) {
  if (!Enabled()) return;
  // A session that ended without the destructor hook leaves addresses that may
  // now belong to other objects: release them without writing guest memory.
  if (menu.object && menu.object != object) {
    std::fprintf(stderr, "[mgr-native-options] dropping stale session %08X\n", menu.object);
    // FreeSession also forgets the picture. Restoring it here could overwrite
    // another texture: the WTB magic does not prove the buffer is still ours.
    FreeSession();
  }
  menu.object = object; menu.ready = false; menu.dirty = false; menu.page = Page::Categories; menu.row = menu.category = menu.scroll = 0;
  menu.pending_scale.clear();
  menu.confirm.Keep();  // nothing carries over from an earlier menu
  MgrSetConfirmPopup(nullptr);
  StopBinding();
}

bool MgrNativeOptionsUpdate(PPCContext& ctx, uint8_t* base, uint32_t object) {
  if (!Enabled() || object != menu.object) return false;
  menu.base = base;
  // Phase 0 is the retail fade-in. It only ramps alpha (never node+944 or the
  // text contexts), so the custom page is installed before it is first drawn.
  const uint8_t phase = base[object + kPhase];
  if (!menu.ready) {
    // The UI resource may still be loading on the first frames.
    if (phase > 1 || !Node(base, object, U32(base, object + kGroupContainers))) return false;
    menu.ready = true;
    MgrDumpOptionsLayout(base, menu.object);
    CustomPage(ctx, base, StartPage());
    PlaceCursor(ctx, base);
    return phase == 1;
  }
  if (phase == 0) { Labels(base); return false; }  // retries text that was not ready yet
  if (phase != 1) return false;
  const uint32_t tapped = U32(base, kInput + 4), repeat = U32(base, kInput + 12);
  if ((tapped || repeat) && std::getenv("MGR_OPTIONS_TRACE"))
    std::fprintf(stderr, "[mgr-native-input] tap=%08X repeat=%08X\n", tapped, repeat);
  const bool up = repeat & kRepeatUp, down = repeat & kRepeatDown;
  if (menu.page == Page::Retail) return RetailWrap(ctx, base, up, down);
  if (HandleConfirm(ctx, base, tapped, repeat) || HandleBinding(ctx, base, tapped)) {
    Labels(base);
    PlaceCursor(ctx, base);
    return true;
  }
  if (tapped & kTapCancel) return HandleCancel(ctx, base);
  if (up || down) Navigate(ctx, base, down);
  else if (menu.page == Page::Categories && (tapped & kTapConfirm)) EnterCategory(ctx, base);
  else if ((tapped & kTapConfirm) && OnActionRow()) RunAction(ctx, base);
  else if (menu.page == Page::Controls && (tapped & kTapConfirm)) {
    if (menu.row < int(Options().size()) && !mgr_options_rows::IsKeyRow(Options()[menu.row]))
      AdjustOption(ctx, base, true);
    else
      StartBinding(ctx, base, false);
  } else if (menu.page != Page::Categories && (repeat & (kRepeatLeft | kRepeatRight)))
    AdjustOption(ctx, base, repeat & kRepeatRight);
  ClampRow(ctx, base);
  if (menu.page != Page::Retail) Labels(base);
  // After a move or a change: the CONTROLLER row swaps the picture for the diagram.
  if (menu.page == Page::Game && (up || down || (repeat & (kRepeatLeft | kRepeatRight))))
    ShowControllerRow(ctx, base);
  PlaceCursor(ctx, base);
  Call(ctx, base, Game_OptionsDescriptionUpdate, U32(base, object + kDescription));
  return true;
}

void MgrNativeOptionsAfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t object) {
  if (!Enabled() || menu.object != object || !menu.ready || menu.page != Page::Retail) return;
  if (base[object + kPhase] == 4) {
    // Retail Cancel re-applied the entry copy (82C40728(obj, 0)) but leaves the working
    // copy (+925) alone, so a changed value is still pending and is committed by
    // CommitRetailOptions when the menu is left with B (see its comment).
    base[object + kPhase] = 1;
    CustomPage(ctx, base, Page::Categories, menu.category);
  }
}

void MgrNativeOptionsEnd(uint8_t* base, uint32_t object) {
  if (!Enabled() || object != menu.object) return;
  Undo(menu.confirm.Revert());  // a change nobody kept does not outlive the menu
  MgrSetConfirmPopup(nullptr);
  StopBinding();
  ApplyPendingScale(); Save(); Restore(base);
  FreeSession();
}
