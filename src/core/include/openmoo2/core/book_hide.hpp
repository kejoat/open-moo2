// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the encyclopedia hides of the technologies the empire does not have (#2418, docs/design/encyclopedia.md). The
// settings file, the settings page and the tests read this one table.
#include <array>
#include <string_view>

namespace openmoo2 {

enum class BookHide : unsigned char { nothing, unknown, future };

struct BookHideChoice {
    BookHide hide;
    std::string_view word;  // in the settings file
    std::string_view english;
    std::string_view german;
};

// In the order of the enumeration.
inline constexpr std::array<BookHideChoice, 3> kBookHides{{
    {BookHide::nothing, "nothing", "Nothing", "Nichts"},
    {BookHide::unknown, "unknown", "All you do not have", "Alles, was dir fehlt"},
    {BookHide::future, "future", "Future technology", "Künftige Technologie"},
}};

inline constexpr std::string_view kBookHideEnglish = "Encyclopedia hides";
inline constexpr std::string_view kBookHideGerman = "Enzyklopädie verbirgt";
inline constexpr std::string_view kBookHideHelpEnglish =
    "What the encyclopedia and its technology tree leave out: nothing, every technology your empire does not have, or "
    "only those you cannot research yet. General pages always stay.";
inline constexpr std::string_view kBookHideHelpGerman =
    "Was die Enzyklopädie und ihr Forschungsbaum weglassen: nichts, jede Technologie, die deinem Reich fehlt, oder nur "
    "die, die du noch nicht erforschen kannst. Allgemeine Seiten bleiben immer.";

}  // namespace openmoo2
