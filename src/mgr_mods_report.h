// Reads modconv-report.json, the report tools/mods/mgr_modconv.py writes into each converted mod.
//
// The report model lives in tools/mods/modconv/report.py (version 2); keep both in step. Only
// the parts the app shows are read: the counts and one reason per file that was not converted.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mgr_mods {

inline constexpr const char* kModconvReportFile = "modconv-report.json";
inline constexpr int kModconvReportVersion = 2;

struct ModconvReport {
  std::string input_kind;  // mod_folder, zip, archive, texmod, save, file
  int converted = 0;
  int reused = 0;
  int skipped = 0;
  int failed = 0;
  int partial = 0;
  std::vector<std::string> problems;  // same order and wording as Report.problems() in report.py
};

// nullopt when the text is not a version 2 report; error says why.
[[nodiscard]] std::optional<ModconvReport> ParseModconvReport(std::string_view json, std::string* error = nullptr);
// nullopt when the file is missing or unreadable (a mod that was never converted has none).
[[nodiscard]] std::optional<ModconvReport> ReadModconvReport(const std::filesystem::path& file,
                                                             std::string* error = nullptr);

}  // namespace mgr_mods
