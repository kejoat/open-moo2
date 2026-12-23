// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Pictures made taller by rows of their own (docs/design/tall-screens.md), on made-up pictures.
#include "openmoo2/ui/tall_picture.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

using namespace openmoo2;

namespace {

// Every pixel tells its row and whether it stands left or right of column 6.
render::Framebuffer8 made_up() {
    render::Framebuffer8 out({10, 40}, 0);
    for (std::int32_t y = 0; y < 40; ++y) {
        for (std::int32_t x = 0; x < 10; ++x) {
            out.put({x, y}, static_cast<std::uint8_t>(y + (x < 6 ? 0 : 100)));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("tall picture: new rows are counted back from the cut", "[ui][tall]") {
    using Rows = std::vector<std::int32_t>;
    const std::array<ui::RowInsert, 1> above{{{.before = 4, .first = 1, .last = 4, .count = 5}}};
    CHECK(ui::inserted_rows(above, 6) == Rows{0, 1, 2, 3, 2, 3, 1, 2, 3, 4, 5});
    const std::array<ui::RowInsert, 1> below{{{.before = 2, .first = 2, .last = 4, .count = 3}}};
    CHECK(ui::inserted_rows(below, 5) == Rows{0, 1, 3, 2, 3, 2, 3, 4});
    const std::array<ui::RowInsert, 2> two{
        {{.before = 1, .first = 0, .last = 1, .count = 2}, {.before = 3, .first = 2, .last = 3, .count = 1}}};
    CHECK(ui::inserted_rows(two, 4) == Rows{0, 0, 0, 1, 2, 2, 3});
    CHECK(ui::inserted_rows({}, 3) == Rows{0, 1, 2});
}

TEST_CASE("tall picture: a pattern with a period has no step at the lower edge for any number", "[ui][tall]") {
    constexpr std::int32_t kPeriod = 7;
    for (std::int32_t count = 1; count <= 240; ++count) {
        const std::array<ui::RowInsert, 1> cut{{{.before = 21, .first = 14, .last = 21, .count = count}}};
        const auto rows = ui::inserted_rows(cut, 40);
        REQUIRE(rows.size() == static_cast<std::size_t>(40 + count));
        for (std::size_t y = 22; y < rows.size(); ++y) {  // from the first new row on
            REQUIRE((rows[y] - rows[y - 1] - 1) % kPeriod == 0);
        }
    }
}

TEST_CASE("tall picture: every zone of columns has its own cuts", "[ui][tall]") {
    const render::Framebuffer8 original = made_up();
    for (const std::int32_t extra : {1, 45, 53, 60, 120, 240}) {
        const std::array<ui::PictureZone, 2> zones{
            {{0, 6, {{.before = 10, .first = 5, .last = 10, .count = extra}}},
             {6,
              10,
              {{.before = 8, .first = 8, .last = 9, .count = extra / 2},
               {.before = 30, .first = 20, .last = 30, .count = extra - extra / 2}}}}};
        const render::Framebuffer8 tall = ui::make_tall_picture(original, zones, 40 + extra);
        REQUIRE(tall.size() == render::Size{10, 40 + extra});
        const auto left = ui::inserted_rows(zones[0].inserts, 40);
        const auto right = ui::inserted_rows(zones[1].inserts, 40);
        for (std::int32_t y = 0; y < tall.height(); ++y) {
            CAPTURE(extra, y);
            REQUIRE(tall.at({5, y}) == left[static_cast<std::size_t>(y)]);
            REQUIRE(tall.at({6, y}) == right[static_cast<std::size_t>(y)] + 100);
        }
    }
}

TEST_CASE("tall picture: without new rows it is the picture itself", "[ui][tall]") {
    const render::Framebuffer8 original = made_up();
    const std::array<ui::PictureZone, 1> zones{{{0, 10, {{.before = 10, .first = 5, .last = 10, .count = 0}}}}};
    const render::Framebuffer8 same = ui::make_tall_picture(original, zones, 40);
    CHECK(same.size() == original.size());
    CHECK(std::vector(same.pixels().begin(), same.pixels().end()) ==
          std::vector(original.pixels().begin(), original.pixels().end()));
}

TEST_CASE("tall picture: buttons move and grow with the cuts of the picture", "[ui][tall]") {
    const std::array<ui::RowInsert, 2> cuts{
        {{.before = 10, .first = 5, .last = 10, .count = 45}, {.before = 30, .first = 20, .last = 30, .count = 8}}};
    CHECK(ui::row_shift(cuts, 9) == 0);
    CHECK(ui::row_shift(cuts, 10) == 45);
    CHECK(ui::row_shift(cuts, 30) == 53);
    CHECK(ui::tall_rect({1, 2, 3, 8}, cuts) == render::Rect{1, 2, 3, 8});      // ends at the cut
    CHECK(ui::tall_rect({1, 10, 3, 20}, cuts) == render::Rect{1, 55, 3, 20});  // between both
    CHECK(ui::tall_rect({1, 9, 3, 2}, cuts) == render::Rect{1, 9, 3, 47});     // a cut inside: it grows
    CHECK(ui::tall_rect({1, 0, 3, 40}, cuts) == render::Rect{1, 0, 3, 93});
    CHECK(ui::tall_rect({1, 12, 3, 0}, cuts) == render::Rect{1, 12, 3, 0});
    CHECK(ui::tall_rect({1, 12, 3, 4}, {}) == render::Rect{1, 12, 3, 4});
}

TEST_CASE("tall picture: a pattern goes on from above without a step", "[ui][tall]") {
    for (std::int32_t count = 0; count <= 20; ++count) {
        std::vector<ui::RowInsert> cut;
        ui::add_continued_rows(cut, {.before = 9, .first = 6, .last = 9, .count = count});
        const auto rows = ui::inserted_rows(cut, 20);
        REQUIRE(rows.size() == static_cast<std::size_t>(20 + count));
        for (std::int32_t y = 0; y < 9 + count; ++y) {
            CAPTURE(count, y);
            REQUIRE(rows[static_cast<std::size_t>(y)] % 3 == y % 3);
        }
        CHECK(rows[static_cast<std::size_t>(9 + count)] == 9);
    }
}

TEST_CASE("tall picture: a sprite is made taller while it is drawn", "[ui][tall]") {
    render::Sprite sprite;
    sprite.size = {2, 20};
    sprite.coding = render::Sprite::Coding::raw;
    for (std::uint8_t y = 0; y < 20; ++y) {
        sprite.bytes.insert(sprite.bytes.end(), 2, static_cast<std::uint8_t>(y + 1));
    }
    for (const std::int32_t count : {0, 1, 4, 5, 11}) {
        ui::Surface s;
        const ui::RowInsert cut{.before = 10, .first = 6, .last = 10, .count = count};
        ui::draw_tall_sprite(s, sprite, {5, 7}, cut);
        const auto rows = ui::inserted_rows({&cut, 1}, 20);
        for (std::size_t y = 0; y < rows.size(); ++y) {
            CAPTURE(count, y);
            CHECK(s.pixels().at({6, 7 + static_cast<std::int32_t>(y)}) == rows[y] + 1);
        }
        CHECK(s.pixels().at({6, 7 + 20 + count}) == 0);
        CHECK_FALSE(s.clip());
    }
}
