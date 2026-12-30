// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Divides German words by their sound (word_division.hpp).
#include "word_division.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string>

namespace openmoo2::ui {
namespace {

constexpr std::size_t kFewest = 3;             // letters on each side
constexpr std::size_t kFewestPart = 4;         // letters of a part of a compound
constexpr std::string_view kSharpS = "|\xDF";  // the German fonts have it on the first code

constexpr bool has(std::string_view letters, char c) noexcept {
    return letters.find(c) != std::string_view::npos;
}
constexpr bool is_one_of(std::span<const std::string_view> all, std::string_view one) noexcept {
    return std::ranges::find(all, one) != all.end();
}

// Small letters; the umlauts of the fonts and the letters with an accent become plain vowels, sharp s an s.
std::string sounds(std::string_view word) {
    constexpr std::string_view kUmlauts = "]{$[}#";
    std::string out;
    for (const char c : word) {
        const auto code = static_cast<unsigned char>(c);
        if (c >= 'A' && c <= 'Z') {
            out += static_cast<char>(c - 'A' + 'a');
        } else if (has(kSharpS, c)) {
            out += 'z';  // stands alone like a z; an s could be taken for a linking one
        } else if (has(kUmlauts, c) || code >= 0xC0) {
            out += 'a';
        } else {
            out += c >= 'a' && c <= 'z' ? c : ' ';  // no letter: nothing is divided beside it
        }
    }
    return out;
}

constexpr bool is_vowel(char c) noexcept {
    return has("aeiouy", c);
}
constexpr bool is_consonant(char c) noexcept {
    return c >= 'a' && c <= 'z' && !is_vowel(c);
}

// The consonants from `at` to the next vowel; empty when there is a vowel at once or none behind them.
std::string_view onset(std::string_view word, std::size_t at) noexcept {
    std::size_t end = at;
    while (end < word.size() && is_consonant(word[end])) {
        ++end;
    }
    return end < word.size() && is_vowel(word[end]) ? word.substr(at, end - at) : std::string_view{};
}

// Consonants that stay together.
constexpr std::array<std::string_view, 25> kTogether{"ch", "ck",  "ph",   "th",   "sh",   "bl",   "br",  "cl", "cr",
                                                     "dr", "fl",  "fr",   "gl",   "gr",   "kl",   "kr",  "pl", "pr",
                                                     "tr", "sch", "schl", "schm", "schn", "schr", "schw"};
// More that a word may begin with.
constexpr std::array<std::string_view, 8> kBeginnings{"st", "sp", "str", "spr", "kn", "gn", "pf", "zw"};

// Endings behind which an s before a vowel is a linking one for sure ("Leitsatz" has none).
bool ends_for_sure(std::string_view part) noexcept {
    constexpr std::array<std::string_view, 6> kSure{"ung", "heit", "keit", "beit", "ion", "schaft"};
    return std::ranges::any_of(kSure, [&](std::string_view ending) { return part.ends_with(ending); });
}

// A syllable begins with one consonant or with some that stay together.
bool begins_syllable(std::string_view word, std::size_t at) noexcept {
    const std::string_view first = onset(word, at);
    if (first.empty() || (first.size() > 1 && !is_one_of(kTogether, first))) {
        return false;
    }
    const std::string_view before = word.substr(0, at);
    if (first == "s" && ends_for_sure(before)) {
        return false;  // it links the parts
    }
    // Not when the consonant before belongs to it.
    return std::ranges::none_of(kTogether, [&](std::string_view all) {
        return all.size() > first.size() && all.ends_with(first) &&
               before.ends_with(all.substr(0, all.size() - first.size()));
    });
}

// A part of a compound begins behind a linking s that follows a consonant.
bool begins_part(std::string_view word, std::size_t at) noexcept {
    if (at < kFewestPart + 1 || word.size() - at < kFewestPart || word[at - 1] != 's' || !is_consonant(word[at - 2])) {
        return false;
    }
    const std::string_view before = word.substr(0, at - 1);
    if (is_vowel(word[at])) {  // the s could begin a syllable
        return ends_for_sure(before);
    }
    const std::string_view first = onset(word, at);
    if (first.empty() || first == "ch" ||
        (first.size() > 1 && !is_one_of(kTogether, first) && !is_one_of(kBeginnings, first))) {
        return false;
    }
    // "st" can belong together ("Dienstag"): only behind an ending that always takes a linking s.
    constexpr std::array<std::string_view, 4> kEndings{"ung", "eit", "ion", "aft"};
    return first.front() != 't' ||
           std::ranges::any_of(kEndings, [&](std::string_view ending) { return before.ends_with(ending); });
}

}  // namespace

std::size_t word_division(std::string_view word, const std::function<bool(std::size_t)>& fits) {
    const std::string heard = sounds(word);
    for (const bool part : {true, false}) {
        for (std::size_t at = heard.size(); at-- > kFewest;) {
            const bool letters = heard.size() - at >= kFewest && heard.find(' ', at - kFewest) >= at + kFewest;
            if (letters && (part ? begins_part(heard, at) : begins_syllable(heard, at)) && fits(at)) {
                return at;
            }
        }
    }
    return 0;
}

}  // namespace openmoo2::ui
