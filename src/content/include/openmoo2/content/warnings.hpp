// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The one-time Classic-mode warning about the English texts (issue #63): Classic mode is built for the official 1.31
// data, and a French or German box CD (also the German GOG/Steam data) still carries the 1.30 English texts. The
// importer notes the text level in the manifest. The player gets the message once: from the import screen after an
// import in English, else when Classic starts in English (#633). Both call take_classic_texts_warning(), which
// remembers in the data folder that it was shown (re-importing 1.31 texts forgets it, so a later downgrade warns
// again). The tool only reports it (peek_classic_texts_warning).
//
// The wording lives here, in the remake's own strings (English and German, no URL: the player is pointed to the
// official 1.31 patch by name).
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2::content {

// Interface languages.
enum class UiLanguage { en, de };

// $OPENMOO2_LANGUAGE ("en", "de"), else $LC_ALL, $LC_MESSAGES, $LANG, on Windows the user's locale; English if unknown.
[[nodiscard]] UiLanguage ui_language_from_environment();

// The message for English texts of the given level ("1.30", "1.2", "unknown" ...).
[[nodiscard]] std::string classic_texts_warning_text(UiLanguage language, std::string_view english_texts);

// True when the data folder's manifest says the English texts are not the 1.31 ones and the warning was not shown yet.
[[nodiscard]] bool classic_texts_warning_pending(const std::filesystem::path& data_dir);

// The message if it is pending, nothing is marked. `played` = the language of the texts that are shown, if the caller
// knows it: only a game in English has something to be warned about.
[[nodiscard]] std::optional<std::string> peek_classic_texts_warning(const std::filesystem::path& data_dir,
                                                                    UiLanguage language,
                                                                    std::optional<DataLanguage> played = {});

// The message if it is pending (and marks it as shown); nullopt if the texts are 1.31, the warning was shown before,
// the folder has no import manifest, or no English is played: `played` says so, or without it `language` is German and
// the data has German texts.
[[nodiscard]] std::optional<std::string> take_classic_texts_warning(const std::filesystem::path& data_dir,
                                                                    UiLanguage language,
                                                                    std::optional<DataLanguage> played = {});

}  // namespace openmoo2::content
