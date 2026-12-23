// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our own lettering of buttons, titles and tabs (#537): every letter has a drawing of its own, long words get narrower
// letters, umlauts have their dots, and the drawing mixes edges with what is below. No game data.
#include "openmoo2/ui/lettering.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

constexpr std::string_view kCapitals = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
constexpr std::string_view kSmall = "abcdefghijklmnopqrstuvwxyz";
constexpr std::array<const ui::LetterStyle*, 7> kStyles{&ui::kMetalLetters,  &ui::kConsoleLetters, &ui::kTitleLetters,
                                                        &ui::kTabLetters,    &ui::kMenuLetters,    &ui::kMonitorLetters,
                                                        &ui::kHeadingLetters};

// Whether some pixel of these rows is covered.
bool any_in_rows(const ui::LetterWord& word, std::int32_t from, std::int32_t before) {
    for (std::int32_t y = from; y < before; ++y) {
        for (std::int32_t x = 0; x < word.size.w; ++x) {
            if (word.at(x, y) > 0) {
                return true;
            }
        }
    }
    return false;
}

// A palette of 64 greys and black everywhere else.
formats::Vga6Palette greys() {
    formats::Vga6Palette p{};
    for (std::uint8_t i = 0; i < 64; ++i) {
        p[i] = {i, i, i};
    }
    return p;
}

}  // namespace

TEST_CASE("lettering: every letter and digit has a drawing unlike all others", "[ui][lettering]") {
    for (const ui::LetterStyle* style : kStyles) {
        for (std::size_t tier = 0; tier < ui::kLetterTiers; ++tier) {
            for (const std::string_view set : {kCapitals, kSmall}) {
                std::vector<ui::LetterWord> seen;
                for (const char c : set) {
                    INFO("letter " << c << ", height " << style->height << ", tier " << tier);
                    ui::LetterWord word = ui::letter_word(std::string(1, c), *style, tier);
                    REQUIRE(word.size.w > 0);
                    // Upright strokes are full, so a letter is never only a shadow.
                    CHECK(*std::ranges::max_element(word.cover) >= ui::kLetterFull / 2);
                    for (const ui::LetterWord& other : seen) {
                        // The letter O and the digit 0 are alike, as in many alphabets of this kind.
                        if (!(set == kCapitals && c == '0')) {
                            CHECK_FALSE(other.cover == word.cover);
                        }
                    }
                    seen.push_back(std::move(word));
                }
            }
        }
    }
}

TEST_CASE("lettering: capitals stand on the line and have their full height", "[ui][lettering]") {
    for (const ui::LetterStyle* style : kStyles) {
        for (const char c : kCapitals) {
            INFO("letter " << c << ", height " << style->height);
            const ui::LetterWord word = ui::letter_word(std::string(1, c), *style, 0);
            const std::int32_t top = ui::kLetterRowsAbove;
            CHECK_FALSE(any_in_rows(word, 0, top));
            CHECK(any_in_rows(word, top, top + 1));
            CHECK(any_in_rows(word, top + style->height - 1, top + style->height));
            CHECK_FALSE(any_in_rows(word, top + style->height, word.size.h));
        }
    }
}

TEST_CASE("lettering: umlauts, signs and characters without a drawing", "[ui][lettering]") {
    for (const std::string_view umlaut : {"Ä", "Ö", "Ü"}) {
        const ui::LetterWord word = ui::letter_word(umlaut, ui::kMetalLetters, 0);
        CHECK(any_in_rows(word, 0, 1));
    }
    CHECK(ui::can_letter("ZURÜCK +10 (1/2): 50 %, OK? JA!"));
    CHECK(ui::can_letter("Größe - ähnlich"));
    CHECK_FALSE(ui::can_letter("CAFÉ"));
    CHECK_FALSE(ui::can_letter("A*B"));
    CHECK_FALSE(ui::can_letter("\xE2\x80\xA6"));
    CHECK(ui::letter_word("", ui::kMetalLetters, 0).size.w == 0);
    CHECK(ui::letter_word("A", ui::kMetalLetters, 99).size == ui::letter_word("A", ui::kMetalLetters, 4).size);
}

TEST_CASE("lettering: a long word gets narrower letters, never less than the narrowest", "[ui][lettering]") {
    for (const ui::LetterStyle* style : kStyles) {
        std::int32_t before = 10000;
        for (std::size_t tier = 0; tier < ui::kLetterTiers; ++tier) {
            const std::int32_t width = ui::letter_word("SCHLIESSEN", *style, tier).size.w;
            CHECK(width <= before);
            before = width;
        }
        const std::int32_t widest = ui::letter_word("SCHLIESSEN", *style, 0).size.w;
        CHECK(ui::fitted_word("SCHLIESSEN", *style, widest).size.w == widest);
        CHECK(ui::fitted_word("SCHLIESSEN", *style, widest - 1).size.w < widest);
        CHECK(ui::fitted_word("SCHLIESSEN", *style, 5).size.w == before);
    }
}

TEST_CASE("lettering: a word can fill a given width, as the main menu's do", "[ui][lettering]") {
    for (const std::string_view word : {"OPTIONS", "OPTIONEN", "CONTINUE", "HALL OF FAME", "MULTI PLAYER"}) {
        INFO(word);
        CHECK(ui::filled_word(word, ui::kMonitorLetters, 127).size.w == 127);
    }
    CHECK(ui::filled_word("I", ui::kMonitorLetters, 127).size.w < 127);  // a single stem stays one
}

TEST_CASE("lettering: strokes in the body's colour, edges mixed with the ground, the rest untouched",
          "[ui][lettering]") {
    ui::Surface surface;
    surface.set_palette(greys());
    surface.fill(40);
    ui::NativePainter painter(surface, surface.palette(), nullptr);
    const ui::LetterWord word = ui::letter_word("A", ui::kMetalLetters, 0);
    ui::draw_word(painter, word, {.body = {2, 2, 2}}, {100, 100});
    bool soft = false;
    for (std::int32_t y = 0; y < word.size.h; ++y) {
        for (std::int32_t x = 0; x < word.size.w; ++x) {
            const std::uint8_t pixel = surface.pixels().at({100 + x, 100 - ui::kLetterRowsAbove + y});
            if (word.at(x, y) == ui::kLetterFull) {
                CHECK(pixel == 2);
            } else if (word.at(x, y) == 0) {
                CHECK(pixel == 40);
            } else {
                soft = soft || (pixel > 2 && pixel < 40);
            }
        }
    }
    CHECK(soft);
    // A ring and letters over the edge of the canvas stay inside it.
    ui::draw_word(painter, word, {.body = {2, 2, 2}, .ring = formats::Vga6{20, 20, 20}}, {-4, -3});
    ui::draw_word(painter, word, {.body = {2, 2, 2}, .ring = formats::Vga6{20, 20, 20}}, {636, 476});
    CHECK(surface.pixels().at({300, 300}) == 40);
}
