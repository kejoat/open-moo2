// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The German names of three peoples and their forms (german_names.hpp).
#include "openmoo2/core/german_names.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2 {
namespace {

// One people: how its name in the German data is recognised, and our own forms.
struct People {
    int race;                  // its number in the lists of the data
    std::uint64_t name;        // FNV-1a of the data's name (plural)
    std::string_view ending;   // what the data's plural has more than its singular
    std::string_view plural;   // also the first part of a word with a hyphen
    std::string_view dative;   // of the plural
    std::string_view single;   // nominative singular
    std::string_view oblique;  // accusative and dative singular
    std::string_view of_one;   // genitive singular
};
constexpr std::array<People, 3> kPeoples{{
    {6, 0x6db59a3cdb98505bULL, "s", "Klackonen", "Klackonen", "Klackone", "Klackonen", "Klackonen"},
    {9, 0xa4a9cf2eb3b5a99dULL, "s", "Psilonier", "Psiloniern", "Psilonier", "Psilonier", "Psiloniers"},
    {11, 0x7ab292304c15ac26ULL, "en", "Silikoiden", "Silikoiden", "Silikoid", "Silikoiden", "Silikoiden"},
}};

constexpr std::uint64_t kHashStart = 0xcbf29ce484222325ULL;
constexpr std::uint64_t hash_on(std::uint64_t h, std::string_view text) {
    for (const char c : text) {
        h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ULL;
    }
    return h;
}

// Letters of a word: ASCII, the signs in whose place the German fonts keep the umlauts, and everything of UTF-8.
constexpr bool is_letter(char c) {
    const auto u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u >= 0x80 ||
           std::string_view{"[]{}|#$"}.find(c) != std::string_view::npos;
}

// Words that ask for a case of the word behind them.
enum class Before : std::uint8_t { other, plural_dative, den, single_oblique, single_genitive };
Before before(std::string_view word) {
    std::string low{word};
    std::ranges::transform(low, low.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
    const auto in = [&low](const auto& list) { return std::ranges::find(list, low) != list.end(); };
    constexpr std::array<std::string_view, 12> kDative{"diesen", "allen", "beiden", "vielen",   "von", "mit",
                                                       "bei",    "aus",   "nach",   "zwischen", "zu",  "seit"};
    constexpr std::array<std::string_view, 5> kOblique{"dem", "einen", "einem", "diesem", "jedem"};
    constexpr std::array<std::string_view, 4> kGenitive{"des", "eines", "dieses", "jedes"};
    return low == "den"    ? Before::den
           : in(kDative)   ? Before::plural_dative
           : in(kOblique)  ? Before::single_oblique
           : in(kGenitive) ? Before::single_genitive
                           : Before::other;
}

// The form of a people's name for its place in a sentence.
std::string_view form(const People& p, bool plural, bool hyphen, Before word) {
    if (hyphen) {
        return p.plural;
    }
    if (word == Before::single_genitive) {
        return p.of_one;
    }
    if (plural) {
        return word == Before::den || word == Before::plural_dative ? p.dative : p.plural;
    }
    return word == Before::other ? p.single : p.oblique;
}

// The form for a word of the text, empty = it stays. `names`: also the names of the data, not only our own plurals.
std::string_view form_of(std::string_view word, bool hyphen, Before in_front, bool names) {
    const std::uint64_t hash = names ? hash_on(kHashStart, word) : 0;
    for (const People& p : kPeoples) {
        if (names && (hash == p.name || hash_on(hash, p.ending) == p.name)) {
            return form(p, hash == p.name, hyphen, in_front);
        }
        if (word == p.plural && !hyphen && (in_front == Before::den || in_front == Before::plural_dative)) {
            return p.dative;
        }
    }
    return {};
}

// Goes through the words of a text and puts the forms in.
std::string rewritten(std::string_view text, std::span<const std::string> keep, bool names) {
    std::string out;
    out.reserve(text.size() + 8);
    std::string_view last;  // the word before, with only blanks between
    for (std::size_t at = 0; at < text.size();) {
        if (!is_letter(text[at])) {
            if (text[at] != ' ') {
                last = {};
            }
            out += text[at++];
            continue;
        }
        const auto kept = std::ranges::find_if(keep, [&](const std::string& k) {
            return !k.empty() && text.substr(at).starts_with(k) &&
                   (at + k.size() == text.size() || !is_letter(text[at + k.size()]));
        });
        if (kept != keep.end()) {
            out += *kept;
            at += kept->size();
            last = {};
            continue;
        }
        std::size_t end = at;
        while (end < text.size() && is_letter(text[end])) {
            ++end;
        }
        const std::string_view word = text.substr(at, end - at);
        const bool hyphen = end < text.size() && text[end] == '-';
        const std::string_view better = form_of(word, hyphen, before(last), names);
        out += better.empty() ? word : better;
        last = word;
        at = end;
    }
    return out;
}

}  // namespace

std::string natural_name(std::string_view data_name, int race) {
    const std::uint64_t hash = hash_on(kHashStart, data_name);
    for (const People& p : kPeoples) {
        if (hash == p.name && (race == kAnyRace || race == p.race)) {
            return std::string{p.plural};
        }
    }
    return std::string{data_name};
}

std::string dative_name(std::string_view shown_name) {
    const auto at = std::ranges::find(kPeoples, shown_name, &People::plural);
    return std::string{at == kPeoples.end() ? shown_name : at->dative};
}

std::string natural_text(std::string_view text, std::span<const std::string> keep) {
    return rewritten(text, keep, true);
}

std::string inflected_text(std::string_view text) {
    return rewritten(text, {}, false);
}

}  // namespace openmoo2
