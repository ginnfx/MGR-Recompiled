#include "mgr_options_rows.h"

#include "native/mgr_native.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <mutex>
#include <string_view>
#include <vector>

namespace mgr_options_rows {
namespace {
// MGR_OPTIONS_TEST_ROWS upper bound.
constexpr long kMaxTestRows = 64;
constexpr Choice kScaleChoices[] = {{"1280X720", "1"},   {"1920X1080", "1.5"}, {"2560X1440", "2"},
                                    {"3200X1800", "2.5"}, {"3840X2160", "3"},   {"MATCH DISPLAY", "display"}};
// The Xenos renderer's scales (mgr_display_scale::XenosScale).
constexpr std::string_view kXenosScales[] = {"1", "1.5", "2", "3"};
constexpr Choice kBool[] = {{"ON", "true"}, {"OFF", "false"}};
constexpr Choice kWindowMode[] = {
    {"WINDOWED", "windowed"}, {"BORDERLESS", "borderless"}, {"FULLSCREEN", "fullscreen"}};
// Left and right step through these like a slider; any whole 30..240 also works from mgr.toml.
constexpr Choice kRate[] = {
    {"30 FPS", "30"},   {"40 FPS", "40"},   {"45 FPS", "45"},   {"50 FPS", "50"},
    {"60 FPS", "60"},   {"75 FPS", "75"},   {"90 FPS", "90"},   {"100 FPS", "100"},
    {"120 FPS", "120"}, {"144 FPS", "144"}, {"165 FPS", "165"}, {"240 FPS", "240"},
    {"MATCH DISPLAY", "display"}, {"UNLOCKED", "unlocked"}};
constexpr Choice kPacing[] = {{"LOW LATENCY", "true"}, {"COMPATIBILITY", "false"}};
constexpr Choice kFilter[] = {{"GAME DEFAULT", "game"}, {"OFF", "off"}, {"2X", "2x"}, {"4X", "4x"}, {"8X", "8x"}, {"16X", "16x"}};
constexpr Choice kPrecision[] = {{"HIGH (ACCURATE)", "high"}, {"FAST (RESTART REQUIRED)", "fast"}};
constexpr Choice kOutput[] = {{"MATCH GAME", "source"}, {"MATCH DISPLAY", "display"}, {"1920X1080 OUTPUT", "1920x1080"}, {"2560X1440 OUTPUT", "2560x1440"}};
constexpr Choice kLod[] = {{"GAME DEFAULT", "game"}, {"HIGH", "high"}, {"MAXIMUM", "max"}};
constexpr Choice kMsaa[] = {{"OFF", "0"}, {"2X", "2"}, {"4X", "4"}, {"8X", "8"}};
// MetalFX values match mgr_upscaler, MSAA ones are "msaa" + mgr_msaa (mgr_aa_choice.h).
constexpr Choice kAntiAliasing[] = {{"OFF", "off"},
                                    {"MSAA 2X", "msaa2"},
                                    {"MSAA 4X", "msaa4"},
                                    {"MSAA 8X", "msaa8"},
                                    {"METALFX QUALITY", "metalfx_quality"},
                                    {"METALFX BALANCED", "metalfx_balanced"},
                                    {"METALFX PERFORMANCE", "metalfx_performance"}};
constexpr Choice kPreset[] = {
    {"LOW", "low"}, {"MEDIUM", "medium"}, {"HIGH", "high"}, {"ULTRA", "ultra"}, {"CUSTOM", "custom"}};
constexpr Choice kShadow[] = {{"ORIGINAL (1024)", "0"}, {"2048", "2048"}, {"4096", "4096"}};
constexpr Choice kAspect[] = {{"AUTOMATIC", "auto"}, {"16:9", "16:9"}, {"16:10", "16:10"}};
constexpr Choice kGi[] = {{"OFF", "off"}, {"LOW", "low"}, {"HIGH", "high"}};
constexpr Choice kSharpening[] = {{"OFF", "0"}, {"LOW", "0.3"}, {"MEDIUM", "0.6"}, {"HIGH", "1"}};
constexpr Choice kBrightness[] = {{"0.7", "0.7"}, {"0.8", "0.8"}, {"0.9", "0.9"}, {"1.0 (DEFAULT)", "1"},
                                  {"1.1", "1.1"}, {"1.2", "1.2"}, {"1.3", "1.3"}};
// The retail System and Display rows: the choice values are the option bytes.
constexpr Choice kController[] = {
    {"TYPE A", "0"}, {"TYPE B", "1"}, {"TYPE C", "2"}, {"TYPE D", "3"}};
constexpr Choice kOnIsOne[] = {{"ON", "1"}, {"OFF", "0"}};
constexpr Choice kOnIsZero[] = {{"ON", "0"}, {"OFF", "1"}};
constexpr Choice kCamera[] = {{"NORMAL", "0"}, {"REVERSE", "1"}};
constexpr Choice kSteps[] = {{"0", "0"}, {"1", "1"}, {"2", "2"},  {"3", "3"},
                             {"4", "4"}, {"5", "5"}, {"6", "6"},  {"7", "7"},
                             {"8", "8"}, {"9", "9"}, {"10", "10"}};
constexpr Choice kLanguage[] = {{"JAPANESE", "0"}, {"ENGLISH", "1"},  {"DEUTSCH", "2"},
                                {"FRANCAIS", "3"}, {"ITALIANO", "4"}, {"ESPANOL", "5"},
                                {"PORTUGUES", "6"}};
constexpr Choice kMap[] = {{"CAMERA CENTERED", "0"}, {"MAP CENTERED", "1"}};
}  // namespace

const std::span<const Choice> kScale = kScaleChoices;
const Option kInternalResolution = {"mgr_resolution_scale", "INTERNAL RESOLUTION", "Render size. Applies when you close Options.", kScaleChoices};

namespace {
// Last row of every settings page: puts the page's settings back to their defaults.
const Option kResetPage = {"action_reset_page", "RESET PAGE TO DEFAULTS",
                           "Press twice. Language and saved data stay as they are.", {},
                           Renderer::Any, kNoRetailByte, -1, Action::ResetPage};
// Every graphics, video and screen option, in one scrolling page. The retail Display rows
// (captions, map, language) are on the Game page.
const Option kVideo[] = {
    {"mgr_quality_preset", "QUALITY PRESET",
     "Sets anti-aliasing, shadows, lighting, filtering and model detail together.", kPreset,
     Renderer::Native},
    {"mgr_window_mode", "WINDOW MODE",
     "Borderless skips the separate Space. Switching between the two applies next launch.",
     kWindowMode},
    {"mgr_output_resolution", "OUTPUT RESOLUTION", "Size of the final image.", kOutput,
     Renderer::Xenos},
    kInternalResolution,
    {"mgr_anti_aliasing", "ANTI-ALIASING",
     "MSAA smooths edges. MetalFX renders below the output size and upscales, faster.",
     kAntiAliasing, Renderer::Native},
    {"mgr_transparency_aa", "TRANSPARENCY AA", "Smooths hair, fences and foliage.", kBool,
     Renderer::Native},
    {"mgr_shadow_resolution", "SHADOW RESOLUTION", "Sharper shadows.", kShadow, Renderer::Native},
    {"mgr_global_illumination", "GLOBAL ILLUMINATION", "Soft shadows and bounced light.", kGi,
     Renderer::Native},
    {"mgr_aspect_ratio", "ASPECT RATIO", "16:10 shows more above and below.", kAspect,
     Renderer::Native},
    {"mgr_vsync", "VSYNC", "Stops tearing.", kBool},
    {"mgr_frame_rate", "FRAME RATE", "60 is the original.", kRate},
    {"vulkan_nonblocking_guest_present", "FRAME PACING", "", kPacing, Renderer::Xenos},
    {"mgr_brightness", "BRIGHTNESS", "1.0 is the original.", kBrightness, Renderer::Native},
    {"mgr_sharpening", "SHARPENING", "", kSharpening, Renderer::Native},
    {"mgr_texture_filtering", "TEXTURE FILTERING", "Sharper textures at an angle.", kFilter},
    {"mgr_lod", "MODEL DETAIL", "Detail of far away models.", kLod},
    {"mgr_render_target_precision", "RENDERING QUALITY", "Needs a restart.", kPrecision,
     Renderer::Xenos},
    {"mgr_bloom", "BLOOM", "", kBool},
    {"mgr_film_grain", "FILM GRAIN", "", kBool},
    kResetPage,
};

constexpr Choice kPrompts[] = {{"AUTOMATIC", "auto"}, {"KEYBOARD", "keyboard"}, {"XBOX", "xbox"},
                               {"PLAYSTATION 4/5", "playstation"}, {"PLAYSTATION 3", "ps3"}};
constexpr Choice kSensitivity[] = {{"0.25", "0.25"}, {"0.5", "0.5"},   {"0.75", "0.75"},
                                   {"1.0", "1"},     {"1.25", "1.25"}, {"1.5", "1.5"},
                                   {"1.75", "1.75"}, {"2.0", "2"},     {"2.5", "2.5"},
                                   {"3.0", "3"},     {"4.0", "4"},     {"5.0", "5"}};
constexpr Choice kFov[] = {{"50%", "50"},   {"75%", "75"},   {"90%", "90"},
                           {"100% (DEFAULT)", "100"}, {"110%", "110"}, {"125%", "125"},
                           {"150%", "150"}, {"200%", "200"}};
// mgr_subtitle_size (mgr_subtitles.cpp) clamps to 100..150.
constexpr Choice kSubtitleSize[] = {{"100% (DEFAULT)", "100"}, {"125%", "125"}, {"150%", "150"}};
constexpr Choice kGyro[] = {{"OFF", "0"}, {"LOW", "50"}, {"MEDIUM", "100"}, {"HIGH", "200"}};
constexpr Choice kMash[] = {{"OFF", "0"}, {"FAST", "30"}, {"NORMAL", "50"}, {"SLOW", "80"}};
constexpr Choice kRumbleStrength[] = {{"25", "25"}, {"50", "50"}, {"75", "75"}, {"100", "100"}};
const Option kGame[] = {
    {"retail_controller", "CONTROLLER", "", kController, Renderer::Any, 0},
    {"retail_vibration", "VIBRATION", "", kOnIsOne, Renderer::Any, 5},
    {"retail_camera_vertical", "VERTICAL CAMERA", "", kCamera, Renderer::Any, 1},
    {"retail_camera_horizontal", "HORIZONTAL CAMERA", "", kCamera, Renderer::Any, 2},
    {"retail_sensitivity_vertical", "VERTICAL SENSITIVITY", "", kSteps, Renderer::Any, 3, 5},
    {"retail_sensitivity_horizontal", "HORIZONTAL SENSITIVITY", "", kSteps, Renderer::Any, 4, 5},
    {"mgr_prompt_style", "BUTTON PROMPTS", "Automatic follows the last device used.", kPrompts},
    {"mgr_rumble_strength", "RUMBLE STRENGTH", "", kRumbleStrength},
    {"mnk_mouse", "MOUSE CAMERA", "", kBool},
    {"mnk_sensitivity", "MOUSE SENSITIVITY", "", kSensitivity},
    {"mgr_fov_percent", "FIELD OF VIEW",
     "Larger sees more of the room. Applies to the main view, not shadows.", kFov,
     Renderer::Native},
    {"retail_captions", "CAPTIONS", "", kOnIsZero, Renderer::Any, 8},
    {"retail_map", "MAP ORIENTATION", "Which way the radar map turns.", kMap, Renderer::Any, 7},
    {"retail_language", "LANGUAGE", "Applies when you close Options.", kLanguage, Renderer::Any, 6,
     kKeepOnReset},
    {"mgr_hide_hud", "HIDE HUD", "Hides health, fuel and prompts, for screenshots.", kBool,
     Renderer::Native},
    {"mgr_gyro_aim", "GYRO AIM", "Aims cuts in Blade Mode with a controller's motion sensor.",
     kGyro},
    {"mgr_gyro_invert_y", "GYRO INVERT VERTICAL", "", kBool},
    {"mgr_subtitle_size", "SUBTITLE SIZE", "Bigger subtitles for spoken lines.", kSubtitleSize},
    {"mgr_hold_to_mash", "HOLD TO MASH", "Holding A or B repeats it, for button-mashing prompts.",
     kMash},
    {"mgr_pause_in_background", "PAUSE IN BACKGROUND", "", kBool},
    {"mgr_mute_in_background", "MUTE IN BACKGROUND", "", kBool},
    {"mgr_skip_intro_logos", "SKIP INTRO LOGOS", "Next launch.", kBool},
    {"mgr_skip_credits", "SKIP CREDITS", "", kBool},
    {"mgr_frametime_log", "FRAMETIME LOG", "Writes frame times to the logs folder. Next launch.",
     kBool},
    {"action_export_logs",
     "EXPORT LOGS",
     "Zips the latest logs and crash reports to the Desktop for a bug report.",
     {},
     Renderer::Any,
     kNoRetailByte,
     -1,
     Action::ExportLogs},
    kResetPage,
};

// Keyboard and mouse binds, named after the PC release's actions. The values
// are keybind lists, changed by pressing a key (mgr_native_options.cpp).
const Choice kPadInput[] = {{"A", "A"},
                            {"B", "B"},
                            {"X", "X"},
                            {"Y", "Y"},
                            {"LB", "LB"},
                            {"RB", "RB"},
                            {"LT", "LT"},
                            {"RT", "RT"},
                            {"L STICK PRESS", "LS"},
                            {"R STICK PRESS", "RS"},
                            {"BACK", "BACK"},
                            {"START", "START"}};

const Option kControls[] = {
    {"keybind_lstick_up", "MOVE FORWARD", "", {}},
    {"keybind_lstick_down", "MOVE BACK", "", {}},
    {"keybind_lstick_left", "MOVE LEFT", "", {}},
    {"keybind_lstick_right", "MOVE RIGHT", "", {}},
    {"keybind_a", "JUMP / CONFIRM", "", {}},
    {"keybind_b", "ACTION / CANCEL", "Zandatsu, pick up, activate.", {}},
    {"keybind_x", "LIGHT ATTACK", "", {}},
    {"keybind_y", "STRONG ATTACK", "", {}},
    {"keybind_left_trigger", "BLADE MODE", "", {}},
    {"keybind_right_trigger", "NINJA RUN", "", {}},
    {"keybind_left_shoulder", "USE SUB-WEAPON", "", {}},
    {"keybind_right_shoulder", "TARGET", "", {}},
    {"keybind_rstick_press", "CENTER CAMERA", "", {}},
    {"keybind_dpad_up", "AR MODE", "", {}},
    {"keybind_dpad_left", "SUB-WEAPON SELECT", "", {}},
    {"keybind_dpad_right", "ITEMS", "", {}},
    {"keybind_dpad_down", "D-PAD DOWN", "", {}},
    {"keybind_back", "CODEC", "", {}},
    {"keybind_start", "PAUSE", "", {}},
    {"keybind_rstick_up", "CAMERA UP", "Also aims cuts in Blade Mode.", {}},
    {"keybind_rstick_down", "CAMERA DOWN", "Also aims cuts in Blade Mode.", {}},
    {"keybind_rstick_left", "CAMERA LEFT", "Also aims cuts in Blade Mode.", {}},
    {"keybind_rstick_right", "CAMERA RIGHT", "Also aims cuts in Blade Mode.", {}},
    {"keybind_lstick_press", "LEFT STICK PRESS", "", {}},
    // Controller: the button or trigger each action reads (pad_* cvars).
    {"pad_a", "PAD JUMP / CONFIRM", "", kPadInput},
    {"pad_b", "PAD ACTION / CANCEL", "", kPadInput},
    {"pad_x", "PAD LIGHT ATTACK", "", kPadInput},
    {"pad_y", "PAD STRONG ATTACK", "", kPadInput},
    {"pad_left_trigger", "PAD BLADE MODE", "", kPadInput},
    {"pad_right_trigger", "PAD NINJA RUN", "", kPadInput},
    {"pad_left_shoulder", "PAD USE SUB-WEAPON", "", kPadInput},
    {"pad_right_shoulder", "PAD TARGET", "", kPadInput},
    {"pad_rstick_press", "PAD CENTER CAMERA", "", kPadInput},
    {"pad_lstick_press", "PAD LEFT STICK PRESS", "", kPadInput},
    {"pad_back", "PAD CODEC", "", kPadInput},
    {"pad_start", "PAD PAUSE", "", kPadInput},
    kResetPage,
};

const Option kCheats[] = {
  {"mgr_cheat_infinite_health", "INFINITE HEALTH", "", kBool},
  {"mgr_cheat_one_hit_kill", "ONE HIT KILL", "", kBool},
  {"mgr_cheat_infinite_blade_mode", "INFINITE BLADE MODE", "", kBool},
  {"mgr_cheat_infinite_items", "INFINITE ITEMS", "", kBool},
  kResetPage,
};

// A list that depends on the GPU's MSAA limit. It is rebuilt when that limit changes (a first call
// before the GPU is up sees 1), and older lists stay alive for spans already handed out.
template <typename T>
class ByMsaa {
 public:
  template <typename Build>
  std::span<const T> Get(Build&& build) {
    const int max = mgrn::MgrNativeMaxMSAA();
    std::lock_guard lock(mutex_);
    if (generations_.empty() || max != built_for_) {
      generations_.push_back(std::make_unique<const std::vector<T>>(build()));
      built_for_ = max;
    }
    return *generations_.back();
  }

 private:
  std::mutex mutex_;
  std::vector<std::unique_ptr<const std::vector<T>>> generations_;
  int built_for_ = -1;
};

// The anti-aliasing choices without MSAA levels this GPU cannot draw.
std::span<const Choice> SupportedAntiAliasing() {
  static ByMsaa<Choice> cache;
  return cache.Get([] {
    std::vector<Choice> levels;
    std::copy_if(std::begin(kAntiAliasing), std::end(kAntiAliasing), std::back_inserter(levels),
                 [](const Choice& c) {
                   const std::string_view value = c.value;
                   return value.substr(0, 4) != "msaa" ||
                          std::atoi(c.value + 4) <= mgrn::MgrNativeMaxMSAA();
                 });
    return levels;
  });
}

std::span<const Choice> SupportedMsaa() {
  static ByMsaa<Choice> cache;
  return cache.Get([] {
    std::vector<Choice> levels;
    std::copy_if(std::begin(kMsaa), std::end(kMsaa), std::back_inserter(levels),
                 [](const Choice& c) { return std::atoi(c.value) <= mgrn::MgrNativeMaxMSAA(); });
    return levels;
  });
}
std::span<const Choice> XenosScaleChoices() {
  static const std::vector<Choice> shown = [] {
    std::vector<Choice> scales;
    std::copy_if(std::begin(kScaleChoices), std::end(kScaleChoices), std::back_inserter(scales), [](const Choice& c) {
      return std::find(std::begin(kXenosScales), std::end(kXenosScales), c.value) != std::end(kXenosScales);
    });
    return scales;
  }();
  return shown;
}
// The rows of a page that apply to this run's renderer (fixed at launch).
std::vector<Option> ForRenderer(std::span<const Option> all) {
  const Renderer active = mgrn::NativeRendererActive() ? Renderer::Native : Renderer::Xenos;
  std::vector<Option> shown;
  for (Option option : all) {
    if (option.renderer != Renderer::Any && option.renderer != active) continue;
    if (std::string_view(option.key) == "mgr_msaa") option.choices = SupportedMsaa();
    if (std::string_view(option.key) == "mgr_anti_aliasing")
      option.choices = SupportedAntiAliasing();
    if (std::string_view(option.key) == "mgr_resolution_scale" && active == Renderer::Xenos)
      option.choices = XenosScaleChoices();
    shown.push_back(option);
  }
  // MGR_OPTIONS_TEST_ROWS=<n> (diagnostic): repeat the rows up to n, to exercise scrolling.
  static const size_t wanted = [] {
    const char* text = std::getenv("MGR_OPTIONS_TEST_ROWS");
    return text ? size_t(std::clamp(std::strtol(text, nullptr, 10), 0L, kMaxTestRows)) : size_t(0);
  }();
  for (size_t i = 0; wanted && !shown.empty() && shown.size() < wanted; ++i) shown.push_back(shown[i]);
  return shown;
}
}  // namespace

std::span<const Option> VideoRows() {
  static ByMsaa<Option> cache;
  return cache.Get([] { return ForRenderer(kVideo); });
}
std::span<const Option> VideoRowsWithoutMsaa() {
  static ByMsaa<Option> cache;
  return cache.Get([] {
    std::vector<Option> shown;
    const auto all = VideoRows();
    std::copy_if(all.begin(), all.end(), std::back_inserter(shown), [](const Option& option) {
      return std::string_view(option.key) != "mgr_transparency_aa";
    });
    return shown;
  });
}
std::span<const Option> GameRows() {
  static ByMsaa<Option> cache;
  return cache.Get([] { return ForRenderer(kGame); });
}

std::span<const Option> CheatRows() { return kCheats; }
std::span<const Option> ControlRows() { return kControls; }

}  // namespace mgr_options_rows
