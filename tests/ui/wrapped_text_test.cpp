// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The text printer of the item descriptions and boxes: where its lines break and what a double blank does.
#include "openmoo2/ui/wrapped_text.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("wrapped text: a double blank is a gap of its own, but not at the end of a line", "[ui][text]") {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 7;
        face.hspace = 1;
        face.advance.fill(4);  // a letter takes 5 pixels with its gap, a blank 4
    }
    render::TextStyle style;
    style.font = 3;
    const auto inside = ui::wrap_text(fonts, style, "aa  bb cc", 40);
    REQUIRE(inside.size() == 2);
    CHECK(inside[0].words == std::vector<std::string>{"aa", "", "bb"});
    CHECK(inside[0].width == 10 + 4 + 4 + 10);
    CHECK(!inside[0].last);
    CHECK(inside[1].words == std::vector<std::string>{"cc"});
    CHECK(inside[1].last);

    const auto at_end = ui::wrap_text(fonts, style, "aa  bb", 18);
    REQUIRE(at_end.size() == 2);
    CHECK(at_end[0].words == std::vector<std::string>{"aa"});
    CHECK(at_end[0].width == 10);
    CHECK(at_end[1].words == std::vector<std::string>{"bb"});
    CHECK(ui::wrap_text(fonts, style, "  ", 18).empty());
}

TEST_CASE("wrapped text: a word breaks at a soft hyphen with a hyphen, and has no hyphen when it does not break",
          "[ui][text]") {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 7;
        face.hspace = 1;
        face.advance.fill(4);  // a letter takes 5 pixels with its gap, a blank 4
    }
    render::TextStyle style;
    style.font = 3;
    // "ab cd\x08ef\x08gh": the width 28 holds "ab cd-" (10 + 4 + 15 = 29, less the gap 1) but not "ab cdef-".
    const auto broken = ui::wrap_text(fonts, style,
                                      "ab cd\x08"
                                      "ef\x08gh",
                                      28);
    REQUIRE(broken.size() == 2);
    CHECK(broken[0].words == std::vector<std::string>{"ab", "cd-"});
    CHECK(!broken[0].last);
    CHECK(broken[1].words == std::vector<std::string>{"efgh"});
    CHECK(broken[1].last);
    // Nothing breaks when the word fits: the code has no width and no glyph.
    const auto whole = ui::wrap_text(fonts, style,
                                     "ab cd\x08"
                                     "ef",
                                     60);
    REQUIRE(whole.size() == 1);
    CHECK(whole[0].words == std::vector<std::string>{"ab", "cdef"});
    // No start of the word fits with a hyphen: the whole word moves down.
    const auto moved = ui::wrap_text(fonts, style, "abcd ef\x08gh", 22);
    REQUIRE(moved.size() == 2);
    CHECK(moved[1].words == std::vector<std::string>{"efgh"});
}
