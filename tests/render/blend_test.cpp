// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Blend tables (docs/re/formats/lbx-images.md "Translucent pixels") and the outlined shortage bitmap. Synthetic
// palettes.
#include "openmoo2/render/blend.hpp"

#include <catch2/catch_test_macros.hpp>

#include "../formats/gfx_builder.hpp"
#include "openmoo2/render/sprite.hpp"

using namespace openmoo2;
using test::make_picture;
using test::RleFrame;

namespace {

// Colour 0 black, 1 = (20, 20, 20), 2 = (40, 40, 40), 3 = (63, 0, 0), 4 = (0, 0, 63), the rest a dark grey ramp up
// to 15. From 192 on one bluish colour for every red: a red without a colour narrows the original's search window.
formats::Vga6Palette palette() {
    formats::Vga6Palette p{};
    for (std::size_t i = 0; i < p.size(); ++i) {
        p[i] = {static_cast<std::uint8_t>(i / 16), static_cast<std::uint8_t>(i / 16),
                static_cast<std::uint8_t>(i / 16)};
    }
    p[0] = {0, 0, 0};
    p[1] = {20, 20, 20};
    p[2] = {40, 40, 40};
    p[3] = {63, 0, 0};
    p[4] = {0, 0, 63};
    for (std::uint8_t red = 1; red < 63; ++red) {
        p[192U + red] = {red, 0, 63};
    }
    return p;
}

}  // namespace

TEST_CASE("blend: the closest colour never is colour 0 and prefers the smaller distance", "[render][blend]") {
    const formats::Vga6Palette p = palette();
    CHECK(render::closest_colour(p, 63, 0, 0) == 3);
    CHECK(render::closest_colour(p, 0, 0, 62) == 4);
    CHECK(render::closest_colour(p, 21, 21, 21) == 1);
    CHECK(render::closest_colour(p, 39, 40, 41) == 2);
    CHECK(render::closest_colour(p, 0, 0, 0) != 0);  // colour 0 is skipped
    // The window's ends are looked up in a list by red: without a colour of red 31 it ends before the 20s.
    formats::Vga6Palette gap = p;
    for (std::size_t i = 192; i < gap.size(); ++i) {
        gap[i] = {};
    }
    CHECK(render::closest_colour(gap, 21, 21, 21) != 1);
}

TEST_CASE("blend: class 0 is 50 % black, percent 0 keeps, 100 maps all to one colour, others mix per channel",
          "[render][blend]") {
    std::array<formats::BlendColour, formats::kFontBlendCount> colours{};
    colours[0] = {99, 63, 63, 63};  // ignored: class 0 is forced to 50 % black
    colours[1] = {0, 10, 10, 10};
    colours[2] = {100, 0, 0, 63};
    colours[3] = {50, 63, 0, 0};
    const render::BlendTable t = render::make_blend_table(palette(), colours);
    CHECK(t.apply(0, 2) == 1);  // (40 * 50 + 0) / 100 = 20 -> colour 1
    CHECK(t.apply(1, 2) == 2);
    CHECK(t.apply(1, 77) == 77);
    CHECK(t.apply(2, 2) == 4);
    CHECK(t.apply(2, 3) == 4);
    // class 3 over blue (0, 0, 63): (31, 0, 31), closest to colour 1 = (20, 20, 20) (squared distance 642)
    CHECK(t.apply(3, 4) == 1);
}

TEST_CASE("blend: colours outside 6 bits (a damaged font file or picture) count as the largest", "[render][blend]") {
    std::array<formats::BlendColour, formats::kFontBlendCount> colours{};
    colours[1] = {100, 0, 0, 255};
    colours[2] = {255, 200, 200, 200};
    CHECK(render::make_blend_table(palette(), colours).apply(1, 2) == 4);  // the brightest blue
    formats::Vga6Palette wrong = palette();
    wrong[5] = {200, 0, 0};
    CHECK(render::make_blend_table(wrong, {}).apply(0, 0) != 0);
    CHECK(render::closest_colour(palette(), 255, 0, 0) == 3);
    wrong[5] = {80, 60, 46};  // lightness 1 with a colour: the formula would divide by nothing
    std::array<int, render::kBlendClasses> percents{};
    CHECK(render::make_brighten_tables(wrong, percents, palette())[0][3] == 3);
}

TEST_CASE("sprite: a translucent picture replaces the pixel under it through the blend table", "[render][blend]") {
    std::array<formats::BlendColour, formats::kFontBlendCount> colours{};
    const render::BlendTable t = render::make_blend_table(palette(), colours);  // class 0: 50 % black
    const formats::Bytes entry =
        make_picture(3, 1, {RleFrame(0).run(0, {0xF0, 9, 0xF1}).done()}, formats::kFlagTranslucent);
    auto pic = formats::parse_picture(entry, "test");
    REQUIRE(pic);
    auto s = render::make_sprite(entry, *pic, 0, "test");
    REQUIRE(s);
    REQUIRE(s->translucent);
    render::Framebuffer8 fb({4, 1}, 2);
    render::draw_sprite(fb, *s, {0, 0}, nullptr, &t);
    CHECK(fb.at({0, 0}) == 1);  // blend class 0 over colour 2
    CHECK(fb.at({1, 0}) == 9);  // a plain colour
    CHECK(fb.at({2, 0}) == 2);  // class 1 is "keep" in this table
    CHECK(fb.at({3, 0}) == 2);
    render::Framebuffer8 plain({4, 1}, 2);
    render::draw_sprite(plain, *s, {0, 0}, nullptr);  // without a table the value is written as it is
    CHECK(plain.at({0, 0}) == 0xF0);
}

TEST_CASE("sprite: the outlined bitmap holds the picture at its offset with a one pixel outline", "[render][sprite]") {
    const formats::Bytes entry = make_picture(2, 1, {RleFrame(0).run(0, {5, 6}).done()});
    auto pic = formats::parse_picture(entry, "test");
    REQUIRE(pic);
    auto s = render::make_sprite(entry, *pic, 0, "test");
    REQUIRE(s);
    const render::Sprite o = render::make_outlined_sprite(*s, {1, 1}, {5, 4}, 0xED);
    REQUIRE(o.bytes.size() == 20);
    const auto at = [&](int x, int y) { return o.bytes[static_cast<std::size_t>(y * 5 + x)]; };
    CHECK(at(1, 1) == 5);
    CHECK(at(2, 1) == 6);
    CHECK(at(0, 1) == 0xED);  // left of the picture
    CHECK(at(3, 1) == 0xED);  // right of it
    CHECK(at(1, 0) == 0xED);  // above
    CHECK(at(2, 2) == 0xED);  // below
    CHECK(at(0, 0) == 0);     // corners stay blank
    CHECK(at(4, 3) == 0);
}

TEST_CASE("sprite: a resized picture keeps its holes and its kind", "[render][sprite]") {
    const formats::Bytes entry =
        make_picture(4, 2, {RleFrame(0).run(0, {5, 5, 6, 6}).done()}, formats::kFlagTranslucent);
    auto pic = formats::parse_picture(entry, "test");
    REQUIRE(pic);
    auto s = render::make_sprite(entry, *pic, 0, "test");
    REQUIRE(s);
    const render::Sprite half = render::make_resized_sprite(*s, 10, 20);
    CHECK(half.size == render::Size{2, 1});
    CHECK(half.translucent);
    const render::Sprite same = render::make_resized_sprite(*s, 15, 15);
    CHECK(same.bytes == std::vector<std::uint8_t>{5, 5, 6, 6, 0, 0, 0, 0});
    const render::Sprite twice = render::make_resized_sprite(*s, 2, 1);
    REQUIRE(twice.size == render::Size{8, 4});
    CHECK(std::vector<std::uint8_t>(twice.bytes.begin(), twice.bytes.begin() + 8) ==
          std::vector<std::uint8_t>{5, 5, 5, 5, 6, 6, 6, 6});
    CHECK(twice.bytes.back() == 0);
}

TEST_CASE("brighten tables: the lightness rises, the hue stays", "[render][blend]") {
    formats::Vga6Palette palette{};
    for (std::uint8_t v = 0; v < 64; ++v) {
        palette[v] = {v, v, v};
        palette[64U + v] = {v, 0, 0};
    }
    std::array<int, render::kBlendClasses> percents{};
    percents[1] = 50;
    percents[2] = 100;
    const render::BrightenTables tables = render::make_brighten_tables(palette, percents, palette);
    CHECK(tables[1][20] >= 29);  // a grey half as light again
    CHECK(tables[1][20] <= 30);
    CHECK(tables[2][20] >= 39);
    CHECK(tables[2][20] <= 40);
    CHECK(tables[1][64 + 20] > 64 + 27);  // a red stays red
    CHECK(tables[2][60] == 63);           // no lighter than white
    // The search list of another screen: there every grey is black, so the colour 200 is found.
    formats::Vga6Palette before = palette;
    std::fill_n(before.begin(), 64, formats::Vga6{});
    palette[200] = {34, 30, 30};
    before[200] = palette[200];
    const render::BrightenTables stale = render::make_brighten_tables(palette, percents, before);
    CHECK(stale[1][20] == 200);
    CHECK(stale[1][64 + 20] == tables[1][64 + 20]);
}
