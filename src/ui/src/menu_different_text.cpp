// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The second lettering of the Remake's game menu (#2978, setting `different_text`): our own drawing, dot by dot. Every
// letter has one drawing for all words; what the light and the metal do to it is in menu_pictures.cpp.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "openmoo2/ui/menu_letters.hpp"

namespace openmoo2::ui {
namespace {

// A letter, its rows with a space between them: 0 .. 9 tenths of ink, # = ten. Ten rows, Q has two more for its tail.
struct Drawing {
    char letter = ' ';
    std::int32_t width = 0;
    std::string_view dots{};
};
constexpr auto kDrawings = std::to_array<Drawing>({
    // clang-format off: a row is a letter
    {'A', 7, "002##00 005##10 008##40 01#5#60 04#2#90 07#0##1 0#####4 3#333#6 6#002#9 66000##"},
    {'B', 6, "####95 ##33## ##00## ##03#9 #####5 ##33## ##00## ##00## ##88## 666665"},
    {'C', 6, "5##### ##3333 ##0000 ##0000 ##0000 ##0000 ##0000 ##0000 ##8888 566666"},
    {'D', 6, "#####4 ##33## ##00## ##00## ##00## ##00## ##00## ##00## ##88## 666664"},
    {'E', 5, "##### ##333 ##000 ##000 ####9 ##333 ##000 ##000 ##888 66666"},
    {'F', 5, "##### ##333 ##000 ##000 ####9 ##333 ##000 ##000 ##000 66000"},
    {'G', 6, "4##### ##3333 ##0000 ##0000 ##0### ##03## ##00## ##00## 9#88## 366666"},
    {'H', 6, "##00## ##00## ##00## ##00## ###### ##33## ##00## ##00## ##00## 660066"},
    {'I', 2, "## ## ## ## ## ## ## ## ## 66"},
    {'K', 6, "##003# ##00#5 ##07#0 ##3#20 ###900 ##6#60 ##0##1 ##05#7 ##00## 660026"},
    {'L', 4, "##00 ##00 ##00 ##00 ##00 ##00 ##00 ##00 ##88 6666"},
    {'M', 9, "##40004## ##80008## #8#202#8# #4#505#4# #1#808#1# #0##0##0# #06#5#60# #03###30# #00##900# 600464006"},
    {'N', 6, "##600# ###00# #7#30# #3#70# #0##1# #08#5# #05#9# #01### #008## 600366"},
    {'O', 6, "5####5 ##33## ##00## ##00## ##00## ##00## ##00## ##00## ##88## 566665"},
    {'P', 6, "#####5 ##33## ##00## ##00## ##33## #####5 ##0000 ##0000 ##0000 660000"},
    {'Q', 7, "4#####3 ##333#8 ##000#8 ##000#8 ##000#8 ##000#8 ##000#8 ##000#8 ##1#4#8 568##64 0006#10 0002400"},
    {'R', 7, "######4 ##333## ##000## ##000## ######4 ##33##0 ##007#3 ##004#6 ##001#9 6600066"},
    {'S', 6, "5##### ##3333 ##0000 ##5541 9####8 2##### 0000## 0000## 8888## 666665"},
    {'T', 6, "###### 33##33 00##00 00##00 00##00 00##00 00##00 00##00 00##00 006600"},
    {'U', 6, "##003# ##003# ##003# ##003# ##003# ##003# ##003# ##003# 9#887# 366663"},
    {'V', 6, "##002# 8#205# 6#407# 4#6098 2#82#6 0##4#4 08#6#2 06#8#0 04##80 006640"},
    {'W', 10, "##00##100# 8#20##202# 6#34#9504# 5#56#7706# 3#79#5908# 1#8#63#2#9 0###41#4#7 0##910#6#5 09#5008##2 0462004660"},
    {'Y', 6, "##003# 8#007# 3#50#6 09#3#1 04##60 00##00 00##00 00##00 00##00 006600"},
    {'Z', 6, "###### 3333## 0005#6 000##1 007#70 02##10 08#500 3##000 ##8888 666666"},
    // clang-format on
});

constexpr std::int32_t kInk = 10;       // tenths
constexpr std::int32_t kTop = 9;        // the capitals' first row on the button
constexpr std::int32_t kDotsAbove = 2;  // the rows of the two dots over an umlaut, one of them empty
constexpr std::int32_t kRows = 12;      // from the capitals' first row to the tail of Q

const Drawing* drawing_of(char letter) noexcept {
    const auto found = std::ranges::find(kDrawings, letter, &Drawing::letter);
    return found == kDrawings.end() ? nullptr : &*found;
}

// Pairs whose shapes leave so much room that they stand one column closer.
constexpr bool closer(char left, char right) noexcept {
    return (left == 'A' && (right == 'V' || right == 'Y')) || (left == 'F' && right == 'A');
}

// Empty columns between two words: one more behind a letter that is open at its lower right.
constexpr std::int32_t between_words(char before) noexcept {
    return before == 'W' || before == 'T' || before == 'S' ? 4 : 3;
}

// Three words do not stand in the middle, as on the original's buttons.
constexpr std::int32_t beside_the_middle(std::string_view word) noexcept {
    return word == "LOAD GAME" ? 1 : word == "SAVE GAME" || word == "RETURN" ? -1 : 0;
}

}  // namespace

PlacedWord place_different_word(std::string_view utf8, render::Size button) {
    constexpr std::string_view kUmlaut = "Ü";  // the only one of these words
    struct Part {
        const Drawing* drawing = nullptr;
        std::int32_t x = 0;
        bool dots = false;
    };
    std::vector<Part> parts;
    std::int32_t x = 0;  // where the next letter begins
    std::int32_t width = 0;
    char before = ' ';
    for (std::string_view rest = utf8; !rest.empty();) {
        const bool dots = rest.starts_with(kUmlaut);
        const char letter = dots ? 'U' : rest.front();
        rest.remove_prefix(dots ? kUmlaut.size() : 1);
        const Drawing* const drawing = drawing_of(letter);
        if (drawing == nullptr) {  // a space; the words have no other sign without a drawing
            x = width + between_words(before);
            before = ' ';
            continue;
        }
        x -= closer(before, letter) ? 1 : 0;
        parts.push_back({drawing, x, dots});
        width = x + drawing->width;
        x = width + 1;
        before = letter;
    }
    PlacedWord out;
    out.width = width;
    out.at = {(button.w + 1 - width) / 2 + beside_the_middle(utf8), kTop - kDotsAbove};
    out.size = {width, kDotsAbove + kRows};
    out.cover.assign(static_cast<std::size_t>(out.size.w) * static_cast<std::size_t>(out.size.h), 0);
    const auto put = [&out](std::int32_t column, std::int32_t row, std::int32_t ink) {
        auto& own = out.cover[static_cast<std::size_t>(row) * static_cast<std::size_t>(out.size.w) +
                              static_cast<std::size_t>(column)];
        own = std::max(own, static_cast<std::uint8_t>(ink));
    };
    for (const Part& part : parts) {
        std::int32_t column = 0;
        std::int32_t row = kDotsAbove;
        for (const char dot : part.drawing->dots) {
            if (dot == ' ') {
                column = 0;
                ++row;
                continue;
            }
            put(part.x + column++, row, dot == '#' ? kInk : dot - '0');
        }
        for (const std::int32_t at : {0, 1, part.drawing->width - 2, part.drawing->width - 1}) {
            if (part.dots) {
                put(part.x + at, 0, kInk);
            }
        }
    }
    return out;
}

}  // namespace openmoo2::ui
