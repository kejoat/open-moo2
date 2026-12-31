// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// German words on the race choice (#1439), on made-up buttons: the painted word goes without a trace, ours stands in
// its place dark and lit, and what cannot be written keeps its picture.
#include "openmoo2/ui/race_words.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "letter_holes.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"

using namespace openmoo2;

namespace {

constexpr render::Size kButton{123, 45};
constexpr std::uint8_t kInk = 40, kGold = 41, kGrey = 42;
constexpr std::uint8_t kPortrait = 35;  // no button uses it; the letters' colour, and found before kInk

// The plate: 1 to 30, a shade more in every row where words stand.
std::uint8_t plate(std::int32_t y) {
    return static_cast<std::uint8_t>(std::clamp(y - 8, 1, 30));
}

std::shared_ptr<const render::Sprite> sprite(std::vector<std::uint8_t> bytes, render::Size size = kButton) {
    render::Sprite s;
    s.size = size;
    s.coding = render::Sprite::Coding::raw;
    s.bytes = std::move(bytes);
    return std::make_shared<const render::Sprite>(std::move(s));
}

// Button `b` with a word of its own length; the lit picture holds only the word, as the original's.
std::array<std::shared_ptr<const render::Sprite>, 2> button(std::size_t b) {
    std::vector<std::uint8_t> normal, lit;
    for (std::int32_t y = 0; y < kButton.h; ++y) {
        for (std::int32_t x = 0; x < kButton.w; ++x) {
            const auto from = 20 + static_cast<std::int32_t>(b);
            const bool word = y >= 14 && y < 29 && x >= from && x < 100 - from / 4 && (x + y) % 5 != 0;
            // One pixel of the first word is its soft edge: dark in both pictures, and all other words cover the place.
            const bool edge = b == 0 && x == 51 && y == 20;
            normal.push_back(edge ? 1 : word ? kInk : plate(y));
            lit.push_back(word && !edge ? kGold : 0);
        }
    }
    return {sprite(std::move(normal)), sprite(std::move(lit))};
}

std::shared_ptr<ui::RaceSelectArt> art() {
    auto out = std::make_shared<ui::RaceSelectArt>();
    for (std::size_t i = 1; i <= 30; ++i) {
        const auto v = static_cast<std::uint8_t>(12 + i);
        out->base_palette[i] = {v, v, v};
    }
    out->base_palette[kInk] = out->base_palette[kPortrait] = {6, 0, 0};
    out->base_palette[kGold] = {53, 38, 0};
    out->base_palette[kGrey] = {45, 45, 45};
    for (std::size_t b = 0; b < ui::kRaceButtons; ++b) {
        out->buttons[b] = button(b);
    }
    out->title = out->picture_title = sprite(std::vector<std::uint8_t>(40, kGrey), {10, 4});
    return out;
}

ui::RaceWords words() {
    ui::RaceWords out;
    out.buttons.fill("Wörter");
    out.last_race = "Letzte";
    out.title = "WÄHLEN";
    out.picture_title = "BILD";
    return out;
}

std::int32_t count(const ui::PixelImage& image, std::int16_t colour) {
    return static_cast<std::int32_t>(std::ranges::count(image.pixels, colour));
}

}  // namespace

TEST_CASE("race words: the painted word is wiped off, the plate below it is whole", "[ui][race_words]") {
    const auto bare = ui::bare_race_buttons(*art());
    for (std::size_t b = 0; b < bare.size(); ++b) {
        CAPTURE(b);
        REQUIRE(bare[b].size.w == kButton.w);
        std::int32_t wrong = 0;
        for (std::int32_t y = 0; y < kButton.h; ++y) {
            for (std::int32_t x = 0; x < kButton.w; ++x) {
                wrong += bare[b].at(x, y) != plate(y) ? 1 : 0;
            }
        }
        CHECK(wrong == 0);
    }
}

// The painted buttons shine at both ends and are even in the middle, and their letters have soft edges: the light of
// the ends must not run through the middle as bright lines (#2431).
TEST_CASE("race words: the metal behind the word is as even as beside it", "[ui][race_words]") {
    constexpr std::int32_t kMiddle = 14, kBright = 12, kEnd = 24;  // shades; columns of a shining end
    const auto metal = [](std::int32_t x) {
        const std::int32_t deep = std::max(kEnd - std::min(x, kButton.w - 1 - x), 0);
        return static_cast<std::uint8_t>(kMiddle + kBright * deep / kEnd);
    };
    const auto painted = art();
    for (std::size_t b = 0; b < ui::kRaceButtons; ++b) {
        const auto from = 14 + static_cast<std::int32_t>(b % 7);
        const auto letter = [&](std::int32_t x, std::int32_t y) {
            return y >= 14 && y < 29 && x >= from && x < kButton.w - from &&
                   (x + static_cast<std::int32_t>(b % 2)) % 6 < 3;  // two columns of six are never seen
        };
        std::vector<std::uint8_t> normal, lit;
        for (std::int32_t y = 0; y < kButton.h; ++y) {
            for (std::int32_t x = 0; x < kButton.w; ++x) {
                const bool edge = letter(x - 1, y) || letter(x + 1, y) || letter(x, y - 1) || letter(x, y + 1);
                normal.push_back(letter(x, y) ? kInk : static_cast<std::uint8_t>(edge ? metal(x) - 6 : metal(x)));
                lit.push_back(letter(x, y) ? kGold : 0);
            }
        }
        painted->buttons[b] = {sprite(std::move(normal)), sprite(std::move(lit))};
    }
    const auto bare = ui::bare_race_buttons(*painted);
    for (std::size_t b = 0; b < bare.size(); ++b) {
        CAPTURE(b);
        REQUIRE(bare[b].size.w == kButton.w);
        std::int32_t brighter = 0, darker = 0;  // a filled place of the shining ends may be some shades off
        for (std::int32_t y = 0; y < kButton.h; ++y) {
            for (std::int32_t x = 0; x < kButton.w; ++x) {
                const std::int32_t off = std::min(x, kButton.w - 1 - x) < kEnd + 6 ? 3 : 0;
                brighter += bare[b].at(x, y) > metal(x) + off ? 1 : 0;
                darker += bare[b].at(x, y) < metal(x) - off ? 1 : 0;
            }
        }
        CHECK(brighter == 0);
        CHECK(darker == 0);
    }
}

// Changed pictures whose words all cover a corner of the button: known metal lies on one side only.
TEST_CASE("race words: a word that reaches the button's edge goes too", "[ui][race_words]") {
    const auto painted = art();
    for (auto& button : painted->buttons) {
        std::vector<std::uint8_t> normal, lit;
        for (std::int32_t y = 0; y < kButton.h; ++y) {
            for (std::int32_t x = 0; x < kButton.w; ++x) {
                const bool word = x < 40 && y < 25;
                normal.push_back(word ? kInk : plate(y));
                lit.push_back(word ? kGold : 0);
            }
        }
        button = {sprite(std::move(normal)), sprite(std::move(lit))};
    }
    for (const ui::PixelImage& bare : ui::bare_race_buttons(*painted)) {
        CHECK(count(bare, kInk) == 0);
    }
}

TEST_CASE("race words: our letters stand dark and lit in the word's place", "[ui][race_words]") {
    const auto painted = art();
    const auto out = ui::with_race_words(painted, words());
    REQUIRE(out != nullptr);
    for (std::size_t b = 0; b < ui::kRaceButtons; ++b) {
        CAPTURE(b);
        CHECK(out->buttons[b][0] != painted->buttons[b][0]);
        const ui::PixelImage dark = ui::to_pixels(*out->buttons[b][0]);
        const ui::PixelImage lit = ui::to_pixels(*out->buttons[b][1]);
        REQUIRE(dark.size.w == kButton.w);
        CHECK(count(dark, kInk) > 100);
        CHECK(count(dark, kGold) == 0);
        CHECK(count(lit, kGold) > 100);
        CHECK(count(lit, kInk) == 0);
        // The portrait's part of the palette changes with every people: none of its entries is used.
        CHECK(count(dark, kPortrait) == 0);
        std::int32_t outside = 0;
        for (std::int32_t y = 0; y < kButton.h; ++y) {
            for (std::int32_t x = 0; x < kButton.w; ++x) {
                const bool place = x >= 15 && x < 108 && y >= 11 && y < 33;
                outside += !place && dark.at(x, y) != plate(y) ? 1 : 0;
            }
        }
        CHECK(outside == 0);
    }
    // The titles: see-through around the letters, in the middle over the buttons.
    const ui::PixelImage title = ui::to_pixels(*out->title);
    CHECK(count(title, kGrey) > 100);
    CHECK(title.at(0, 0) < 0);
    CHECK(out->title_at.x + title.size.w / 2 == 475);
    CHECK(out->title_at.y > 40);  // clear of the frame above, with the dots of its umlaut
    CHECK(out->picture_title_at.x > out->title_at.x);
    CHECK(out->last_race_button[0] == nullptr);  // not offered: it does not appear
}

// The painted letters are soft (#1682): full strokes, one pixel of half-tone beside them, then the bare metal.
TEST_CASE("race words: the strokes are full and end in one pixel of half-tone", "[ui][race_words]") {
    const auto painted = art();
    ui::RaceWords one = words();
    one.buttons.fill("I");  // a single upright stroke
    const auto out = ui::with_race_words(painted, one);
    const auto light = [&](std::int16_t v) {
        return std::int32_t{painted->base_palette[static_cast<std::size_t>(v)].r};
    };
    const ui::PixelImage dark = ui::to_pixels(*out->buttons[0][0]);
    const ui::PixelImage lit = ui::to_pixels(*out->buttons[0][1]);
    constexpr std::int32_t kRow = 21;
    std::int32_t from = 0;
    while (from < kButton.w && dark.at(from, kRow) != kInk) {
        ++from;
    }
    REQUIRE(from < kButton.w);
    std::int32_t to = from;
    while (dark.at(to, kRow) == kInk) {
        ++to;
    }
    const std::int32_t metal = light(plate(kRow));
    for (const std::int32_t x : {from - 1, to}) {
        CHECK(light(dark.at(x, kRow)) <= metal * 5 / 6);
        CHECK(light(dark.at(x, kRow)) > metal / 2);
    }
    CHECK(dark.at(from - 2, kRow) == plate(kRow));
    CHECK(light(dark.at(to + 1, kRow)) >= metal - 1);  // the last pixel of the stroke may be partly full
    // Lit: the same place, a pixel wider.
    CHECK(lit.at(from, kRow) == kGold);
    // ... which is two thirds full (#2344).
    CHECK(lit.at(to, kRow) != plate(kRow));
    CHECK(light(lit.at(to, kRow)) > (light(kGold) + metal) / 2);
    CHECK(light(lit.at(to, kRow)) <= light(kGold));
    CHECK(lit.at(to + 1, kRow) != kGold);
}

// A lit word is wider to the right; the inside of its closed letters is not (#2344).
TEST_CASE("race words: the holes of the letters are as large lit as dark", "[ui][race_words]") {
    const ui::LetterStyle style = ui::name_letters();
    const std::int32_t percent = ui::softened(0, 100, ui::kLetterSoftness);  // how full the pixel more is
    struct Row {
        std::string letter;
        std::int32_t least;  // pixels of plain metal inside the letter
    };
    const std::array<Row, 8> rows{{{"A", 14}, {"Ä", 14}, {"B", 5}, {"P", 5}, {"R", 5}, {"a", 4}, {"e", 4}, {"o", 5}}};
    for (const Row& row : rows) {
        const ui::LetterWord dark = ui::letter_word(row.letter, style, 0);
        const ui::LetterWord lit = ui::heavier_word(dark, percent);
        const auto open = [](const ui::LetterWord& w) {
            return letter_holes::free_pixels(w.size.w, w.size.h,
                                             [&](std::int32_t x, std::int32_t y) { return w.at(x, y); });
        };
        INFO(row.letter << ": dark " << open(dark) << ", lit " << open(lit));
        CHECK(open(dark) >= row.least);
        CHECK(open(lit) == open(dark));
        CHECK(lit.size.w == dark.size.w + 1);
    }
    // The pixel more is two thirds full: 10 of 16. The stroke has three full pixels, the pixel more is the next one.
    const ui::LetterWord stroke = ui::letter_word("I", style, 0);
    CHECK(stroke.at(2, 10) == ui::kLetterFull);
    CHECK(ui::heavier_word(stroke, percent).at(3, 10) == 10);
}

TEST_CASE("race words: what cannot be written keeps its painted picture", "[ui][race_words]") {
    const auto painted = art();
    ui::RaceWords some = words();
    some.buttons[2] = "";
    some.buttons[3] = "\xD0\x96";     // a letter without a drawing
    some.buttons[5] = "WWWWWWWWWWW";  // wider than the metal even at the last tier
    some.title.clear();
    const auto out = ui::with_race_words(painted, some);
    CHECK(out->buttons[2] == painted->buttons[2]);
    CHECK(out->buttons[3] == painted->buttons[3]);
    CHECK(out->buttons[4] != painted->buttons[4]);
    some.buttons[5] = "WWWWWW...";
    const auto shortened = ui::with_race_words(painted, some);
    for (std::size_t lit = 0; lit < 2; ++lit) {
        CHECK(out->buttons[5][lit] != painted->buttons[5][lit]);
        CHECK(ui::to_pixels(*out->buttons[5][lit]).pixels == ui::to_pixels(*shortened->buttons[5][lit]).pixels);
    }
    // Every width has room or dots, in soft and hard letters; no gap stands before the dots.
    for (const std::int32_t softness : {0, ui::kLetterSoftness}) {
        some.buttons[5] = "WWWWWW WWWW";
        const auto parted = ui::with_race_words(painted, some, softness);
        some.buttons[5] = "WWWWWW...";
        CHECK(ui::to_pixels(*parted->buttons[5][0]).pixels ==
              ui::to_pixels(*ui::with_race_words(painted, some, softness)->buttons[5][0]).pixels);
    }
    CHECK(out->title == painted->title);
    CHECK(out->title_at == ui::kRaceTitleAt);
    // A changed picture that shows no lit word: nobody knows where its word stands, so all stay as they are.
    const auto dull = art();
    dull->buttons[6][1] = dull->buttons[6][0];
    CHECK(ui::with_race_words(dull, words()) == dull);
    // Without the pictures nothing is touched.
    const auto empty = std::make_shared<const ui::RaceSelectArt>();
    CHECK(ui::with_race_words(empty, words()) == empty);
}

TEST_CASE("race words: names of ten letters fit without squeezed letters", "[ui][race_words]") {
    for (const std::string word : {"Tristanier", "Kolonisten"}) {
        CAPTURE(word);
        CHECK(ui::race_name_tier(word) <= ui::kNarrowestName);
        CHECK(ui::letter_word(word, ui::name_letters(), ui::race_name_tier(word)).size.w <= 92);
    }
    // As wide as the soft letters were (#2344): a word that just fits keeps its letters.
    CHECK(ui::race_name_tier("Filterung") == 0);
    CHECK(ui::race_name_tier("Blockaden") == 1);
    CHECK(ui::letter_word("Blockaden", ui::name_letters(), 1).size.w == 92);
    CHECK(ui::race_name_tier("Eigenes") == 0);
    CHECK(ui::race_name_tier("Letztes") == 0);
    CHECK(ui::race_name_tier("Eigenes Volk") > ui::kNarrowestName);  // too long (#1682)
}

// A mod's name may have signs that our lettering does not draw; the painted old name must not stay for it (#2771).
TEST_CASE("race words: a name with signs without a drawing still gets its button", "[ui][race_words]") {
    CHECK(ui::race_button_name("M\xC3\xBCller-Folk 7") == "M\xC3\xBCller-Folk 7");
    CHECK(ui::race_button_name("The \"X\"") == "The 'X'");
    CHECK(ui::race_button_name("A*B=C") == "ABC");
    CHECK(ui::race_button_name("***") == "?");
    CHECK(ui::race_button_name("* *") == "?");
    for (char c = ' '; c < '\x7F'; ++c) {  // every sign of a name can be written afterwards
        CAPTURE(c);
        CHECK(ui::can_letter(ui::race_button_name(std::string("A") + c)));
    }
}
