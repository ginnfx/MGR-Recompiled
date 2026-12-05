// Checks for mgr_keybind_text (src/mgr_keybind_text.h).
#include "mgr_keybind_text.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace mgr_keybind_text;

int main() {
  assert((Tokens(" Space , Return,,") == std::vector<std::string>{"Space", "Return"}));
  assert(Tokens("").empty());

  // Modifier order, spelling and case do not matter; a lone modifier is a key.
  assert(Identity("Shift+Control+A") == Identity("ctrl+shift+a"));
  assert(Identity("Shift+Up") != Identity("Up"));
  assert(Identity("Shift") == Identity("shift") && Identity("Ctrl") == Identity("Control"));

  assert(Display("Space,Return") == "SPACE / RETURN" && Display("") == "NONE");

  assert(Add("Space", "Return") == "Space,Return");
  assert(Add("Space,Return", "space") == "Space,Return");
  assert(Add("", "LMB") == "LMB");

  const std::vector<std::string> binds = {"Space,Return", "F", "LMB", "return", "Shift+Up", "Up"};
  assert(SharedWith(binds, 0) == 3 && SharedWith(binds, 3) == 0);
  assert(SharedWith(binds, 1) == -1 && SharedWith(binds, 4) == -1 && SharedWith(binds, 9) == -1);

  // A key already used elsewhere swaps: the other row gets the replaced key.
  const std::vector<std::string> pads = {"Shift", "Control", "", "C"};
  assert((Bind(pads, 1, "Shift", false) == std::vector<std::string>{"Control", "Shift", "", "C"}));
  // Adding moves the key; the other row keeps its remaining keys.
  const std::vector<std::string> multi = {"Space,Return", "F", ""};
  assert((Bind(multi, 1, "return", true) == std::vector<std::string>{"Space", "F,return", ""}));
  // Adding the only key of another row would leave it unbound: refused.
  assert(Bind(pads, 3, "Shift", true).empty());
  // Rows that are not key rows (empty) and unrelated rows are untouched.
  assert((Bind(pads, 0, "X", false) == std::vector<std::string>{"X", "Control", "", "C"}));
  assert(Chord("A", true, true, false) == "Control+Shift+A" && Chord("Space", false, false, false) == "Space");
  std::puts("keybind_text: ok");
  return 0;
}
