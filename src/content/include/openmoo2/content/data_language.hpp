// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which language the texts of a data folder are shown in (#1565, docs/design/data-language.md). A copy of the game can
// hold the texts of five languages; the original's program is built for one of them (docs/re/setup.md "Language").
//
//   the player's choice, if the data have it; else the language the original of this copy starts in; else the language
//   of the computer; else the first one of German, French, Spanish, Italian, English. The computer's language is passed
//   over when a file is missing in it and another language is whole; then the first whole one (#1980).
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2::content {

// Whether a set of files has the one of this name (upper case).
using HasFile = std::function<bool(std::string_view)>;

// The files of one language that carry another name than the English ones.
struct LanguageFiles {
    std::string_view e_strings;  // its texts of the screens: a copy with this file has the language
    std::string_view fonts;
    std::string_view h_strings;
    std::string_view audience;
    std::array<std::string_view, 3> others;  // the other ones that every game needs
};
// Of German, French, Spanish, Italian (numbers 1 to 4), and of English (0).
[[nodiscard]] const LanguageFiles& language_files(DataLanguage language) noexcept;

// Whether the files have this language, perhaps with one missing: then the player is told which, and the game does not
// go on in another language without a word.
[[nodiscard]] bool has_language(const HasFile& there, DataLanguage language);
// The languages a player can choose among: every file is there that the start and every game need. The fonts are not
// among them: the English ones stand in.
[[nodiscard]] std::vector<DataLanguage> languages_to_choose(const HasFile& there);

// Why it is this language.
enum class LanguageReason : std::uint8_t { chosen, original, computer, order };
struct LanguageAnswer {
    DataLanguage language = DataLanguage::english;  // never automatic
    LanguageReason reason = LanguageReason::order;
};
// The rule above. `original` = what the original of this copy starts in, if that is known; `computer` = a code ("fr").
[[nodiscard]] LanguageAnswer language_of_data(const HasFile& there, DataLanguage chosen,
                                              std::optional<DataLanguage> original, std::string_view computer);

// The language of the same files before 2026-12-27 (#1588): the first one in the old order, whatever the copy is.
[[nodiscard]] DataLanguage language_before_the_choice(const HasFile& there);

// What an installed copy of the original starts in: its program carries the number in its code; one that does not reads
// the file the installer writes after its question. Nothing when neither is there or can be read.
[[nodiscard]] std::optional<DataLanguage> language_of_installed_copy(const std::filesystem::path& folder);
// The same from the bytes of the program (tests).
[[nodiscard]] std::optional<DataLanguage> language_of_program(std::span<const std::uint8_t> program);

// The two letters of the computer's language in lower case ("de", "pl"), "" when it cannot be told. The environment
// goes before the system: OPENMOO2_LANGUAGE, LC_ALL, LC_MESSAGES, LANG.
[[nodiscard]] std::string computer_language();

// A copy with the file for Polish: the original never had a Polish translation, its sentences are English.
[[nodiscard]] bool has_polish_file(const HasFile& there);

}  // namespace openmoo2::content
