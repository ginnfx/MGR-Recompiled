// Translated text for the Options rows the port added (labels and the common
// values). The language is the retail LANGUAGE byte (0 Japanese, 1 English, 2
// German, 3 French, 4 Italian, 5 Spanish, 6 Portuguese). The menu fonts only hold
// ASCII capitals, digits and a little punctuation, so the text carries no accents,
// and Japanese (no glyphs) and unknown text stay English. No runtime dependencies.
#pragma once

#include <string>
#include <string_view>

namespace mgr_options_i18n {

// The label font's width limit (about 28 characters, mgr_native_options.cpp).
inline constexpr size_t kMaxLabel = 28;

// `english` in the language (a retail LANGUAGE byte), or unchanged.
[[nodiscard]] std::string Translate(std::string_view english, int language);

// Number of rows in the translation table, and the English text of row `index` (for tests).
[[nodiscard]] size_t EntryCount();
[[nodiscard]] std::string_view EnglishAt(size_t index);

}  // namespace mgr_options_i18n
