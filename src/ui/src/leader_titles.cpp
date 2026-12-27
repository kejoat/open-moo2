// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leader_titles.hpp"

#include <algorithm>
#include <array>

namespace openmoo2::ui {
namespace {

constexpr unsigned kFrench = 2, kItalian = 4;

// Whether a word begins with a vowel; in French also with one of the signs its font shows as a letter with an accent.
bool begins_with_vowel(std::string_view word, unsigned language) {
    constexpr std::string_view kVowels = "AEIOUaeiou", kFrenchSigns = "#$&=>[]{|}";
    return !word.empty() && (kVowels.find(word.front()) != std::string_view::npos ||
                             (language == kFrench && kFrenchSigns.find(word.front()) != std::string_view::npos));
}

}  // namespace

std::string leader_title_joiner(const std::function<std::string(std::size_t)>& h, int leader, std::string_view title,
                                unsigned language) {
    constexpr std::size_t kUsual = 0x110, kFeminine = 0x182, kBeforeVowel = 0x186;
    constexpr std::array<int, 6> kWomen{10, 22, 34, 37, 39, 60};
    constexpr std::array<int, 3> kItalianLo{26, 43, 52};  // titles that take the other Italian article
    if ((language == kFrench || language == kItalian) && begins_with_vowel(title, language)) {
        if (std::string elided = h(kBeforeVowel); !elided.empty()) {  // the texts of 1.30 have none
            return elided;
        }
    }
    if (language == kItalian && std::ranges::find(kItalianLo, leader) != kItalianLo.end()) {
        return ", lo ";  // no text of the data: the program has it
    }
    std::string feminine = std::ranges::find(kWomen, leader) != kWomen.end() ? h(kFeminine) : std::string{};
    return feminine.empty() ? h(kUsual) : feminine;
}

}  // namespace openmoo2::ui
