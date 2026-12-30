// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "late_words.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace openmoo2::ui {
namespace {

// Our own words, in the order of DataLanguage. Plain letters only: the fonts of the languages have their accents at
// different places.
using Words = std::array<std::string_view, kDataLanguages>;

// The label of the last setting in the game menu, and the title of its help page.
constexpr Words kInitiative{"Initiative of Ships", "Initiative der Schiffe", "Initiative des vaisseaux",
                            "Iniciativa de las naves", "Iniziativa delle navi"};
constexpr Words kInitiativeHelp{
    "On: in a battle the ships of both sides act by their initiative. Off: one side moves all its ships, then the "
    "other.",
    "Ein: Im Kampf ziehen die Schiffe beider Seiten nach ihrer Initiative. Aus: Erst zieht eine Seite mit allen "
    "Schiffen, dann die andere.",
    "Actif : au combat, les vaisseaux des deux camps agissent selon leur initiative. Inactif : un camp joue tous ses "
    "vaisseaux, puis l'autre.",
    "Activado: en combate, las naves de ambos bandos se mueven por iniciativa. Desactivado: un bando mueve todas sus "
    "naves y luego el otro.",
    "Attivo: in battaglia le navi delle due parti agiscono secondo la loro iniziativa. Spento: prima una parte muove "
    "tutte le sue navi, poi l'altra."};

struct LateWord {
    std::size_t number;
    Words words;
};
// Every string from 390 on, but 390 itself: it is blank in most of the whole tables too, and leader_title_joiner(), the
// only one who asks for it, takes the usual word then.
constexpr std::array<LateWord, 6> kLateWords{{
    {391, kInitiative},
    // The research box of the map while nothing is researched.
    {392, {"no goal", "kein Ziel", "sans but", "sin meta", "senza meta"}},
    // The facts of a planet: what a race with other values pays and gets there.
    {393, {"Lower Upkeep", "Weniger Unterhalt", "Moins d'entretien", "Menor mantenimiento", "Minor manutenzione"}},
    {394, {"Higher Upkeep", "Mehr Unterhalt", "Plus d'entretien", "Mayor mantenimiento", "Maggior manutenzione"}},
    {395, {"Better Workers", "Bessere Arbeiter", "Meilleurs ouvriers", "Mejores obreros", "Operai migliori"}},
    {396, {"Weaker Workers", "Schlechtere Arbeiter", "Moins bons ouvriers", "Peores obreros", "Operai peggiori"}},
}};

std::string_view word_of(const Words& words, DataLanguage language) {
    const auto n = static_cast<std::size_t>(language);
    return words[n < words.size() ? n : 0];
}

// A help page (docs/re/formats/lbx-text.md "Help records"): its title, a picture, the number of the page that goes on,
// its text. The table begins with the number of pages and their size.
constexpr std::size_t kTableHead = 4, kPageSize = 1403, kTitleSize = 80, kLinkAt = 99, kTextAt = 103;
constexpr std::uint32_t kFollowing = 0xFFFFFFFFU;  // the link says: the page behind this one
// The older help lacks the page of the late setting, so all pages behind it stand one number earlier. The Italian one
// has a page too many as well, which no other help has, and lacks a later one: between the two its numbers are right.
constexpr std::size_t kInitiativePage = 441, kExtraPage = 603, kCancelPage = 687;

std::uint32_t number_at(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t size) {
    std::uint32_t out = 0;
    for (std::size_t k = size; k-- > 0;) {
        out = (out << 8U) | bytes[at + k];
    }
    return out;
}

// The number a page of the older help has in the whole one.
std::size_t new_number(std::size_t old, bool extra) {
    if (old < kInitiativePage || (extra && old > kExtraPage && old < kCancelPage)) {
        return old;
    }
    return old + 1;
}

void write_page(std::span<std::uint8_t> page, std::string_view title, std::string_view text) {
    std::ranges::fill(page, std::uint8_t{0});
    std::ranges::copy(title.substr(0, kTitleSize - 1), page.begin());
    std::ranges::copy(text.substr(0, kPageSize - kTextAt - 1), page.begin() + kTextAt);
}

}  // namespace

std::size_t add_late_words(std::vector<std::string>& strings, DataLanguage language) {
    const std::size_t before = strings.size();
    if (before < kOldHStrings || before >= kAllHStrings) {
        return 0;
    }
    strings.resize(kAllHStrings);
    for (const LateWord& late : kLateWords) {
        if (late.number >= before) {
            strings[late.number] = word_of(late.words, language);
        }
    }
    return kAllHStrings - before;
}

std::vector<std::uint8_t> filled_help(std::span<const std::uint8_t> entry, DataLanguage language) {
    if (entry.size() != kTableHead + kOldHelpPages * kPageSize || number_at(entry, 0, 2) != kOldHelpPages ||
        number_at(entry, 2, 2) != kPageSize) {
        return {};
    }
    const auto old_page = [&](std::size_t n) { return entry.subspan(kTableHead + n * kPageSize, kPageSize); };
    // The page too many moves a pair of linked pages from 617 and 618 to 618 and 619.
    const bool extra = number_at(old_page(618), kLinkAt, 4) == 619;
    std::vector<std::uint8_t> out(kTableHead + kFilledHelpPages * kPageSize);
    out[0] = static_cast<std::uint8_t>(kFilledHelpPages & 0xFFU);
    out[1] = static_cast<std::uint8_t>(kFilledHelpPages >> 8U);
    out[2] = entry[2];
    out[3] = entry[3];
    const auto page = [&](std::size_t n) {
        return std::span<std::uint8_t>{out}.subspan(kTableHead + n * kPageSize, kPageSize);
    };
    for (std::size_t old = 0; old < kOldHelpPages; ++old) {
        if (extra && old == kExtraPage) {
            continue;
        }
        const std::span<std::uint8_t> to = page(new_number(old, extra));
        std::ranges::copy(old_page(old), to.begin());
        const std::uint32_t link = number_at(to, kLinkAt, 4);
        if (link != 0 && link != kFollowing && link < kOldHelpPages) {
            const auto moved = static_cast<std::uint32_t>(new_number(link, extra));
            for (std::size_t k = 0; k < 4; ++k) {
                to[kLinkAt + k] = static_cast<std::uint8_t>((moved >> (8U * k)) & 0xFFU);
            }
        }
    }
    write_page(page(kInitiativePage), word_of(kInitiative, language), word_of(kInitiativeHelp, language));
    if (extra) {  // in the Italian help alone
        write_page(page(kCancelPage), "Annulla", "Chiude la finestra senza cambiare nulla.");
    }
    return out;
}

}  // namespace openmoo2::ui
