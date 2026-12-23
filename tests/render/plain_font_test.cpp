// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the program's own small font (render/plain_font.hpp, #292): widths, drawing, clipping, the German letters,
// the cutting of long paths and the wrapping of text.
#include "openmoo2/render/plain_font.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

namespace render = openmoo2::render;

namespace {

// Number of set pixels in a rectangle.
std::int32_t lit(const render::Framebuffer8& fb, render::Rect r) {
    std::int32_t n = 0;
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            n += fb.at({x, y}) != 0 ? 1 : 0;
        }
    }
    return n;
}

}  // namespace

TEST_CASE("plain font: widths count letters, not bytes", "[render][plain-font]") {
    CHECK(render::plain_text_width("", 1) == 0);
    CHECK(render::plain_text_width("A", 1) == 5);
    CHECK(render::plain_text_width("AB", 1) == 11);
    CHECK(render::plain_text_width("AB", 2) == 22);
    CHECK(render::plain_text_width("Zur\xC3\xBC"
                                   "ck",
                                   1) == 6 * 6 - 1);          // six letters, the u-umlaut is two bytes
    CHECK(render::plain_text_width("\xE2\x80\xA6", 1) == 5);  // any other character is one '?'
}

TEST_CASE("plain font: draws letters, clips, and knows every printable character", "[render][plain-font]") {
    render::Framebuffer8 fb({40, 24});
    CHECK(render::draw_plain_text(fb, {2, 2}, "I", 1, 7) == 5);
    CHECK(lit(fb, {0, 0, 40, 24}) > 8);
    CHECK(fb.at({4, 3}) == 7);  // the stem of the capital I stands in the middle column, below the accent row
    CHECK(fb.at({4, 2}) == 0);  // the accent row is empty for a plain capital
    // The clip cuts per pixel.
    render::Framebuffer8 cut({40, 24});
    const render::Rect clip{0, 0, 4, 24};
    (void)render::draw_plain_text(cut, {2, 2}, "I", 1, 7, &clip);
    CHECK(lit(cut, {4, 0, 36, 24}) == 0);
    // Outside the framebuffer nothing breaks.
    (void)render::draw_plain_text(fb, {-30, 30}, "text", 3, 1);
    (void)render::draw_plain_text(fb, {35, 20}, "text", 3, 1);
    // Every ASCII character from '!' to '~' leaves a mark and no two letters look the same.
    std::vector<std::vector<std::uint8_t>> seen;
    for (char ch = '!'; ch <= '~'; ++ch) {
        render::Framebuffer8 one({8, 12});
        (void)render::draw_plain_text(one, {0, 0}, std::string(1, ch), 1, 1);
        CHECK(lit(one, {0, 0, 8, 12}) > 0);
        const auto px = std::vector<std::uint8_t>(one.pixels().begin(), one.pixels().end());
        CHECK(std::ranges::find(seen, px) == seen.end());
        seen.push_back(px);
    }
}

TEST_CASE("plain font: the German letters have dots above them", "[render][plain-font]") {
    const char* with_dots[] = {"\xC3\x84", "\xC3\x96", "\xC3\x9C", "\xC3\xA4", "\xC3\xB6", "\xC3\xBC"};
    const char* plain[] = {"A", "O", "U", "a", "o", "u"};
    for (std::size_t i = 0; i < 6; ++i) {
        render::Framebuffer8 a({8, 12});
        render::Framebuffer8 b({8, 12});
        (void)render::draw_plain_text(a, {0, 0}, with_dots[i], 1, 1);
        (void)render::draw_plain_text(b, {0, 0}, plain[i], 1, 1);
        if (i < 3) {  // capitals: the dots stand in the accent row above the letter
            CHECK(lit(a, {0, 0, 8, 1}) == 2);
            CHECK(lit(b, {0, 0, 8, 1}) == 0);
            CHECK(lit(a, {0, 1, 8, 9}) == lit(b, {0, 1, 8, 9}));
        } else {  // small letters: the dots stand above the x-height
            CHECK(lit(a, {0, 0, 8, 3}) == 2);
            CHECK(lit(b, {0, 0, 8, 3}) == 0);
            CHECK(lit(a, {0, 3, 8, 7}) == lit(b, {0, 3, 8, 7}));
        }
    }
    // The tails of g, j, p, q and y reach below the line (rows 8 and 9); the other small letters do not.
    for (const char tailed : {'g', 'j', 'p', 'q', 'y'}) {
        render::Framebuffer8 t({8, 12});
        (void)render::draw_plain_text(t, {0, 0}, std::string(1, tailed), 1, 1);
        CHECK(lit(t, {0, 8, 8, 2}) > 0);
    }
    for (const char flat : {'a', 'e', 'n', 'o', 'x', 'A', 'M'}) {
        render::Framebuffer8 t({8, 12});
        (void)render::draw_plain_text(t, {0, 0}, std::string(1, flat), 1, 1);
        CHECK(lit(t, {0, 8, 8, 2}) == 0);
    }
    render::Framebuffer8 sharp({8, 12});
    (void)render::draw_plain_text(sharp, {0, 0}, "\xC3\x9F", 1, 1);
    CHECK(lit(sharp, {0, 0, 8, 12}) > 10);
    // A broken sequence and an unknown character are drawn as a question mark, not skipped.
    render::Framebuffer8 q({8, 12});
    render::Framebuffer8 broken({8, 12});
    (void)render::draw_plain_text(q, {0, 0}, "?", 1, 1);
    (void)render::draw_plain_text(broken, {0, 0}, "\xC3", 1, 1);
    CHECK(std::ranges::equal(q.pixels(), broken.pixels()));
}

TEST_CASE("plain font: long paths are cut in the middle", "[render][plain-font]") {
    const std::string path = "C:\\Users\\Somebody\\Games\\Library\\Some Game Folder\\Deep\\Deeper";
    CHECK(render::plain_ellipsis_middle("short", 300, 1) == "short");
    const std::string cut = render::plain_ellipsis_middle(path, 200, 1);
    CHECK(render::plain_text_width(cut, 1) <= 200);
    CHECK(cut.find("...") != std::string::npos);
    CHECK(cut.starts_with("C:\\Users"));
    CHECK(cut.ends_with("Deeper"));
    const std::string umlauts = render::plain_ellipsis_middle(
        "\xC3\x84\xC3\x96\xC3\x9C-ordner-mit-langem-namen-\xC3\xA4\xC3\xB6\xC3\xBC", 100, 1);
    CHECK(render::plain_text_width(umlauts, 1) <= 100);
    CHECK(umlauts.starts_with("\xC3\x84"));                                              // no letter is cut in half
    CHECK(render::plain_text_width(render::plain_ellipsis_middle(path, 1, 1), 1) < 60);  // a tiny width does not crash
}

TEST_CASE("plain font: text wraps at blanks, keeps paragraphs and cuts a word that is longer than a line",
          "[render][plain-font]") {
    const auto lines = render::plain_wrap("one two three four", 6 * 9, 1);  // nine letters per line
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "one two");
    CHECK(lines[1] == "three");
    CHECK(lines[2] == "four");
    const auto paragraphs = render::plain_wrap("a\n\nb", 100, 1);
    REQUIRE(paragraphs.size() == 3);
    CHECK(paragraphs[1].empty());
    const auto longword = render::plain_wrap("abcdefghijklmnopqrstuvwxyz", 6 * 10, 1);
    REQUIRE(longword.size() == 3);
    CHECK(longword[0] == "abcdefghij");
    CHECK(longword[2] == "uvwxyz");
    CHECK(render::plain_wrap("", 100, 1).size() == 1);
    for (const std::string& l : render::plain_wrap("Zur\xC3\xBC"
                                                   "ck zu den Dateien und Ordnern des Spiels, bitte",
                                                   6 * 12, 1)) {
        CHECK(render::plain_text_width(l, 1) <= 6 * 12);
    }
}
