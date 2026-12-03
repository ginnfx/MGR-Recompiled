// Checks for mgr_options_rows::ChoiceIndex (src/mgr_options_choice.h).
#include "mgr_options_choice.h"

#include <cassert>
#include <cstdio>

using mgr_options_rows::Choice;
using mgr_options_rows::ChoiceIndex;

namespace {
constexpr Choice kSensitivity[] = {{"0.5", "0.5"}, {"1.0", "1"}, {"2.0", "2"}, {"3.0", "3"}};
constexpr Choice kFilter[] = {{"GAME DEFAULT", "game"}, {"OFF", "off"}, {"2X", "2x"}};
}  // namespace

int main() {
  // Exact and numerically equal matches.
  assert(ChoiceIndex(kSensitivity, "2") == 2);
  assert(ChoiceIndex(kSensitivity, "1.000000") == 1);
  assert(ChoiceIndex(kFilter, "off") == 1);
  // A number outside the list picks the closest choice.
  assert(ChoiceIndex(kSensitivity, "1.25") == 1);
  assert(ChoiceIndex(kSensitivity, "9") == 3);
  assert(ChoiceIndex(kSensitivity, "0.1") == 0);
  // Unknown text and empty values match nothing.
  assert(ChoiceIndex(kFilter, "32x") == -1);
  assert(ChoiceIndex(kSensitivity, "") == -1);
  assert(ChoiceIndex(kSensitivity, "abc") == -1);
  std::puts("options_choice: ok");
  return 0;
}
