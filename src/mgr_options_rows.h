// Rows of the custom Options pages (Video, Misc): labels, help and the choices
// each cvar cycles through.
#pragma once

#include <span>

namespace mgr_options_rows {

struct Choice {
  const char* label;
  const char* value;
};
// Renderer an option applies to; rows for the other renderer are hidden.
enum class Renderer { Any, Native, Xenos };
// Not a retail row (see Option::retail_byte).
inline constexpr int kNoRetailByte = -1;
inline constexpr int kKeepOnReset = -2;
// What confirm does on a row that is not a setting.
enum class Action { None, ResetPage, ExportLogs };
struct Option {
  const char* key;
  const char* label;
  const char* help;
  std::span<const Choice> choices;
  Renderer renderer = Renderer::Any;
  // Index into the retail option bytes (cOptionMenu +925) the row edits instead
  // of a cvar; the choice values are the byte values.
  int retail_byte = kNoRetailByte;
  // Reset-to-defaults value of a retail byte row: -1 is the first choice,
  // kKeepOnReset leaves the row alone (the language).
  int retail_default = -1;
  // A row with no value: confirm runs it.
  Action action = Action::None;
};

extern const Option kInternalResolution;
// Internal resolution scale choices (also used to name the active resolution).
extern const std::span<const Choice> kScale;

// The rows that apply to this run's renderer (fixed at launch), computed once.
std::span<const Option> VideoRows();
// VideoRows() without the rows that only work with MSAA on.
std::span<const Option> VideoRowsWithoutMsaa();
std::span<const Option> GameRows();
std::span<const Option> CheatRows();
// Keyboard and mouse binds (keybind_* cvars, rows with no choices), then the
// controller remap (pad_* cvars, rows with choices).
std::span<const Option> ControlRows();
// A keyboard bind row on the Controls page.
inline bool IsKeyRow(const Option& option) {
  return option.choices.empty() && option.action == Action::None;
}

}  // namespace mgr_options_rows
