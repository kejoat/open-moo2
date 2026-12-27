// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The printf-style formatting of the game's text tables.
#include "openmoo2/core/game_format.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("game format: %s and %d take their arguments in order", "[core][text]") {
    const std::array<FormatArg, 3> args{std::string_view{"Sol I"}, 5, std::string_view{"x"}};
    CHECK(format_game_text("%s has %d pop (%s)", args) == "Sol I has 5 pop (x)");
    CHECK(format_game_text("plain", {}) == "plain");
    CHECK(format_game_text("100%% sure", {}) == "100% sure");
}

TEST_CASE("game format: another word order takes the values that fit (#1589)", "[core][text][language]") {
    const std::array<FormatArg, 3> trip{7, std::string_view{"Somebody"}, std::string_view{"Somewhere"}};
    CHECK(format_game_text("%d turns for %s to %s", trip) == "7 turns for Somebody to Somewhere");
    CHECK(format_game_text("%s: %d turns to %s", trip) == "Somebody: 7 turns to Somewhere");
    CHECK(format_game_text("%s%d hits", std::array<FormatArg, 1>{4}) == "4 hits");
    CHECK(game_format_places("%s: %+03d%% %d of %s", 's') == 2);
    CHECK(game_format_places("%s: %+03d%% %d of %s", 'd') == 2);
    CHECK(game_format_places("tail%", 's') == 0);
}

TEST_CASE("game format: sign and zero padding", "[core][text]") {
    const std::array<FormatArg, 2> args{12, -3};
    CHECK(format_game_text("%+d %+d", args) == "+12 -3");
    const std::array<FormatArg, 1> one{73};
    CHECK(format_game_text("Pop %d,%03d k", std::array<FormatArg, 2>{8, 73}) == "Pop 8,073 k");
    CHECK(format_game_text("%+d", std::array<FormatArg, 1>{0}) == "+0");
    CHECK(format_game_text("%03d", one) == "073");
    CHECK(format_game_text("%03d", std::array<FormatArg, 1>{-5}) == "-05");
}

TEST_CASE("game format: missing or mismatched arguments print nothing, unknown conversions stay", "[core][text]") {
    CHECK(format_game_text("a%sb", {}) == "ab");
    CHECK(format_game_text("a%db", std::array<FormatArg, 1>{std::string_view{"s"}}) == "ab");
    CHECK(format_game_text("a%sb", std::array<FormatArg, 1>{7}) == "ab");
    CHECK(format_game_text("a%xb", {}) == "a%xb");
    CHECK(format_game_text("tail%", {}) == "tail");
}

TEST_CASE("game format: control codes pass through unchanged", "[core][text]") {
    const std::array<FormatArg, 2> args{std::string_view{"\x1b"
                                                         "1"},
                                        4};
    CHECK(format_game_text("%s-%d", args) ==
          "\x1b"
          "1-4");
}
