// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The PNG reader with transparency (#2426), in every kind of colour a file can have; decode_png leaves it out as
// before.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "../made_up_png.hpp"
#include "openmoo2/formats/png.hpp"

using namespace openmoo2;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Both readers on the same file: the colours are the same, and only one of them tells how far a pixel covers.
Bytes read(const test::MadePng& png) {
    const Bytes file = test::png_file(png);
    const auto with = formats::decode_png_rgba(file);
    const auto without = formats::decode_png(file);
    REQUIRE(with);
    REQUIRE(without);
    REQUIRE(with->width == png.width);
    REQUIRE(with->height == png.height);
    Bytes colours;
    for (std::size_t i = 0; i < with->rgba.size(); ++i) {
        if (i % 4 != 3) {
            colours.push_back(with->rgba[i]);
        }
    }
    CHECK(colours == without->rgb);
    return with->rgba;
}

}  // namespace

TEST_CASE("PNG: the transparency of every kind of colour (#2426)", "[formats][png]") {
    // Colours with cover, grey with cover.
    CHECK(read({.width = 2, .height = 1, .colour_type = 6, .pixels = {1, 2, 3, 0, 4, 5, 6, 200}}) ==
          Bytes{1, 2, 3, 0, 4, 5, 6, 200});
    CHECK(read({.width = 2, .height = 1, .colour_type = 4, .pixels = {9, 0, 8, 128}}) ==
          Bytes{9, 9, 9, 0, 8, 8, 8, 128});
    // A list of colours: the list of covers may be shorter, the rest is solid.
    CHECK(read({.width = 3,
                .height = 1,
                .colour_type = 3,
                .pixels = {0, 1, 2},
                .colours = {10, 11, 12, 20, 21, 22, 30, 31, 32},
                .transparent = {0, 77}}) == Bytes{10, 11, 12, 0, 20, 21, 22, 77, 30, 31, 32, 255});
    // One clear colour among the others.
    CHECK(read({.width = 2, .height = 1, .colour_type = 0, .pixels = {5, 6}, .transparent = {0, 6}}) ==
          Bytes{5, 5, 5, 255, 6, 6, 6, 0});
    CHECK(read({.width = 2,
                .height = 1,
                .colour_type = 2,
                .pixels = {1, 2, 3, 1, 2, 4},
                .transparent = {0, 1, 0, 2, 0, 3}}) == Bytes{1, 2, 3, 0, 1, 2, 4, 255});
    // None at all, and a list of a wrong length says nothing.
    CHECK(read({.width = 1, .height = 2, .colour_type = 2, .pixels = {1, 2, 3, 4, 5, 6}}) ==
          Bytes{1, 2, 3, 255, 4, 5, 6, 255});
    CHECK(read({.width = 1, .height = 1, .colour_type = 0, .pixels = {6}, .transparent = {0, 6, 0}}) ==
          Bytes{6, 6, 6, 255});
}

TEST_CASE("PNG: a wrong file is refused with and without its transparency (#2426)", "[formats][png]") {
    const auto refused = [](const Bytes& file) {
        const auto with = formats::decode_png_rgba(file);
        const auto without = formats::decode_png(file);
        REQUIRE_FALSE(with);
        REQUIRE_FALSE(without);
        CHECK(with.error() == without.error());
    };
    const Bytes good = test::square_png(4, {1, 2, 3, 4});
    for (std::size_t length = 0; length < good.size() - 12; ++length) {  // the last chunk holds nothing
        refused(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length)));
    }
    refused(test::png_file({.width = 1, .height = 1, .colour_type = 3, .pixels = {1}, .colours = {1, 2, 3}}));
    refused(test::png_file({.width = 1, .height = 1, .depth = 16, .colour_type = 0, .pixels = {1, 2}}));
    refused(test::png_file({.width = 5, .height = 1, .colour_type = 6, .pixels = {1, 2, 3, 4}}));  // too few
}
