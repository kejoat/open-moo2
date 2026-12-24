// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The one-time Classic warning about older English texts, and the interface language of the system.
#include "openmoo2/content/warnings.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace openmoo2::content {
namespace fs = std::filesystem;
namespace {

// A locale value that starts with "de", in any case.
bool starts_with_de(std::string value) {
    std::ranges::transform(value, value.begin(),
                           [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return value.starts_with("de");
}

}  // namespace

UiLanguage ui_language_from_environment() {
    for (const char* name : {"OPENMOO2_LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const std::string v = environment_variable(name); !v.empty() && v != "C" && v != "POSIX") {
            return starts_with_de(v) ? UiLanguage::de : UiLanguage::en;
        }
    }
#ifdef _WIN32
    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH) > 0) {
        return (locale[0] == L'd' || locale[0] == L'D') && (locale[1] == L'e' || locale[1] == L'E') ? UiLanguage::de
                                                                                                    : UiLanguage::en;
    }
#endif
    return UiLanguage::en;
}

std::string classic_texts_warning_text(UiLanguage language, std::string_view english_texts) {
    // A version that is not known gets sentences of its own, without a version word (#521).
    if (english_texts == "unknown" || english_texts.empty()) {
        if (language == UiLanguage::de) {
            return "Hinweis zum Classic-Modus: Die Version der englischen Texte deiner Spieldaten ist nicht bekannt; "
                   "es sind nicht die offiziellen Texte der Version 1.31. Classic ist auf 1.31 ausgelegt. Für die "
                   "genauen 1.31-Texte importiere zusätzlich den offiziellen Patch 1.31 (Englisch) als weitere "
                   "Quelle, oder eine englische 1.31-Installation (GOG, Steam).";
        }
        return "Classic mode notice: the version of the English texts of your game data is not known; they are not "
               "the official 1.31 ones. Classic mode is built for 1.31. To get the exact 1.31 texts, import the "
               "official 1.31 patch (English) as an additional source, or an English 1.31 install (GOG, Steam).";
    }
    if (language == UiLanguage::de) {
        return std::format(
            "Hinweis zum Classic-Modus: Die englischen Texte deiner Spieldaten sind die Version {}, nicht die "
            "offiziellen der Version 1.31 (französische und deutsche Ausgaben enthalten noch die alten). Classic "
            "ist auf 1.31 ausgelegt. Für die genauen 1.31-Texte importiere zusätzlich den offiziellen "
            "Patch 1.31 (Englisch) als weitere Quelle, oder eine englische 1.31-Installation (GOG, Steam).",
            english_texts);
    }
    return std::format(
        "Classic mode notice: the English texts of your game data are version {}, not the official 1.31 ones "
        "(French and German releases still carry the older ones). Classic mode is built for 1.31. To get the exact "
        "1.31 "
        "texts, import the official 1.31 patch (English) as an additional source, or an English 1.31 install (GOG, "
        "Steam).",
        english_texts);
}

bool classic_texts_warning_pending(const fs::path& data_dir) {
    try {
        const Manifest m = read_manifest(data_dir);
        std::error_code ec;
        return m.english_texts != "1.31" && !m.english_texts.empty() &&
               !fs::exists(data_dir / std::string(kTextsWarningName), ec);
    } catch (const ImportError& e) {
        OPENMOO2_LOG_DEBUG("content", "no Classic text warning: {}", log::untrusted(e.what()));
        return false;
    }
}

std::optional<std::string> peek_classic_texts_warning(const fs::path& data_dir, UiLanguage language) {
    Manifest m;
    try {
        m = read_manifest(data_dir);
    } catch (const ImportError& e) {
        OPENMOO2_LOG_DEBUG("content", "no Classic text warning: {}", log::untrusted(e.what()));
        return std::nullopt;
    }
    const fs::path marker = data_dir / std::string(kTextsWarningName);
    std::error_code ec;
    if (m.english_texts == "1.31" || m.english_texts.empty()) {
        fs::remove(marker, ec);  // better texts now: warn again if they ever get older
        return std::nullopt;
    }
    if (fs::exists(marker, ec)) {
        return std::nullopt;
    }
    // A German game on data with German texts shows no English one (#628): nothing to say, and nothing to remember,
    // so that the notice still comes when English is played.
    if (language == UiLanguage::de && fs::exists(data_dir / "HGSTRNGS.LBX", ec)) {
        OPENMOO2_LOG_DEBUG("content", "no Classic text warning: the German texts are played");
        return std::nullopt;
    }
    OPENMOO2_LOG_DEBUG("content", "Classic text warning due: English texts '{}'", log::untrusted(m.english_texts));
    return classic_texts_warning_text(language, m.english_texts);
}

std::optional<std::string> take_classic_texts_warning(const fs::path& data_dir, UiLanguage language) {
    std::optional<std::string> message = peek_classic_texts_warning(data_dir, language);
    if (message) {
        const fs::path marker = data_dir / std::string(kTextsWarningName);
        std::ofstream out(marker, std::ios::binary | std::ios::trunc);
        out << "shown\n";
        if (!out) {
            OPENMOO2_LOG_WARN("content", "cannot write '{}'; the Classic text warning will be shown again",
                              log::path_str(marker));
        }
    }
    return message;
}

}  // namespace openmoo2::content
