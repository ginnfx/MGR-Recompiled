// Checks for the quality presets, the translated menu text and the log export.
#include "mgr_crash_export.h"
#include "mgr_options_i18n.h"
#include "mgr_quality_preset.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>

namespace fs = std::filesystem;

namespace {
void Presets() {
  using namespace mgr_quality_preset;
  std::map<std::string, std::string> rows;
  const auto get = [&](std::string_view key) { return rows[std::string(key)]; };
  for (const char* name : {"low", "medium", "high", "ultra"}) {
    for (const auto& [key, value] : SettingsFor(name, 8)) rows[key] = value;
    assert(ValueOf(get, 8) == name);
  }
  // A changed row leaves no preset.
  rows["mgr_lod"] = "game";
  assert(ValueOf(get, 8) == "custom");
  // The GPU's MSAA limit lowers the levels, and the preset still reads back.
  for (const auto& [key, value] : SettingsFor("ultra", 4)) rows[key] = value;
  assert(rows["mgr_anti_aliasing"] == "msaa4" && ValueOf(get, 4) == "ultra");
  assert(SettingsFor("low", 8).front().second == "off");
  assert(SettingsFor("custom", 8).empty() && SettingsFor("", 8).empty());
  // Transparency AA is hidden with AA off, so it does not decide the preset.
  for (const auto& [key, value] : SettingsFor("low", 8)) rows[key] = value;
  rows["mgr_transparency_aa"] = "true";
  assert(ValueOf(get, 8) == "low");
  // A numeric cvar read back as text still matches ("0" vs "0.000000").
  rows["mgr_shadow_resolution"] = "0.000000";
  assert(ValueOf(get, 8) == "low");
}

void Translations() {
  using mgr_options_i18n::Translate;
  assert(Translate("VIDEO", 1) == "VIDEO" && Translate("CONTROLS", 1) == "CONTROLS");
  assert(Translate("CONTROLS", 2) == "STEUERUNG" && Translate("CONTROLS", 3) == "COMMANDES");
  assert(Translate("CONTROLS", 4) == "COMANDI" && Translate("CONTROLS", 5) == "CONTROLES");
  assert(Translate("LANGUAGE", 6) == "IDIOMA");
  // Japanese has no glyphs in the menu font: English stays.
  assert(Translate("CONTROLS", 0) == "CONTROLS");
  assert(Translate("UNKNOWN ROW", 2) == "UNKNOWN ROW");
  assert(Translate("CONTROLS", 7) == "CONTROLS" && Translate("CONTROLS", -1) == "CONTROLS");
  assert(Translate("PAD JUMP / CONFIRM", 2) == "PAD SPRINGEN / OK");
  assert(Translate("PAD BLADE MODE", 3) == "PAD BLADE MODE");
  assert(Translate("ON", 2) == "EIN" && Translate("OFF", 2) == "AUS");
  // Every translation fits the label width and uses only glyphs the fonts have.
  const char* english[] = {"WINDOW MODE", "SENSIBILITY", "VERTICAL SENSITIVITY",
                           "HORIZONTAL SENSITIVITY", "PAUSE IN BACKGROUND", "MUTE IN BACKGROUND",
                           "SKIP CREDITS", "RESET PAGE TO DEFAULTS", "EXPORT LOGS",
                           "PAD USE SUB-WEAPON", "PAD SUB-WEAPON SELECT", "INFINITE BLADE MODE",
                           "PRESS A KEY", "CAMERA CENTERED", "ONE HIT KILL"};
  for (const char* text : english)
    for (int language = 2; language <= 6; ++language) {
      const std::string out = Translate(text, language);
      assert(out.size() <= mgr_options_i18n::kMaxLabel);
      for (const char c : out) assert((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '/' || c == '-');
    }
}

void EveryLabelFits() {
  using namespace mgr_options_i18n;
  assert(EntryCount() > 0);
  for (size_t i = 0; i < EntryCount(); ++i)
    for (int language = 2; language <= 6; ++language) {
      const std::string out = Translate(EnglishAt(i), language);
      assert(!out.empty() && out.size() <= kMaxLabel);
    }
}

void LogExport() {
  using namespace mgr_crash_export;
  const fs::path root = fs::temp_directory_path() / "mgr_menu_extras_test";
  fs::remove_all(root);
  fs::create_directories(root / "logs");
  fs::create_directories(root / "reports");
  fs::create_directories(root / "desktop");
  fs::create_directories(root / "scratch");
  for (int i = 0; i < 7; ++i) {
    std::ofstream(root / "logs" / ("mgr-" + std::to_string(i) + ".log")) << "log " << i;
    fs::last_write_time(root / "logs" / ("mgr-" + std::to_string(i) + ".log"),
                        fs::file_time_type::clock::now() + std::chrono::seconds(i));
  }
  std::ofstream(root / "logs" / "notes.bin") << "x";
  std::ofstream(root / "reports" / "mgr-2026.ips") << "crash";
  std::ofstream(root / "reports" / "Safari-2026.ips") << "other app";

  const auto logs = Newest(root / "logs", {}, {".log"}, kMaxLogs);
  assert(logs.size() == kMaxLogs && logs.front().filename() == "mgr-6.log");
  assert(Newest(root / "reports", {"mgr"}, {".ips"}, 5).size() == 1);
  assert(Newest(root / "missing", {}, {}, 5).empty());

  const fs::path zip = Export(root / "logs", root / "reports", root / "desktop", root / "scratch", "T");
  assert(zip == root / "desktop" / "MGR-Recompiled-Report-T.zip");
  assert(fs::exists(zip) && fs::file_size(zip) > 100);
  assert(fs::is_empty(root / "scratch"));  // the staging folder is gone
  // Nowhere to write (the "desktop" is a file): no archive and no exception.
  assert(Export(root / "logs", root / "reports", root / "logs" / "notes.bin", root / "scratch", "U").empty());
  assert(fs::is_empty(root / "scratch"));
  fs::remove_all(root);
}
}  // namespace

int main() {
  Presets();
  Translations();
  EveryLabelFits();
  LogExport();
  std::puts("menu_extras: ok");
  return 0;
}
