// Keybind cvar values ("Space,Return", "Shift+Up"): split, compare, show, and
// edit them for the Controls page. Names are those of rex/ui/keybinds.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mgr_keybind_text {

inline std::string_view Trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

// The comma-separated alternatives, trimmed, empty ones dropped.
inline std::vector<std::string> Tokens(std::string_view value) {
  std::vector<std::string> out;
  while (!value.empty()) {
    const size_t end = std::min(value.find(','), value.size());
    const auto token = Trim(value.substr(0, end));
    if (!token.empty()) out.emplace_back(token);
    value.remove_prefix(std::min(end + 1, value.size()));
  }
  return out;
}

// One key with its modifiers in a fixed order, case folded, so "ctrl+shift+a"
// and "Shift+Control+A" compare equal. A lone modifier is its own key.
inline std::string Identity(std::string_view token) {
  unsigned modifiers = 0;
  for (;;) {
    const size_t plus = token.find('+');
    if (plus == std::string_view::npos || plus == 0) break;
    std::string head(Trim(token.substr(0, plus)));
    std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (head == "shift") modifiers |= 1;
    else if (head == "control" || head == "ctrl") modifiers |= 2;
    else if (head == "alt") modifiers |= 4;
    else break;
    token.remove_prefix(plus + 1);
  }
  std::string key(Trim(token));
  std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  if (key == "ctrl") key = "control";
  return std::to_string(modifiers) + ":" + key;
}

// "Space,Return" -> "SPACE / RETURN"; "NONE" when nothing is bound.
inline std::string Display(std::string_view value) {
  std::string text;
  for (const auto& token : Tokens(value)) {
    if (!text.empty()) text += " / ";
    text += token;
  }
  if (text.empty()) return "NONE";
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::toupper(c)); });
  return text;
}

// `value` with `key` added as another alternative; unchanged when already there.
inline std::string Add(std::string_view value, std::string_view key) {
  const auto tokens = Tokens(value);
  const std::string identity = Identity(key);
  if (std::any_of(tokens.begin(), tokens.end(), [&](const std::string& t) { return Identity(t) == identity; }))
    return std::string(value);
  std::string out;
  for (const auto& token : tokens) out += token + ",";
  return out + std::string(key);
}

// The first other bind sharing a key with values[index], or -1.
inline int SharedWith(std::span<const std::string> values, size_t index) {
  if (index >= values.size()) return -1;
  for (const auto& token : Tokens(values[index])) {
    const std::string identity = Identity(token);
    for (size_t other = 0; other < values.size(); ++other) {
      if (other == index) continue;
      for (const auto& theirs : Tokens(values[other]))
        if (Identity(theirs) == identity) return int(other);
    }
  }
  return -1;
}

// The binds after giving `key` to values[index] (replacing its keys, or added
// to them). A row that already held the key loses it, like PC: on a replace it
// gets the replaced row's first key instead (a swap). Empty when a row would be
// left with no key, so the change is refused. Empty values are not key rows.
inline std::vector<std::string> Bind(std::span<const std::string> values, size_t index,
                                     std::string_view key, bool adds) {
  if (index >= values.size()) return {};
  const std::string identity = Identity(key);
  const auto old = Tokens(values[index]);
  std::string given;
  for (const auto& token : old)
    if (Identity(token) != identity) {
      given = token;
      break;
    }
  std::vector<std::string> out(values.begin(), values.end());
  out[index] = adds ? Add(values[index], key) : std::string(key);
  for (size_t other = 0; other < values.size(); ++other) {
    if (other == index || values[other].empty()) continue;
    const auto tokens = Tokens(values[other]);
    if (std::none_of(tokens.begin(), tokens.end(),
                     [&](const std::string& t) { return Identity(t) == identity; }))
      continue;
    std::string value;
    for (const auto& token : tokens) {
      std::string kept = Identity(token) == identity ? (adds ? "" : given) : token;
      if (!kept.empty()) value = Add(value, kept);  // Add skips a key already there
    }
    if (value.empty()) return {};
    out[other] = value;
  }
  return out;
}

// "Control+Shift+A" for a captured key and the modifiers held with it.
inline std::string Chord(std::string_view key, bool control, bool shift, bool alt) {
  std::string out;
  if (control) out += "Control+";
  if (shift) out += "Shift+";
  if (alt) out += "Alt+";
  return out + std::string(key);
}

}  // namespace mgr_keybind_text
