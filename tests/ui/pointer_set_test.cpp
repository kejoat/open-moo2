// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The 13 built-in sets of mouse pointers (#2426, #2440): every drawing can be read and is the one that was approved,
// and each of the original's numbers has its shape.
#include "openmoo2/ui/pointer_set.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/sha256.hpp"
#include "openmoo2/ui/pointer.hpp"

using namespace openmoo2;
using ui::PointerShape;

namespace {

constexpr std::size_t shape_at(PointerShape shape) {
    return static_cast<std::size_t>(shape);
}

}  // namespace

TEST_CASE("pointer sets: every kind of every people is there, with its movements (#2426, #2440)", "[ui][pointer]") {
    for (std::size_t race = 0; race < ui::kPointerSets; ++race) {
        const ui::PointerSetPtr looks = ui::built_in_pointers(race);
        REQUIRE(looks);
        CHECK(ui::built_in_pointers(race) == looks);  // read once
        for (std::size_t shape = 0; shape < ui::kPointerShapes; ++shape) {
            INFO("set " << race << ", " << ui::pointer_shape_name(shape));
            const ui::PointerLooks& l = looks->shapes[shape];
            REQUIRE(l.idle);
            const bool over = shape == shape_at(PointerShape::scan) || shape == shape_at(PointerShape::boarding);
            CHECK(bool{l.over} == over);
            CHECK(bool{l.click} == (!over && shape != shape_at(PointerShape::waiting)));
            for (const auto& film : {l.idle, l.click, l.over}) {
                if (!film) {
                    continue;
                }
                CHECK(film->dots == render::kPointerDots);  // of the game's picture
                CHECK(film->hot == l.idle->hot);            // a movement never changes what is clicked
                CHECK(film->each.count() >= 30);
                CHECK(std::ranges::all_of(film->pictures, [](const render::Rgba32Image& picture) {
                    return picture.size == render::Size{32, 32} && picture.bytes.size() == 32 * 32 * 4;
                }));
            }
            if (l.click) {  // short: the pointer soon tells again what it stands for
                CHECK(l.click->length().count() <= 800);
            }
            CHECK((shape != shape_at(PointerShape::waiting) || l.idle->pictures.size() > 1));
        }
    }
    CHECK_FALSE(ui::built_in_pointers(ui::kPointerSets));
}

TEST_CASE("pointer sets: every pixel is that of the approved drawings (#2426)", "[ui][pointer]") {
    std::vector<std::uint8_t> all;
    for (std::size_t shape = 0; shape < ui::kPointerShapes; ++shape) {
        for (std::size_t race = 0; race < ui::kPointerSets; ++race) {
            const ui::PointerLooks& l = ui::built_in_pointers(race)->shapes[shape];
            for (const auto& film : {l.idle, l.click, l.over}) {
                if (film) {
                    for (const render::Rgba32Image& picture : film->pictures) {
                        all.insert(all.end(), picture.bytes.begin(), picture.bytes.end());
                    }
                }
            }
        }
    }
    // Worked out from the drawings themselves by another program. New drawings: a new number.
    CHECK(sha256_hex(std::span<const std::uint8_t>{all}) ==
          "6e45ead43379fcec391715ff4d7e95874689325eb6c8d3d27a1d5d59dd7f09b3");
}

TEST_CASE("pointer sets: the original's pictures take the room of the drawings (#2818)", "[ui][pointer]") {
    formats::PaletteEntry images{};
    images.cursors[0][0] = 5;
    const auto original = ui::original_pointer_film(images, {}, ui::kPointerNormal, 0);
    REQUIRE(original);
    CHECK(original->dots == render::PointerFilm{}.dots);
}

TEST_CASE("pointer sets: the shape of each of the original's numbers (#2426)", "[ui][pointer]") {
    const auto use = [](PointerShape shape, bool over = false) {
        return std::optional{ui::PointerUse{shape_at(shape), over}};
    };
    for (const bool battle : {false, true}) {
        CHECK(ui::pointer_use(ui::kPointerNormal, battle) == use(PointerShape::normal));
        CHECK(ui::pointer_use(ui::kPointerNo, battle) == use(PointerShape::denied));
        for (const int none : {0, 19, 20, 21, -1}) {
            CHECK_FALSE(ui::pointer_use(none, battle));
        }
    }
    for (int number = 3; number <= 18; ++number) {
        INFO(number);
        const auto outside = ui::pointer_use(number, false);
        CHECK(outside == (number >= 7 && number <= 10 ? use(PointerShape::waiting) : std::nullopt));
        const auto inside = ui::pointer_use(number, true);
        REQUIRE(inside);
        if (number >= 4 && number <= 11) {
            CHECK(*inside == ui::PointerUse{shape_at(PointerShape::move_first) + static_cast<std::size_t>(number - 4)});
        }
    }
    CHECK(ui::pointer_use(3, true) == use(PointerShape::boarding, true));
    CHECK(ui::pointer_use(12, true) == use(PointerShape::attack, true));
    CHECK(ui::pointer_use(13, true) == use(PointerShape::scan, true));
    CHECK(ui::pointer_use(14, true) == use(PointerShape::scan));
    CHECK(ui::pointer_use(15, true) == use(PointerShape::waiting));
    CHECK(ui::pointer_use(18, true) == use(PointerShape::waiting));
    CHECK(ui::pointer_shape_name(shape_at(PointerShape::move_first)) == "move-e");
    CHECK(ui::pointer_shape_name(ui::kPointerShapes).empty());
}

// The arrow of a move points where the ship goes: its weight lies on that side of the middle.
TEST_CASE("pointer sets: the eight ways of a move are turned the right way (#2426)", "[ui][pointer]") {
    const auto mean = [](const render::Rgba32Image& picture) {
        double x = 0, y = 0, n = 0;
        for (std::int32_t i = 0; i < 32 * 32; ++i) {
            if (picture.bytes[static_cast<std::size_t>(i) * 4 + 3] > 0) {
                x += i % 32;
                y += i / 32;
                n += 1;
            }
        }
        return std::pair{x / n, y / n};
    };
    // Opposite ways are not the same picture, and a quarter turn changes it as well.
    for (std::size_t race = 0; race < ui::kPointerSets; ++race) {
        const auto& shapes = ui::built_in_pointers(race)->shapes;
        const auto first = shape_at(PointerShape::move_first);
        for (std::size_t way = 0; way < ui::kPointerWays; ++way) {
            const auto& one = shapes[first + way].idle->pictures.front();
            for (const std::size_t turned : {std::size_t{2}, std::size_t{4}}) {
                CHECK(one.bytes != shapes[first + (way + turned) % ui::kPointerWays].idle->pictures.front().bytes);
            }
        }
        const auto right = mean(shapes[first].idle->pictures.front());
        const auto left = mean(shapes[first + 4].idle->pictures.front());
        CHECK(std::abs(right.first + left.first - 31) < 2.5);  // mirrored at the middle
    }
}

TEST_CASE("pointer sets: a wrong text gives no shape (#2426)", "[ui][pointer]") {
    const std::string good = "hot 1 2\na 102030\nb 40506080\nidle 100\n+\n0 0 ab\n+\n0 1 .\n= 0\nclick 50\n= 1\n";
    const auto looks = ui::read_pointer_shape(good);
    REQUIRE(looks);
    REQUIRE(looks->idle->pictures.size() == 3);
    CHECK(looks->idle->hot == render::Point{1, 2});
    CHECK(looks->idle->each == std::chrono::milliseconds{100});
    CHECK(looks->idle->pictures[0].bytes[0] == 0x10);
    CHECK(looks->idle->pictures[0].bytes[3] == 255);
    CHECK(looks->idle->pictures[0].bytes[7] == 0x80);
    CHECK(looks->idle->pictures[1].bytes[7] == 0);  // only this dot is another one
    CHECK(looks->idle->pictures[1].bytes[0] == 0x10);
    CHECK(looks->idle->pictures[2].bytes == looks->idle->pictures[0].bytes);
    REQUIRE(looks->click);
    CHECK(looks->click->pictures[0].bytes == looks->idle->pictures[1].bytes);
    CHECK_FALSE(looks->over);
    for (const char* const wrong :
         {"", "hot 1\n", "hot 1 32\n", "hot 1 2\n", "hot 1 2\na 1020\n", "hot 1 2\nab 102030\n", "hot 1 2\na 10203x\n",
          "hot 1 2\na 102030\nidle\n", "hot 1 2\na 102030\nidle 0\n", "hot 1 2\na 102030\nidle 100\n",
          "hot 1 2\na 102030\nidle 100\n0 0 a\n", "hot 1 2\na 102030\nidle 100\n+\n0 0 c\n",
          "hot 1 2\na 102030\nidle 100\n+\n0 31 aa\n", "hot 1 2\na 102030\nidle 100\n+\n32 0 a\n",
          "hot 1 2\na 102030\nidle 100\n+\n0 0 a a\n", "hot 1 2\na 102030\nidle 100\n= 0\n",
          "hot 1 2\na 102030\nidle 100\n+\n= 0\n0 0 a\n", "hot 1 2\na 102030\nclick 100\n+\n"}) {
        INFO(wrong);
        CHECK_FALSE(ui::read_pointer_shape(wrong));
    }
}

TEST_CASE("pointer sets: a kind without a drawing shows the original's picture (#2426)", "[ui][pointer]") {
    formats::PaletteEntry images;
    images.cursors[16][25] = 7;  // number 17, second row, second dot
    formats::Palette palette;
    palette.colors[7] = {1, 2, 3};
    const auto film = ui::original_pointer_film(images, palette, 17, 12);
    REQUIRE(film);
    CHECK(film->dots == render::kPointerDots);
    CHECK(film->hot == render::Point{12, 12});
    REQUIRE(film->pictures.size() == 1);
    CHECK(film->pictures[0].size == render::Size{24, 24});
    CHECK(film->pictures[0].bytes[25 * 4 + 2] == 3);
    CHECK(film->pictures[0].bytes[25 * 4 + 3] == 255);
    CHECK(film->pictures[0].bytes[3] == 0);
    for (const int none : {0, 16, 20, 21}) {  // nothing is drawn there: the original shows no pointer
        CHECK_FALSE(ui::original_pointer_film(images, palette, none, 0));
    }
}
