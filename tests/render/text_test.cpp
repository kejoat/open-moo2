// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text drawing with a synthetic font (no game data): advance, colour slots, outline passes, clipping, string ends.
#include "openmoo2/render/text.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string_view>

#include "../formats/gfx_builder.hpp"

using namespace openmoo2;

namespace {

// Font 0 of the formats test font. Glyph A (width 3, height 2): slot 0 at (0,0), slot 1 at (2,0), slot 0 at (2,1).
// Glyph B (width 2): slot 2 at (0,0), slot 0 at (3,1) (past its width: the game does not clip glyphs). Spacing 1.
render::FontSet test_fonts() {
    auto file = formats::parse_font_file(test::make_font_entry(), "test");
    REQUIRE(file);
    auto set = render::make_font_set(*file, "test");
    REQUIRE(set);
    return *set;
}

render::TextStyle style() {
    render::TextStyle t;
    t.colours = {10, 11, 12, 13, 14, 15, 16, 17};
    return t;
}

}  // namespace

TEST_CASE("text: width is the sum of glyph widths and spacing, the spacing can be replaced", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::TextStyle t = style();
    CHECK(render::text_width(f, t, "A") == 4);
    CHECK(render::text_width(f, t, "AB") == 7);
    t.hspace = 0;
    CHECK(render::text_width(f, t, "AB") == 5);
    CHECK(render::text_width(f, t, "") == 0);
    // a NUL or code 21 ends the string; codes below 32 are skipped; glyphs of width 0 only add the spacing
    t.hspace = 1;
    CHECK(render::text_width(f, t, std::string_view("A\0B", 3)) == 4);
    CHECK(render::text_width(f, t,
                             std::string_view("A\x15"
                                              "B")) == 4);
    CHECK(render::text_width(f, t,
                             std::string_view("A\x05"
                                              "B")) == 7);
    CHECK(render::text_width(f, t, "Z") == 1);
}

TEST_CASE("text: glyph pixels take their colour slots and advance by width plus spacing", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::Framebuffer8 fb({20, 6}, 99);
    render::draw_text(fb, f, style(), {2, 1}, "AB", nullptr);
    CHECK(fb.at({2, 1}) == 10);  // A slot 0
    CHECK(fb.at({4, 1}) == 11);  // A slot 1
    CHECK(fb.at({4, 2}) == 10);
    CHECK(fb.at({3, 1}) == 99);  // transparent
    CHECK(fb.at({6, 1}) == 12);  // B at 2 + 4: slot 2
    CHECK(fb.at({9, 2}) == 10);  // past B's width
    CHECK(fb.at({10, 2}) == 99);
}

TEST_CASE("text: outline passes are drawn first in the outline colour, the text on top", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::TextStyle t = style();
    t.outline_style = 1;  // (+1,+1), (0,+1), (+1,0)
    t.outline_colour = 77;
    render::Framebuffer8 fb({10, 5}, 99);
    render::draw_text(fb, f, t, {1, 1}, "A", nullptr);
    CHECK(fb.at({1, 1}) == 10);  // the text's first pixel
    CHECK(fb.at({2, 1}) == 77);  // outline (+1,0) of the first pixel
    CHECK(fb.at({1, 2}) == 77);  // outline (0,+1)
    CHECK(fb.at({2, 2}) == 77);  // outline (+1,+1)
    CHECK(fb.at({3, 1}) == 11);  // a text pixel covers the outline
    CHECK(fb.at({0, 0}) == 99);
}

TEST_CASE("text: the clip rectangle cuts per pixel, the canvas bounds always apply", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::Framebuffer8 fb({8, 4}, 99);
    const render::ClipRect clip{1, 0, 3, 1};
    render::draw_text(fb, f, style(), {0, 0}, "A", &clip);
    CHECK(fb.at({0, 0}) == 99);  // left of the clip
    CHECK(fb.at({2, 0}) == 11);
    CHECK(fb.at({2, 1}) == 10);
    render::draw_text(fb, f, style(), {-2, -1}, "A", nullptr);  // partly outside the canvas: no crash
    render::draw_text(fb, f, style(), {7, 3}, "AB", nullptr);
    CHECK(fb.at({0, 0}) == 10);  // slot 0 pixel (2,1) of the shifted copy
}

// #92: star names at the map border skip the spacing of zero-width glyphs; the width function still counts it.
TEST_CASE("text: zero-width glyphs can advance by nothing", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::TextStyle t = style();
    render::Framebuffer8 normal({20, 6}, 99);
    render::draw_text(normal, f, t, {2, 1}, "AZB", nullptr);
    CHECK(normal.at({7, 1}) == 12);  // B after A (4) and Z (0 + 1)
    t.zero_width_no_advance = true;
    render::Framebuffer8 skipped({20, 6}, 99);
    render::draw_text(skipped, f, t, {2, 1}, "AZB", nullptr);
    CHECK(skipped.at({6, 1}) == 12);
    CHECK(render::text_width(f, t, "AZB") == render::text_width(f, style(), "AZB"));
}
