// Matches a cvar's text value to one of an Options row's choices.
#pragma once

#include "mgr_options_rows.h"

#include <cmath>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>

namespace mgr_options_rows {

// The whole text as a number ("1.000000", "0.3"), or nothing.
inline std::optional<double> ParseNumber(const std::string& text) {
  if (text.empty()) return std::nullopt;
  char* end = nullptr;
  const double number = std::strtod(text.c_str(), &end);
  if (end == text.c_str() || *end != '\0') return std::nullopt;
  return number;
}

// Double cvars read back as "1.000000"; those compare to "1" numerically.
inline bool IsChoice(const std::string& value, const char* choice) {
  if (value == choice) return true;
  const auto a = ParseNumber(value), b = ParseNumber(choice);
  return a && b && *a == *b;
}

// The choice `value` selects: an exact (or numerically equal) match, else the
// numerically closest choice for a number set outside the list (a sensitivity
// of 1.25 shows as 1.0), else -1.
inline int ChoiceIndex(std::span<const Choice> choices, const std::string& value) {
  for (size_t i = 0; i < choices.size(); ++i)
    if (IsChoice(value, choices[i].value)) return int(i);
  const auto number = ParseNumber(value);
  if (!number) return -1;
  int best = -1;
  double best_distance = 0;
  for (size_t i = 0; i < choices.size(); ++i) {
    const auto candidate = ParseNumber(choices[i].value);
    if (!candidate) continue;
    const double distance = std::fabs(*candidate - *number);
    if (best < 0 || distance < best_distance) { best = int(i); best_distance = distance; }
  }
  return best;
}

}  // namespace mgr_options_rows
