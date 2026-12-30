// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "late_words.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace openmoo2::ui {
namespace {

// Our own words for the late strings the program asks for, in the order of DataLanguage. Plain letters only: the fonts
// of the languages have their accents at different places.
struct LateWord {
    std::size_t number;
    std::array<std::string_view, kDataLanguages> words;
};
constexpr std::array<LateWord, 5> kLateWords{{
    // The research box of the map while nothing is researched.
    {392, {"no goal", "kein Ziel", "sans but", "sin meta", "senza meta"}},
    // The facts of a planet: what a race with other values pays and gets there.
    {393, {"Lower Upkeep", "Weniger Unterhalt", "Moins d'entretien", "Menor mantenimiento", "Minor manutenzione"}},
    {394, {"Higher Upkeep", "Mehr Unterhalt", "Plus d'entretien", "Mayor mantenimiento", "Maggior manutenzione"}},
    {395, {"Better Workers", "Bessere Arbeiter", "Meilleurs ouvriers", "Mejores obreros", "Operai migliori"}},
    {396, {"Weaker Workers", "Schlechtere Arbeiter", "Moins bons ouvriers", "Peores obreros", "Operai peggiori"}},
}};

}  // namespace

std::size_t add_late_words(std::vector<std::string>& strings, DataLanguage language) {
    const std::size_t before = strings.size();
    if (before < kOldHStrings || before >= kAllHStrings) {
        return 0;
    }
    strings.resize(kAllHStrings);
    const auto column = std::min(static_cast<std::size_t>(language), kDataLanguages);
    for (const LateWord& late : kLateWords) {
        if (late.number >= before) {
            strings[late.number] = late.words[column < kDataLanguages ? column : 0];
        }
    }
    return kAllHStrings - before;
}

}  // namespace openmoo2::ui
