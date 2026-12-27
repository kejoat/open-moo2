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

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"

using namespace openmoo2;

namespace {

constexpr render::Size kButton{123, 45};
constexpr std::uint8_t kInk = 40, kGold = 41, kGrey = 42;
constexpr std::uint8_t kPortrait = 35;  // no button uses it; the letters' colour, and found before kInk

// The plate: every row has its own shade, 1 to 30.
std::uint8_t plate(std::int32_t y) {
    return static_cast<std::uint8_t>(1 + y * 29 / 44);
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

TEST_CASE("race words: what cannot be written keeps its painted picture", "[ui][race_words]") {
    const auto painted = art();
    ui::RaceWords some = words();
    some.buttons[2] = "";
    some.buttons[3] = "\xD0\x96";              // a letter without a drawing
    some.buttons[5] = "Nordwestmannschaften";  // wider than the metal
    some.title.clear();
    const auto out = ui::with_race_words(painted, some);
    CHECK(out->buttons[2] == painted->buttons[2]);
    CHECK(out->buttons[3] == painted->buttons[3]);
    CHECK(out->buttons[4] != painted->buttons[4]);
    CHECK(out->buttons[5] == painted->buttons[5]);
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

TEST_CASE("race words: names of ten letters fit without the narrowest letters", "[ui][race_words]") {
    for (const std::string word : {"Tristanier", "Kolonisten"}) {
        CAPTURE(word);
        const ui::LetterWord fitted = ui::fitted_word(word, ui::kNameLetters, 86);
        CHECK(fitted.size.w <= 86);
        CHECK(fitted.size.w > ui::letter_word(word, ui::kNameLetters, ui::kLetterTiers - 1).size.w);
    }
}
