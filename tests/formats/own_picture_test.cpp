// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A PNG in place of a still picture of the data (#2945): sizes, colours, clear and translucent dots, and that what was
// not painted over is drawn as before. All pictures are made up here.
#include "openmoo2/formats/own_picture.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include "gfx_builder.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
using test::RleFrame;

namespace {

using Pixel = std::array<std::uint8_t, 4>;

// A palette in which number n is (n % 64, n / 64, 7); `other` = the same with other colours from 200 on.
Vga6Palette palette(bool other = false) {
    Vga6Palette out{};
    for (std::size_t n = 0; n < out.size(); ++n) {
        out[n] = {static_cast<std::uint8_t>(n % 64), static_cast<std::uint8_t>(n / 64),
                  static_cast<std::uint8_t>(other && n >= 200 ? 8 : 7)};
    }
    return out;
}

PictureSlot slot_of(std::vector<std::uint8_t> entry, std::vector<Vga6Palette> ways = {palette()}) {
    PictureSlot out{.entry = std::move(entry), .ways = std::move(ways)};
    auto picture = parse_picture(out.entry);
    REQUIRE(picture);
    out.picture = std::move(*picture);
    for (std::size_t b = 0; b < out.blends.size(); ++b) {  // two with the same look, one that changes nothing
        out.blends[b] = {static_cast<std::uint8_t>(b == 15 ? 0 : 5 * b + 5), 1, 2, static_cast<std::uint8_t>(b)};
    }
    out.blends[9] = out.blends[8];
    return out;
}

// 6 x 3: two runs without a gap in row 0, nothing in row 1, a run with a 0 in row 2.
std::vector<std::uint8_t> entry(std::uint8_t flags = 0) {
    return test::make_picture(
        6, 3, {RleFrame(0).run(1, {10, 11}).run(0, {12}).down(2).run(0, {20, 0, 0xF8, 0xF9}).done()}, flags);
}

Pixel colour(const Vga6Palette& p, std::size_t n) {
    return {expand_6bit(p[n].r), expand_6bit(p[n].g), expand_6bit(p[n].b), 255};
}
void put(RgbaImage& image, std::size_t x, std::size_t y, const Pixel& dot) {
    std::ranges::copy(dot, image.rgba.begin() + static_cast<std::ptrdiff_t>(4 * (y * image.width + x)));
}

// The runs of a picture as the map draws them: row, skip and column, and the bytes.
using Runs = std::vector<std::tuple<std::size_t, std::size_t, std::size_t, std::vector<std::uint8_t>>>;
Runs runs(const std::vector<std::uint8_t>& bytes) {
    const auto picture = parse_picture(bytes);
    REQUIRE(picture);
    Runs out;
    REQUIRE(for_each_rle_run(bytes, *picture, 0, [&out](const RleRun& r) {
        out.emplace_back(r.row, r.skip_from, r.column, std::vector<std::uint8_t>(r.pixels.begin(), r.pixels.end()));
    }));
    return out;
}
Frame frame(const std::vector<std::uint8_t>& bytes) {
    const auto picture = parse_picture(bytes);
    REQUIRE(picture);
    auto out = decode_frame(bytes, *picture, 0);
    REQUIRE(out);
    return std::move(*out);
}

// The sentence for a picture that is refused.
std::string refused(const PictureSlot& slot, const RgbaImage& image) {
    const auto made = own_entry(slot, image);
    REQUIRE_FALSE(made);
    CHECK_FALSE(made.error().de.empty());
    return made.error().en;
}

}  // namespace

TEST_CASE("own picture: the author's picture, given back, is drawn run by run as before (#2945)",
          "[formats][own-picture]") {
    for (const std::uint8_t flags : {std::uint8_t{0}, kFlagTranslucent}) {
        const PictureSlot slot = slot_of(entry(flags));
        const auto image = picture_for_author(slot);
        REQUIRE(image);
        CHECK(image->width == 6);
        CHECK(image->height == 3);
        CHECK(image->rgba[3] == 0);  // nothing is drawn there
        const auto made = own_entry(slot, *image);
        REQUIRE(made);
        CHECK(runs(*made) == runs(slot.entry));
        CHECK(std::equal(slot.entry.begin(), slot.entry.begin() + 12, made->begin()));  // size and flags
    }
}

TEST_CASE("own picture: the palette part of the data stays (#2945)", "[formats][own-picture]") {
    const std::vector<std::uint8_t> bytes =
        test::make_picture(2, 1, {RleFrame(0).run(0, {3, 4}).done()}, 0, 0, 0,
                           test::PartSpec{.start = 3, .colours = {{1, 2, 3}, {4, 5, 6}}});
    const PictureSlot slot = slot_of(bytes);
    auto image = picture_for_author(slot);
    REQUIRE(image);
    put(*image, 0, 0, colour(slot.ways[0], 4));
    const auto made = own_entry(slot, *image);
    REQUIRE(made);
    const auto picture = parse_picture(*made);
    REQUIRE(picture);
    REQUIRE(picture->palette);
    CHECK(picture->palette->start == 3);
    CHECK(picture->palette->colours == std::vector<Vga6>{{1, 2, 3}, {4, 5, 6}});
    CHECK(frame(*made).pixels == std::vector<std::uint8_t>{4, 4});
}

TEST_CASE("own picture: every dot gets a number with its colour, clear ones none (#2945)", "[formats][own-picture]") {
    const PictureSlot slot = slot_of(entry());
    auto image = picture_for_author(slot);
    REQUIRE(image);
    put(*image, 0, 1, colour(slot.ways[0], 77));
    put(*image, 1, 0, {9, 9, 9, 0});  // clear, with a colour that an editor has left there
    const auto made = own_entry(slot, *image);
    REQUIRE(made);
    const Frame now = frame(*made);
    CHECK(now.pixels[6] == 77);
    CHECK(now.mask[6] == 1);
    CHECK(now.mask[1] == 0);
    CHECK(now.pixels[2] == 11);
    // Everything clear is a picture, too.
    std::ranges::fill(image->rgba, std::uint8_t{0});
    const auto nothing = own_entry(slot, *image);
    REQUIRE(nothing);
    CHECK(runs(*nothing).empty());
}

TEST_CASE("own picture: a colour that stands twice keeps its number, or takes one of the picture (#2945)",
          "[formats][own-picture]") {
    Vga6Palette twice = palette();
    twice[5] = twice[12] = twice[20] = twice[0];  // 12 and 20 are in the picture; 0 is not drawn at the map's edge
    const PictureSlot slot = slot_of(entry(), {twice});
    auto image = picture_for_author(slot);
    REQUIRE(image);
    put(*image, 5, 1, colour(twice, 5));
    const auto made = own_entry(slot, *image);
    REQUIRE(made);
    const Frame now = frame(*made);
    CHECK(now.pixels[3] == 12);
    CHECK(now.pixels[12] == 20);
    CHECK(now.pixels[13] == 0);  // as it was
    CHECK(now.pixels[11] == 12);
}

TEST_CASE("own picture: a wrong size or colour is refused with its place (#2945)", "[formats][own-picture]") {
    const PictureSlot slot = slot_of(entry());
    const auto good = picture_for_author(slot);
    REQUIRE(good);
    CHECK(refused(slot, {.width = 3, .height = 6, .rgba = good->rgba})
              .starts_with("the picture has 3 x 6 dots, the one it replaces has 6 x 3"));
    CHECK_FALSE(size_problem(slot, {6, 3}));
    CHECK(size_problem(slot, {6, 4}));
    RgbaImage image = *good;
    put(image, 4, 1, {1, 2, 3, 255});
    put(image, 5, 2, {1, 2, 3, 255});
    CHECK(refused(slot, image)
              .starts_with("dot 4,1 has the colour #010203, which is none of this picture's palette (2 "));
    image = *good;
    put(image, 2, 2, {0, 0, 0, 128});
    CHECK(refused(slot, image).starts_with("dot 2,2 is half clear"));
    // Less data than its size says: never read beyond them.
    image = *good;
    image.rgba.pop_back();
    CHECK_FALSE(own_entry(slot, image));
}

TEST_CASE("own picture: only a colour that is the same on every screen with the picture (#2945)",
          "[formats][own-picture]") {
    const PictureSlot one = slot_of(entry()), two = slot_of(entry(), {palette(), palette(true)});
    auto image = picture_for_author(two);
    REQUIRE(image);
    put(*image, 0, 1, colour(two.ways[0], 210));
    CHECK(own_entry(one, *image));
    CHECK(refused(two, *image).starts_with("dot 0,1 has the colour"));
    // One that the picture itself has is allowed: it changes there with the data's, too.
    put(*image, 0, 1, colour(two.ways[0], 0xF8));
    const auto made = own_entry(two, *image);
    REQUIRE(made);
    CHECK(frame(*made).pixels[6] == 0xF8);
    const auto numbers = free_numbers(two);
    CHECK(std::ranges::find(numbers, std::uint8_t{210}) == numbers.end());
    CHECK(numbers.front() == 10);  // those of the picture first, 0 last of all
    CHECK(std::ranges::find(numbers, std::uint8_t{0xF9}) != numbers.end());
}

TEST_CASE("own picture: translucent dots only as the picture of the data has them (#2945)", "[formats][own-picture]") {
    const PictureSlot slot = slot_of(entry(kFlagTranslucent));
    auto image = picture_for_author(slot);
    REQUIRE(image);
    const Pixel glass{image->rgba[4 * 14], image->rgba[4 * 14 + 1], image->rgba[4 * 14 + 2], image->rgba[4 * 14 + 3]};
    CHECK(glass[3] > 0);
    CHECK(glass[3] < 255);
    put(*image, 0, 1, glass);
    const auto made = own_entry(slot, *image);
    REQUIRE(made);
    const Frame now = frame(*made);
    CHECK(now.pixels[6] == 0xF8);
    CHECK(now.pixels[15] == 0xF9);  // it looks the same, but it was this one
    // The colour that stands at such a number in the palette is no colour here.
    put(*image, 0, 1, colour(slot.ways[0], 0xF8));
    CHECK(refused(slot, *image).starts_with("dot 0,1 has the colour"));
    CHECK(free_numbers(slot).back() == 0);
    CHECK(free_numbers(slot).size() == kBlendFirst);
}

TEST_CASE("own picture: a raw picture stays raw, and its 0 is never a colour (#2945)", "[formats][own-picture]") {
    const PictureSlot slot = slot_of(test::make_picture(3, 2, {{1, 0, 2, 3, 4, 0}}, 1));
    auto image = picture_for_author(slot);
    REQUIRE(image);
    const auto same = own_entry(slot, *image);
    REQUIRE(same);
    CHECK(*same == slot.entry);
    put(*image, 1, 0, colour(slot.ways[0], 0));
    CHECK(refused(slot, *image).starts_with("dot 1,0 has the colour"));  // a hole would appear there
}

TEST_CASE("own picture: random pictures come out as they were painted (#2945)", "[formats][own-picture]") {
    std::mt19937 dice(2945);
    const auto roll = [&dice](std::uint32_t n) { return static_cast<std::uint32_t>(dice() % n); };
    for (int round = 0; round < 200; ++round) {
        const std::uint16_t w = static_cast<std::uint16_t>(1 + roll(40)), h = static_cast<std::uint16_t>(1 + roll(12));
        const bool raw = roll(4) == 0;
        const PictureSlot slot =
            slot_of(raw ? test::make_picture(w, h, {std::vector<std::uint8_t>(std::size_t{w} * h, 9)}, 1)
                        : test::make_picture(w, h, {RleFrame(0).done()}));
        RgbaImage image{.width = w, .height = h, .rgba = std::vector<std::uint8_t>(std::size_t{4} * w * h, 0)};
        Frame want{.pixels = std::vector<std::uint8_t>(std::size_t{w} * h, 0),
                   .mask = std::vector<std::uint8_t>(std::size_t{w} * h, 0)};
        const std::uint32_t clear = roll(5);
        for (std::size_t i = 0; i < want.pixels.size(); ++i) {
            if (roll(4) >= clear) {
                want.pixels[i] = static_cast<std::uint8_t>(1 + roll(255));
                want.mask[i] = 1;
                put(image, i % w, i / w, colour(slot.ways[0], want.pixels[i]));
            }
        }
        const auto made = own_entry(slot, image);
        INFO("round " << round);
        REQUIRE(made);
        const Frame now = frame(*made);
        CHECK(now.pixels == want.pixels);
        CHECK(now.mask == want.mask);
    }
}
