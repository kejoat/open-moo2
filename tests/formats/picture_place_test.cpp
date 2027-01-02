// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of the palettes each picture is shown with (#2945). It holds numbers only, so this needs no game data.
#include "openmoo2/formats/picture_place.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

using openmoo2::formats::kNoBasePalette;
using openmoo2::formats::NumberRange;
using openmoo2::formats::PaletteUnder;
using openmoo2::formats::picture_places;
using openmoo2::formats::PicturePlace;
using openmoo2::formats::shown_with;
using openmoo2::formats::ShownWith;

namespace {

constexpr std::size_t kFontPalettes = 13;  // of the font archive

bool same(const ShownWith& a, const ShownWith& b) {
    return a.base == b.base && std::ranges::equal(a.under, b.under);
}

}  // namespace

TEST_CASE("picture places: the table is in order and holds no way twice", "[formats][picture_place]") {
    const auto rows = picture_places();
    REQUIRE_FALSE(rows.empty());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const PicturePlace& row = rows[i];
        CAPTURE(i, row.archive, row.first, row.last);
        CHECK(row.first <= row.last);
        CHECK(row.archive.ends_with(".LBX"));
        CHECK(std::ranges::none_of(row.archive, [](char c) { return c >= 'a' && c <= 'z'; }));
        CHECK((row.shown.base < kFontPalettes || row.shown.base == kNoBasePalette));
        for (const PaletteUnder& u : row.shown.under) {
            CAPTURE(u.archive, u.first, u.last);
            CHECK(u.first <= u.last);
            CHECK(u.archive.ends_with(".LBX"));
            CHECK(u.archive.find('?') == std::string_view::npos);
        }
        int end = -1;  // the ranges stand in order and do not meet
        for (const NumberRange& r : row.shown.taken) {
            CAPTURE(int{r.first}, int{r.last});
            CHECK(int{r.first} > end);
            CHECK(r.first <= r.last);
            end = r.last;
        }
        if (i > 0) {
            const PicturePlace& before = rows[i - 1];
            CHECK(before.archive <= row.archive);
            if (before.archive == row.archive) {
                CHECK(before.first <= row.first);
            }
        }
        // Two rows may hold the same picture only with different palettes.
        for (std::size_t k = 0; k < i; ++k) {
            const PicturePlace& other = rows[k];
            const bool meet = other.archive == row.archive && other.first <= row.last && row.first <= other.last;
            CHECK_FALSE((meet && same(other.shown, row.shown)));
        }
    }
}

TEST_CASE("picture places: an archive is found in any letter case", "[formats][picture_place]") {
    const auto map = shown_with("BUFFER0.LBX", 0);
    REQUIRE(map.size() == 1);
    CHECK(map.front().base == 0);
    REQUIRE(map.front().under.size() == 1);
    CHECK(map.front().under.front() == PaletteUnder{"BUFFER0.LBX", 0, 0});
    for (const std::string_view name : {"buffer0.lbx", "Buffer0.Lbx"}) {
        const auto again = shown_with(name, 0);
        REQUIRE(again.size() == 1);
        CHECK(same(again.front(), map.front()));
    }
    // A family of archives: every number, but no longer name.
    CHECK_FALSE(shown_with("bldg3.lbx", 0).empty());
    CHECK_FALSE(shown_with("TANM_017.LBX", 0).empty());
    CHECK(shown_with("BLDG33.LBX", 0).empty());
    CHECK(shown_with("BLDG.LBX", 0).empty());
}

TEST_CASE("picture places: numbers that change on the screen are known", "[formats][picture_place]") {
    const auto taken = [](std::string_view archive, std::size_t entry, int number) {
        return std::ranges::any_of(shown_with(archive, entry), [number](const ShownWith& way) {
            return std::ranges::any_of(
                way.taken, [number](const NumberRange& r) { return number >= r.first && number <= r.last; });
        });
    };
    CHECK(taken("BUFFER0.LBX", 0, 192));  // the planets of the star box
    CHECK_FALSE(taken("BUFFER0.LBX", 0, 191));
    CHECK(taken("OFFICER.LBX", 21, 255));
    CHECK(taken("COMBAT.LBX", 0, 144));  // the shot that flies
    CHECK(taken("COMBAT.LBX", 0, 175));
    CHECK_FALSE(taken("COMBAT.LBX", 0, 176));
    CHECK_FALSE(taken("COMBAT.LBX", 0, 80));
    CHECK(taken("COMBAT.LBX", 55, 80));                                  // becomes the colour of the planet's owner
    for (const std::size_t globe : {std::size_t{0}, std::size_t{58}}) {  // only the colours of its climate (#3029)
        for (int n = 0; n < 256; ++n) {
            CAPTURE(globe, n);
            CHECK(taken("CMBTPLNT.LBX", globe, n) == (n < 224));
        }
    }
    CHECK_FALSE(taken("COUNCIL.LBX", 1, 200));
}

TEST_CASE("picture places: what is never shown has no palette", "[formats][picture_place]") {
    CHECK(shown_with("NOTHING.LBX", 0).empty());
    CHECK(shown_with("", 0).empty());
    CHECK(shown_with("BUFFER0", 0).empty());
    CHECK(shown_with("HELP.LBX", 0).empty());  // texts
    CHECK(shown_with("SOUND.LBX", 0).empty());
    CHECK(shown_with("BUFFER0.LBX", 100000).empty());
}
