// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whether the game's start has to say that its English texts are older than 1.31 (texts_notice.hpp).
#include "openmoo2/app/texts_notice.hpp"

#include <format>
#include <string>
#include <string_view>

#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/warnings.hpp"

namespace openmoo2::app {

std::optional<std::string> game_start_texts_notice(const std::filesystem::path& data_dir, bool classic,
                                                   DataLanguage played, Language words) {
    if (!classic) {
        return std::nullopt;
    }
    return content::peek_classic_texts_warning(
        data_dir, words == Language::german ? content::UiLanguage::de : content::UiLanguage::en, played);
}

std::optional<std::string> changed_texts_notice(const content::DataFiles& files, DataLanguage chosen, bool classic,
                                                Language words) {
    if (chosen != DataLanguage::automatic || !files.error().empty()) {
        return std::nullopt;
    }
    const DataLanguage now = files.language();
    const DataLanguage before = content::language_before_the_choice(
        [&files](std::string_view name) { return files.file_path(name).has_value(); });
    if (now == before) {
        return std::nullopt;
    }
    const DataLanguageWord& is = data_language_word(now);
    const DataLanguageWord& was = data_language_word(before);
    const bool original = files.language_reason() == content::LanguageReason::original;
    // Another language than before by the order alone: the one of before is there only in part (#1980).
    const bool in_part = files.language_reason() == content::LanguageReason::order;
    if (words == Language::german) {
        const std::string why = original  ? std::string{"So startet auch das Original deiner Kopie"}
                                : in_part ? std::format("Die Texte auf {} hat deine Kopie nur zum Teil", was.german)
                                          : std::string{"So ist dein Computer eingestellt"};
        return std::format(
            "Die Texte des Spiels sind jetzt auf {} statt auf {}: {}.\n\nSo änderst du das: {}. Spielstände lassen "
            "sich weiter laden. Aufgezeichnete Spielzüge von früher laufen nur auf {}.",
            is.german, was.german, why,
            classic ? "Starte das Programm mit --import-screen oder schreibe data_language in die Konfigurationsdatei"
                    : "Einstellungen (F10), Seite Anzeige, Zeile \"Texte des Spiels\"",
            was.german);
    }
    const std::string why = original  ? std::string{"the original of your copy starts in it, too"}
                            : in_part ? std::format("your copy has only a part of the texts in {}", was.english)
                                      : std::string{"it is the language of your computer"};
    return std::format(
        "The texts of the game are now in {} instead of {}: {}.\n\nTo change that: {}. Your saves still work. Turns "
        "recorded before play in {} only.",
        is.english, was.english, why,
        classic ? "start the program with --import-screen, or write data_language into the configuration file"
                : "settings (F10), page Interface, row \"Texts of the game\"",
        was.english);
}

}  // namespace openmoo2::app
