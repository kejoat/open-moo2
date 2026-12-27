// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The language of the original's own texts (#1565): one copy of the game can hold up to five. The numbers are those the
// original uses in its data (docs/re/setup.md "Language"). Which one is taken: content/data_language.hpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace openmoo2 {

enum class DataLanguage : std::uint8_t { english, german, french, spanish, italian, automatic };

inline constexpr std::size_t kDataLanguages = 5;  // without `automatic`

// How a language is written: in the configuration file and on the command line, and its name in both languages.
struct DataLanguageWord {
    std::string_view code{};
    std::string_view english{};
    std::string_view german{};
};
inline constexpr std::array<DataLanguageWord, kDataLanguages + 1> kDataLanguageWords{
    {{"en", "English", "Englisch"},
     {"de", "German", "Deutsch"},
     {"fr", "French", "Französisch"},
     {"es", "Spanish", "Spanisch"},
     {"it", "Italian", "Italienisch"},
     {"auto", "Automatic", "Automatisch"}}};

[[nodiscard]] constexpr const DataLanguageWord& data_language_word(DataLanguage language) noexcept {
    return kDataLanguageWords[static_cast<std::size_t>(language)];
}

// The language of a code in lower case ("fr", "auto"); nothing for any other word.
[[nodiscard]] constexpr std::optional<DataLanguage> data_language_of(std::string_view code) noexcept {
    for (std::size_t k = 0; k < kDataLanguageWords.size(); ++k) {
        if (kDataLanguageWords[k].code == code) {
            return static_cast<DataLanguage>(k);
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2
