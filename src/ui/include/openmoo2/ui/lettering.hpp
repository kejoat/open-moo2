// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Our own lettering for words beside the original's painted ones (#537, Remake, docs/design/native-look.md
// "Lettering"): wide capitals with thick stems and thin bars, and the small letters of the list tabs. The original's
// buttons are pictures, in English in every edition, so there is no font to take. The letters here are our own
// drawings, made from rules (stems, bars, slants, rounded corners) on a grid of quarter pixels; a long word gets
// narrower letters by the same rules. Nothing of the game's pictures is in it. The menus have letters of their own
// (menu_letters.hpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

class NativePainter;

inline constexpr std::size_t kLetterTiers = 5;       // widths to choose from, widest first
inline constexpr std::int32_t kLetterRowsAbove = 2;  // rows over the capitals, for the dots of umlauts
inline constexpr std::uint8_t kLetterFull = 16;      // cover of a pixel that is all letter

// The drawings a word is made of. `broad`: heavy and upright with small letters that fill their height, as on the
// buttons of the race choice; `serif`: the same capitals with little feet, for the titles there.
enum class LetterFace : std::uint8_t { plain, broad, serif };

// Proportions of the letters. Strokes are in quarter pixels, the rest in pixels.
struct LetterStyle {
    std::int32_t height = 8;                          // of a capital
    std::int32_t width = 9;                           // of an ordinary capital in the widest tier
    std::array<std::int32_t, kLetterTiers> stem{};    // thick upright strokes, by tier
    std::array<std::int32_t, kLetterTiers> shrink{};  // pixels a letter loses, by tier
    std::array<std::int32_t, kLetterTiers> gap{};     // pixels between letters, by tier
    std::int32_t bar = 4;                             // level strokes
    std::int32_t thin = 5;                            // thin upright and slanting strokes
    std::int32_t round = 4;                           // radius of the corners
    std::int32_t space = 5;                           // pixels of a space
    std::int32_t special = 100;  // percent of what M, W, A ... are wider (E, L ... narrower) than an ordinary letter
    LetterFace face = LetterFace::plain;
    std::int32_t small_top = 2;             // rows a small letter is lower than a capital
    std::int32_t descent = 2;               // rows below the line for the tails of small letters
    std::int32_t above = kLetterRowsAbove;  // rows over the capitals
};
// The buttons of the metal dialogs, those of the new-game screens, the titles of the metal dialogs, the list tabs.
inline constexpr LetterStyle kMetalLetters{
    .height = 8, .width = 9, .stem = {14, 12, 10, 8, 8}, .shrink = {0, 1, 2, 3, 4}, .gap = {1, 1, 1, 1, 1}, .bar = 5};
inline constexpr LetterStyle kConsoleLetters{
    .height = 7, .width = 7, .stem = {10, 10, 10, 9, 8}, .shrink = {0, 0, 1, 2, 3}, .gap = {2, 1, 1, 1, 1}};
inline constexpr LetterStyle kTitleLetters{.height = 9,
                                           .width = 11,
                                           .stem = {17, 16, 13, 10, 8},
                                           .shrink = {0, 1, 3, 4, 5},
                                           .gap = {1, 1, 1, 1, 1},
                                           .bar = 5,
                                           .thin = 6,
                                           .round = 5,
                                           .space = 7};
inline constexpr LetterStyle kTabLetters{.height = 7,
                                         .width = 6,
                                         .stem = {8, 8, 8, 7, 6},
                                         .shrink = {0, 0, 1, 2, 3},
                                         .gap = {2, 1, 1, 1, 1},
                                         .thin = 7,
                                         .round = 2};

// The column headings of the planets list.
inline constexpr LetterStyle kHeadingLetters{.height = 8,
                                             .width = 7,
                                             .stem = {9, 9, 8, 8, 7},
                                             .shrink = {0, 0, 1, 2, 3},
                                             .gap = {2, 1, 1, 1, 1},
                                             .bar = 5,
                                             .special = 50};

// How soft our words on painted buttons are, in thirds of the way from the hard letters of before (0) to edges as the
// painted words have them (kSoftest): race choice (#1682), game menu and options screen (#1885). One number for all.
inline constexpr std::int32_t kSoftest = 3;
inline constexpr std::int32_t kLetterSoftness = 2;  // the owner's choice (S176, #2344)
// A measure at this softness, rounded.
[[nodiscard]] constexpr std::int32_t softened(std::int32_t hard, std::int32_t soft, std::int32_t softness) noexcept {
    return (hard * (kSoftest - softness) + soft * softness + kSoftest / 2) / kSoftest;
}

// The names on the buttons of the race choice (#1439) and the title above them.
inline constexpr LetterStyle kNameLetters{.height = 15,
                                          .width = 10,
                                          .stem = {12, 12, 11, 10, 9},
                                          .shrink = {0, 1, 2, 3, 4},
                                          .gap = {2, 2, 2, 2, 2},
                                          .bar = 7,
                                          .thin = 8,
                                          .round = 6,
                                          .space = 5,
                                          .face = LetterFace::broad,
                                          .small_top = 4,
                                          .descent = 3,
                                          .above = 3};
inline constexpr LetterStyle kRaceTitleLetters{.height = 27,
                                               .width = 18,
                                               .stem = {28, 28, 26, 24, 20},
                                               .shrink = {0, 1, 2, 3, 5},
                                               .gap = {3, 3, 3, 3, 3},
                                               .bar = 16,
                                               .thin = 16,
                                               .round = 9,
                                               .space = 9,
                                               .special = 150,
                                               .face = LetterFace::serif,
                                               .small_top = 7,
                                               .descent = 5,
                                               .above = 6};

// The half-tones around a painted letter: how much of `colour` (percent) a pixel beside a stroke takes, by the side of
// the stroke it lies on, and the most where several strokes meet.
struct LetterEdge {
    formats::Vga6 colour{};
    std::int32_t left = 0;
    std::int32_t right = 0;
    std::int32_t above = 0;
    std::int32_t below = 0;
    std::int32_t most = 0;
};

// Colours of a word. Edges are mixed with what is already on the screen, then matched to the screen's palette.
struct LetterLook {
    formats::Vga6 body{};
    std::optional<formats::Vga6> lit{};     // the upper and left edges of the strokes
    std::optional<formats::Vga6> ring{};    // a line of this colour around the letters
    std::optional<formats::Vga6> shadow{};  // darkens the pixels right of and below the strokes
    formats::Vga6 glow{63, 63, 63};         // brightens the pixels next to the strokes ...
    std::int32_t glow_percent = 0;          // ... by this much
    std::optional<LetterEdge> soft{};       // soft edges, as painted
};

// A word as cover values 0 .. kLetterFull, row by row; the capitals start `above` rows below the top.
struct LetterWord {
    render::Size size{};
    std::vector<std::uint8_t> cover{};
    std::int32_t above = kLetterRowsAbove;
    [[nodiscard]] std::int32_t at(std::int32_t x, std::int32_t y) const noexcept {
        return x < 0 || y < 0 || x >= size.w || y >= size.h
                   ? 0
                   : cover[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) +
                           static_cast<std::size_t>(x)];
    }
};

// Whether every character of the text has a drawing: a word is never written in two styles.
[[nodiscard]] bool can_letter(std::string_view utf8);
// The word in one tier (0 = the widest).
[[nodiscard]] LetterWord letter_word(std::string_view utf8, const LetterStyle& style, std::size_t tier);
// The word in the widest tier that is not wider than `room` (the narrowest when none is).
[[nodiscard]] LetterWord fitted_word(std::string_view utf8, const LetterStyle& style, std::int32_t room);
// The same word with every stroke a pixel wider to the right, in the same place; `percent` = how full that pixel is.
// The inside of a closed letter (A, B, a, e ...) keeps its size, or it would fill up (#2344).
[[nodiscard]] LetterWord heavier_word(const LetterWord& word, std::int32_t percent = 100);
// How much of the edge's colour the pixel takes, in percent.
[[nodiscard]] std::int32_t edge_percent(const LetterWord& word, const LetterEdge& edge, std::int32_t x, std::int32_t y);
// Draws a word; `at` is the upper left corner of its capitals.
void draw_word(NativePainter& painter, const LetterWord& word, const LetterLook& look, render::Point at);

}  // namespace openmoo2::ui
