// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The paragraph printer with a synthetic font set (no game data): line breaks, colour and alignment codes, the squeeze
// and the vertical measure.
#include "openmoo2/render/paragraph.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

// Fonts 0, 1, 2 (heights 6, 9, 12; spacing 1, 1, 2; vertical spacing 1, 2, 1): letters A..Z advance 4, the space 3.
// A glyph is one pixel at (0,0) of slot 0.
render::FontSet test_fonts() {
    render::FontSet set;
    const std::int32_t heights[] = {6, 9, 12, 13, 15, 23};
    const std::int32_t hspace[] = {1, 1, 2, 2, 2, 3};
    const std::int32_t vspace[] = {1, 2, 1, 2, 2, 3};
    for (std::size_t f = 0; f < formats::kFontCount; ++f) {
        render::FontFace& face = set.faces[f];
        face.height = heights[f];
        face.hspace = hspace[f];
        face.vspace = vspace[f];
        for (int c = 'A'; c <= 'Z'; ++c) {
            face.advance[static_cast<std::size_t>(c)] = 4;
            face.glyphs[static_cast<std::size_t>(c)].push_back({0, 0, 0});
        }
        face.advance[' '] = 3;
    }
    return set;
}

// A paragraph style with made-up colours, and the laid out lines as text.
render::ParagraphStyle style(std::size_t font = 2) {
    render::ParagraphStyle s;
    s.font = font;
    s.colours = {std::array<std::uint8_t, 8>{10, 11, 12, 13, 14, 15, 16, 17}, std::array<std::uint8_t, 8>{20, 21},
                 std::array<std::uint8_t, 8>{30, 31}};
    s.outline_style = 0;
    return s;
}

std::vector<std::string> texts_of(const render::ParagraphLayout& l) {
    std::vector<std::string> out;
    for (const auto& line : l.lines) {
        std::string t;
        for (const auto& run : line.runs) {
            t += run.text;
        }
        out.push_back(t);
    }
    return out;
}

}  // namespace

TEST_CASE("paragraph: lines break at spaces and a long word is carried whole", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    // advance 4 + spacing 2 = 6 per letter, the space 3 + 2 = 5; a glyph fits when pen + 4 <= width
    const auto l = render::layout_paragraph(f, style(), "AAAA BBBB CCCC", 40);
    CHECK(texts_of(l) == std::vector<std::string>{"AAAA", "BBBB", "CCCC"});
    CHECK(texts_of(render::layout_paragraph(f, style(), "AA BB", 40)) == std::vector<std::string>{"AA BB"});
    // a single word wider than the line is split where it stops fitting
    CHECK(texts_of(render::layout_paragraph(f, style(), "AAAAAAAA", 40)) == std::vector<std::string>{"AAAAAAA", "A"});
}

TEST_CASE("paragraph: newlines end lines, a trailing newline adds no line", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    CHECK(texts_of(render::layout_paragraph(f, style(), "AB\nCD", 100)) == std::vector<std::string>{"AB", "CD"});
    CHECK(texts_of(render::layout_paragraph(f, style(), "AB\n", 100)) == std::vector<std::string>{"AB"});
    CHECK(render::layout_paragraph(f, style(), "", 100).lines.size() == 1);
}

TEST_CASE("paragraph: code 27 + digit switches the colour set, code 26 + 1 aligns right", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    const auto l = render::layout_paragraph(f, style(),
                                            "AB\x1b"
                                            "1CD\x1b"
                                            "2EF",
                                            200);
    REQUIRE(l.lines.size() == 1);
    REQUIRE(l.lines[0].runs.size() == 3);
    CHECK(l.lines[0].runs[0].text == "AB");
    CHECK(l.lines[0].runs[0].colour_set == 0);
    CHECK(l.lines[0].runs[1].colour_set == 1);
    CHECK(l.lines[0].runs[2].colour_set == 2);

    const auto r = render::layout_paragraph(f, style(),
                                            "AB\x1a"
                                            "1CD",
                                            100);
    REQUIRE(r.lines[0].runs.size() == 2);
    CHECK_FALSE(r.lines[0].runs[0].right);
    CHECK(r.lines[0].runs[1].right);
    // "CD" is 2 * 6 = 12 wide with its trailing spacing; it ends one pixel past the box: x = 100 + 1 - (12 - 2)
    CHECK(r.lines[0].runs[1].x == 91);
}

TEST_CASE("paragraph: the height is the line feeds plus the last glyph height", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    const auto one = render::layout_paragraph(f, style(2), "A", 100);
    CHECK(one.pitch == 13);
    CHECK(one.height() == 12);
    const auto two = render::layout_paragraph(f, style(1), "A\nB", 100);
    CHECK(two.pitch == 11);
    CHECK(two.height() == 20);
}

TEST_CASE("paragraph: the squeeze takes a smaller font without the outline while the box is too low",
          "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    render::ParagraphStyle s = style(2);
    s.outline_style = 1;
    // two lines of font 2 are 25 high: too much for 22; font 1 needs 20
    const auto fit = render::squeeze_paragraph(f, s, "A\nB", 100, 22);
    CHECK(fit.style.font == 1);
    CHECK(fit.style.outline_style == 0);
    CHECK(fit.lines.size() == 2);
    // one line fits as it is: nothing changes
    const auto keep = render::squeeze_paragraph(f, s, "A", 100, 22);
    CHECK(keep.style.font == 2);
    CHECK(keep.style.outline_style == 1);
    // a text that cannot fit in the smallest font stays there
    CHECK(render::squeeze_paragraph(f, s, "A\nB\nC\nD\nE\nF", 100, 5).style.font == 0);
}

TEST_CASE("paragraph: the squeeze narrows the blanks before it takes a smaller font", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    // The last letter of "A A A" ends at 26, with blanks of 2 pixels at 24.
    const auto fit = render::squeeze_paragraph(f, style(2), "A A A", 25, 12, true);
    CHECK(fit.lines.size() == 1);
    CHECK(fit.style.font == 2);
    CHECK(fit.style.space_width == 2);
    CHECK_FALSE(render::squeeze_paragraph(f, style(2), "A A A", 28, 12, true).style.space_width);
}

TEST_CASE("paragraph: drawing puts each run in the colour of its set at the line's place", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    render::Framebuffer8 fb({200, 40}, 99);
    const auto l = render::layout_paragraph(f, style(2),
                                            "A\x1b"
                                            "1B\nC",
                                            100);
    render::draw_paragraph(fb, f, l, {5, 3}, nullptr);
    CHECK(fb.at({5, 3}) == 10);   // A, set 0, slot 0
    CHECK(fb.at({11, 3}) == 20);  // B after A's 6 pixels, set 1
    CHECK(fb.at({5, 16}) == 20);  // C on the next line: 13 lower; the colour set stays
    CHECK(fb.at({6, 3}) == 99);
}

TEST_CASE("paragraph: a right-aligned run ends at the box edge", "[render][paragraph]") {
    const render::FontSet f = test_fonts();
    render::Framebuffer8 fb({200, 20}, 99);
    const auto l = render::layout_paragraph(f, style(2),
                                            "A\x1a"
                                            "1B",
                                            50);
    render::draw_paragraph(fb, f, l, {10, 0}, nullptr);
    CHECK(fb.at({10, 0}) == 10);
    // B: 4 wide + spacing 2 = 6; ends one pixel past the box: x = 10 + 50 + 1 - (6 - 2) = 57
    CHECK(fb.at({57, 0}) == 10);
}

TEST_CASE("paragraph: a soft hyphen shows only where the word breaks", "[render][paragraph]") {
    const auto fonts = test_fonts();
    const std::string text =
        "ABC\x08"
        "DEF";
    CHECK(texts_of(render::layout_paragraph(fonts, style(), text, 100)) == std::vector<std::string>{"ABCDEF"});
    CHECK(texts_of(render::layout_paragraph(fonts, style(), text, 20)) == std::vector<std::string>{"ABC-", "DEF"});
    CHECK(render::layout_paragraph(fonts, style(), text, 20).lines[0].hyphenated);
    CHECK_FALSE(render::layout_paragraph(fonts, style(), text, 20).lines[1].hyphenated);
    // Nothing after the soft hyphen fits: the hyphen stands behind its own width.
    render::FontSet wide = fonts;
    wide.faces[2].advance['-'] = 2;
    const auto shifted = render::layout_paragraph(wide, style(), text, 21).lines[0];
    REQUIRE(shifted.runs.size() == 2);
    CHECK(shifted.runs[1].x == 18 + 2);
    // The notice boxes print in the width of the widest line: there D no longer fits behind the soft hyphen.
    CHECK(render::layout_paragraph(wide, style(), text, 22).lines[0].runs.size() == 1);
    CHECK(render::fitted_paragraph(wide, style(), text, 22).lines[0].runs.size() == 2);
    CHECK(render::fitted_paragraph(wide, style(), "ABC DEF", 22).lines ==
          render::layout_paragraph(wide, style(), "ABC DEF", 22).lines);
    // A later blank is the better place.
    CHECK(texts_of(render::layout_paragraph(fonts, style(),
                                            "A\x08"
                                            "B CDEF",
                                            24)) == std::vector<std::string>{"AB", "CDEF"});
}

// #2859: German writes a blank before the sign.
TEST_CASE("paragraph: a percent sign takes its number along where that is asked for", "[render][paragraph]") {
    using Lines = std::vector<std::string>;
    auto fonts = test_fonts();
    fonts.faces[2].advance['%'] = 4;
    const auto lines = [&fonts](std::string_view text, std::int32_t width, bool whole) {
        render::ParagraphStyle s = style();
        s.whole_percent = whole;
        return texts_of(render::layout_paragraph(fonts, s, text, width));
    };
    // The sign has no room; at 31 pixels not even the blank before it.
    CHECK(lines("AB CD % E", 34, false) == Lines{"AB CD", "% E"});  // as the original breaks it
    CHECK(lines("AB CD % E", 34, true) == Lines{"AB", "CD % E"});
    CHECK(lines("AB CD % E", 31, false) == Lines{"AB CD", "% E"});
    CHECK(lines("AB CD % E", 31, true) == Lines{"AB", "CD %", "E"});
    CHECK(lines("AB CD\x1b\x31 % E", 34, true) == Lines{"AB", "CD % E"});  // a colour between them
    // Where it fits nothing changes, and another sign is none of it.
    CHECK(lines("AB CD % E", 50, true) == lines("AB CD % E", 50, false));
    CHECK(lines("AB CD X E", 34, true) == lines("AB CD X E", 34, false));
    CHECK(lines("AB CD %7 E", 34, true) == lines("AB CD %7 E", 34, false));  // it belongs to what follows
    // No other place in the line: then it ends before the sign all the same.
    CHECK(lines("CD % E", 17, true) == Lines{"CD", "% E"});
    CHECK(lines("CD % E", 14, true) == Lines{"CD", "%", "E"});
}

TEST_CASE("paragraph: a tab goes to the next stop right of the pen", "[render][paragraph]") {
    const auto fonts = test_fonts();
    render::ParagraphStyle st = style();
    st.tabs = {20, 60};
    render::Framebuffer8 fb({100, 40});
    render::draw_paragraph(fb, fonts, render::layout_paragraph(fonts, st, "\tA\tB\n\tC", 100), {0, 0}, nullptr);
    const auto columns = [&fb](std::int32_t from, std::int32_t to) {
        std::vector<std::int32_t> out;
        for (std::int32_t x = 0; x < 100; ++x) {
            for (std::int32_t y = from; y < to; ++y) {
                if (fb.at({x, y}) != 0) {
                    out.push_back(x);
                    break;
                }
            }
        }
        return out;
    };
    CHECK(columns(0, 12) == std::vector<std::int32_t>{20, 60});
    CHECK(columns(12, 40) == std::vector<std::int32_t>{20});
}
