// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The filling of the placeholder codes of an event story (issue #225), with invented texts.
#include "openmoo2/app/turn_reports.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2::app;

namespace {
StoryValues values() {
    StoryValues v;
    v.viewer_word = "yours";
    v.third_word = " the ";
    v.subject_race = "Zorp";
    v.second_race = "Quux";
    v.colony = "Home 3";
    v.star = "Home";
    v.count1 = 777;
    v.count2 = 1;
    return v;
}
}  // namespace

TEST_CASE("story: the human's own empire is yours, another is named with 'the'", "[app][reports]") {
    StoryValues v = values();
    v.subject_is_viewer = true;
    CHECK(expand_story("\x8F\x90 gets \x81 coins", v) == "yours gets 777 coins");
    v.subject_is_viewer = false;
    CHECK(expand_story("\x8F\x90 gets \x81 coins", v) == "The Zorp gets 777 coins");
    CHECK(expand_story("got \x8F\x90 gift", v) == "got the Zorp gift");
}

TEST_CASE("story: plural endings follow the numbers, names fill their codes", "[app][reports]") {
    StoryValues v = values();
    CHECK(expand_story("\x81 ship\x83, \x82 ship\x84 at \x8B (\x80)", v) == "777 ships, 1 ship at Home (Home 3)");
    CHECK(expand_story("plain text", v) == "plain text");
}

TEST_CASE("story: the second empire", "[app][reports]") {
    StoryValues v = values();
    v.second_is_viewer = true;
    CHECK(expand_story("\x91\x92 is angry", v) == "yours is angry");
    v.second_is_viewer = false;
    CHECK(expand_story("\x91\x92 is angry", v) == "The Quux is angry");
}
