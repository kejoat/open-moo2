// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_letters.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace openmoo2::ui {
namespace {

// A letter: its columns, and its rows as bits, the left column first.
struct Letter {
    char c = ' ';
    std::int32_t columns = 0;
    std::array<std::uint8_t, static_cast<std::size_t>(kTabLetterRows)> rows{};
};
constexpr std::array<Letter, 17> kLetters{{
    {'A', 6, {{0x0E, 0x1E, 0x1B, 0x33, 0x3F, 0x3F, 0x33, 0x33}}},
    {'C', 6, {{0x1F, 0x3F, 0x30, 0x30, 0x30, 0x30, 0x3F, 0x1F}}},
    {'E', 6, {{0x3F, 0x3F, 0x30, 0x3E, 0x3E, 0x30, 0x3F, 0x3F}}},
    {'F', 6, {{0x3F, 0x3F, 0x30, 0x3E, 0x3E, 0x30, 0x30, 0x30}}},
    {'I', 2, {{0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03}}},
    {'L', 6, {{0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x3F, 0x3F}}},
    {'M', 7, {{0x63, 0x77, 0x7F, 0x7F, 0x6B, 0x63, 0x63, 0x63}}},
    {'N', 6, {{0x33, 0x3B, 0x3B, 0x3F, 0x37, 0x37, 0x33, 0x33}}},
    {'O', 6, {{0x1E, 0x3F, 0x33, 0x33, 0x33, 0x33, 0x3F, 0x1E}}},
    {'P', 6, {{0x3E, 0x3F, 0x33, 0x33, 0x3F, 0x3E, 0x30, 0x30}}},
    {'R', 6, {{0x3E, 0x3F, 0x33, 0x33, 0x3E, 0x3E, 0x36, 0x33}}},
    {'S', 6, {{0x1F, 0x3F, 0x30, 0x3E, 0x1F, 0x03, 0x3F, 0x3E}}},
    {'T', 6, {{0x3F, 0x3F, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C}}},
    {'V', 6, {{0x33, 0x33, 0x33, 0x33, 0x33, 0x1E, 0x1E, 0x0C}}},
    {'W', 7, {{0x63, 0x63, 0x63, 0x6B, 0x7F, 0x7F, 0x77, 0x63}}},
    {'Y', 6, {{0x33, 0x33, 0x33, 0x1E, 0x1E, 0x0C, 0x0C, 0x0C}}},
    {'Z', 6, {{0x3F, 0x3F, 0x06, 0x0C, 0x0C, 0x18, 0x3F, 0x3F}}},
}};

struct Word {
    Bilingual full{};
    Bilingual brief{};
};
constexpr std::array<Word, kBattleContentCount> kWords{{
    {},
    {{"WEAPONS", "WAFFEN"}, {"WEAP", "WAFF"}},
    {{"CREW", "CREW"}, {"CREW", "CREW"}},
    {{"SYSTEMS", "SYSTEME"}, {"SYS", "SYS"}},
    {{"SPECIALS", "SPEZIAL"}, {"SPEC", "SPEZ"}},
    {{"INITIATIVE", "INITIATIVE"}, {"INIT", "INIT"}},
}};

const Letter* letter(char c) noexcept {
    const auto at = std::ranges::find(kLetters, c, &Letter::c);
    return at == kLetters.end() ? nullptr : &*at;
}

}  // namespace

std::string_view tab_word(BattleContent what, bool brief, Language language) noexcept {
    const Word& word = kWords[static_cast<std::size_t>(what)];
    return (brief ? word.brief : word.full).in(language);
}

std::int32_t tab_word_columns(std::string_view word) noexcept {
    std::int32_t sum = 0;
    for (const char c : word) {
        const Letter* l = letter(c);
        sum += l == nullptr ? 0 : l->columns + 1;
    }
    return std::max(sum - 1, 0);
}

void draw_tab_word(Surface& surface, render::Point at, std::string_view word, const TabLetterColours& colours) {
    constexpr std::int32_t kBrightRows = 5;  // lighter above, as the painted words
    const auto put = [&surface](std::int32_t x, std::int32_t y, std::uint8_t colour) {
        if (x >= 0 && x < surface.width() && y >= 0 && y < surface.height()) {
            surface.pixels().put({x, y}, colour);
        }
    };
    for (const char c : word) {
        const Letter* l = letter(c);
        if (l == nullptr) {
            continue;
        }
        for (std::int32_t y = 0; y < kTabLetterRows; ++y) {
            const unsigned bits = l->rows[static_cast<std::size_t>(y)];
            const auto set = [&](std::int32_t x) {
                return x < l->columns && ((bits >> static_cast<unsigned>(l->columns - 1 - x)) & 1U) != 0;
            };
            for (std::int32_t x = 0; x < l->columns; ++x) {
                if (!set(x)) {
                    continue;
                }
                put(at.x + x, at.y + y, y < kBrightRows ? colours.bright : colours.body);
                if (!set(x + 1)) {
                    put(at.x + x + 1, at.y + y, colours.edge);
                }
            }
        }
        at.x += l->columns + 1;
    }
}

}  // namespace openmoo2::ui
