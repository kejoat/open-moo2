// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The filling of the placeholder codes of an event story (issue #225), with invented texts: the code sets are the
// ones the original's stories use per kind and variant (docs/re/turn-reports.md section 2).
#include "openmoo2/app/turn_reports.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/economy.hpp"

using namespace openmoo2::app;

namespace {
// Made-up words for the placeholders of a story.
StoryValues values() {
    StoryValues v;
    v.viewer_word = "yours";
    v.third_word = " the ";
    v.subject_race = "Zorp";
    v.second_race = "Quux";
    v.colony = "Home 3";
    v.star = "Home";
    v.field = "Field";
    v.leader_record = "Ann";
    v.richness = "rich";
    v.tech1 = "TechA";
    v.tech2 = "TechB";
    v.n1 = 777;
    v.n2 = 1;
    return v;
}
// Expands a story and checks that every placeholder was known.
std::string run(std::string_view text, const StoryValues& v) {
    const ExpandedStory e = expand_story(text, v);
    CHECK(e.missing_code == 0);
    return e.text;
}
}  // namespace

TEST_CASE("story: the human's own empire is yours, another is named with 'the'", "[app][reports]") {
    StoryValues v = values();
    v.subject_is_viewer = true;
    CHECK(run("\x8F\x90 gets \x81 coins", v) == "Yours gets 777 coins");
    CHECK(run("got \x8F\x90 gift", v) == "got yours gift");
    v.subject_is_viewer = false;
    CHECK(run("\x8F\x90 gets \x81 coins", v) == " The Zorp gets 777 coins");
    CHECK(run("got \x8F\x90 gift", v) == "got  the Zorp gift");
}

TEST_CASE("story: plural endings follow the numbers and exist in English only", "[app][reports]") {
    StoryValues v = values();
    CHECK(run("\x81 ship\x83, \x82 ship\x84 at \x8B (\x80)", v) == "777 ships, 1 ship at Home (Home 3)");
    v.n1 = 0;
    CHECK(run("\x81 ship\x83", v) == "0 ships");
    v.n1 = -3;
    CHECK(run("\x81 ship\x83", v) == "-3 ship");
    v.n1 = 5;
    v.english = false;
    CHECK(run("\x81 ship\x83", v) == "5 ship");
    CHECK(run("plain text", v) == "plain text");
}

TEST_CASE("story: the second empire", "[app][reports]") {
    StoryValues v = values();
    v.second_is_viewer = true;
    CHECK(run("\x91\x92 is angry", v) == "Yours is angry");
    v.second_is_viewer = false;
    CHECK(run("\x91\x92 is angry", v) == " The Quux is angry");
}

TEST_CASE("story: field, leader, technologies and richness words fill their codes", "[app][reports]") {
    StoryValues v = values();
    v.leader_of_empire = "Boss";
    v.field_n1 = "Other";
    CHECK(run("\x86/\x87/\x88/\x89/\x8A/\x8C/\x8D/\x8E/\x85", v) == "Field/Other/Boss/Ann/Quux/rich/TechA/TechB/Zorp");
}

TEST_CASE("story: a code without a value hides the story", "[app][reports]") {
    StoryValues v = values();
    v.tech2.reset();
    CHECK(expand_story("one \x8D and \x8E", v).missing_code == 0x8E);
    v = values();
    v.n2.reset();
    CHECK(expand_story("\x82 percent", v).missing_code == 0x82);
    v = values();
    v.subject_race.reset();
    CHECK(expand_story("\x8F\x90", v).missing_code == 0x90);
    v.subject_is_viewer = true;
    CHECK(expand_story("\x8F\x90", v).missing_code == 0);  // the human needs no race name
}

// The code set of every kind and variant that has placeholders: all are filled by the values the kind sets.
TEST_CASE("story: every kind's code set is filled", "[app][reports]") {
    const StoryValues v = values();
    const char* const sets[] = {
        "\x8F\x90\x8D",
        "\x8F\x90\x8D\x8E",
        "\x8F\x90\x80",
        "\x80\x81\x83\x8F\x90",
        "\x82\x80\x81\x83\x8F\x90",
        "\x80\x8F\x90",
        "\x90\x80",
        "\x8F\x90\x86\x81\x83",
        "\x91\x92\x8F\x90",
        "\x8F\x90\x91\x92",
        "\x81\x8F\x90",
        "\x80\x81\x8F\x90\x82\x84",
        "\x80\x81\x83\x8F\x90",
        "\x85",
        "\x85\x89",
        "\x8B\x8F\x90",
        "\x80\x8F\x90",
        "\x90\x8B\x8C",
        "\x8F\x90\x8B\x8C",
        "\x8B",
        "\x8B\x81\x8F\x90",
        "\x80\x90",
        "\x80\x8F\x90\x81\x83",
        "\x8F\x90\x80",
        "\x90\x86",
        "\x8F\x90",
        "\x90",
        "\x8F\x90\x8B",
        "\x8B\x90",
        "\x8B\x81\x83",
        "\x81\x83\x8B\x82\x84",
        "\x81\x83\x8F\x90\x8B",
        "\x8F\x90\x85",
        "\x8F\x90\x81",
    };
    for (const char* set : sets) {
        CAPTURE(set);
        CHECK(!run(set, v).empty());
    }
}

namespace {
// Invented names for the numbers a story can name.
StoryNames names() {
    StoryNames n;
    n.race = [](int e) -> std::optional<std::string> {
        return e >= 0 && e < 6 ? std::optional<std::string>{"Race" + std::to_string(e)} : std::nullopt;
    };
    n.leader_of_empire = [](int e) -> std::optional<std::string> { return "Boss" + std::to_string(e); };
    n.colony = [](int c) -> std::optional<std::string> { return "Colony" + std::to_string(c); };
    n.star = [](int s) -> std::optional<std::string> { return "Star" + std::to_string(s); };
    n.leader_record = [](int r) -> std::optional<std::string> { return "Leader" + std::to_string(r); };
    n.field = [](int f) -> std::optional<std::string> { return "Field" + std::to_string(f); };
    n.tech = [](int t) -> std::optional<std::string> { return "Tech" + std::to_string(t); };
    n.richness = [](int r) -> std::optional<std::string> {
        return r >= 0 && r < 5 ? std::optional<std::string>{"Rich" + std::to_string(r)} : std::nullopt;
    };
    return n;
}

// A made-up planet table.
const openmoo2::sim::RecordTable& planets() {
    static const openmoo2::sim::RecordTable t = [] {
        openmoo2::sim::RecordTable r{openmoo2::sim::kPlanetRecord, openmoo2::sim::kPlanetSlotCount};
        r.w16(3, 0, 4);
        r.w8(3, 2, 9);
        r.w8(3, 10, 2);
        return r;
    }();
    return t;
}

// One slot of the given kind and fields, told to the human (empire 0): the story with the codes of its kind and
// variant, written with invented words around the codes.
std::string tell(int kind, int state, int subject, int timer, int target, int a, int b, const char* text) {
    const auto args = openmoo2::sim::story_args(kind, state, subject, timer, target, a, b, planets());
    StoryValues base;
    base.viewer_word = "your";
    base.third_word = " the ";
    const StoryValues v = story_values(args, 0, names(), base);
    const ExpandedStory e = expand_story(text, v);
    CHECK(e.missing_code == 0);
    return e.text;
}
}  // namespace

TEST_CASE("story per kind: tech gift, climate change, comet", "[app][reports]") {
    CHECK(tell(0, 6, 1, 0, 5, 0, 0, "\x8F\x90 learns \x8D") == " The Race1 learns Tech5");
    CHECK(tell(0, 6, 1, 0, 5, 7, 0, "\x8F\x90 learns \x8D and \x8E") == " The Race1 learns Tech5 and Tech7");
    CHECK(tell(1, 6, 0, 0, 3, 0, 0, "\x8F\x90 at \x80") == "Your at Colony4");
    CHECK(tell(2, 6, 1, 3, 4, 10, 100, "\x80 in \x81 year\x83 \x8F\x90") == "Colony4 in 3 years  the Race1");
    CHECK(tell(2, 4, 1, 1, 4, 25, 100, "\x82 percent of \x80 in \x81 year\x83") == "75 percent of Colony4 in 1 year");
    CHECK(tell(2, 5, 1, 0, 4, 0, 100, "\x80 \x8F\x90") == "Colony4  the Race1");
    CHECK(tell(2, 5, 1, 0, 4, 5, 100, "\x90 \x80") == "Race1 Colony4");
}

TEST_CASE("story per kind: virus, diplomacy, treasury, earthquake, explosion", "[app][reports]") {
    CHECK(tell(3, 6, 1, 0, 40, 9, 0, "\x8F\x90 lost \x81 point\x83 in \x86") == " The Race1 lost 40 points in Field9");
    CHECK(tell(4, 6, 1, 0, 2, 0, 0, "\x91\x92 plots against \x8F\x90") == " The Race2 plots against  the Race1");
    CHECK(tell(5, 6, 0, 0, 2, 0, 0, "\x8F\x90 weds \x91\x92") == "Your weds  the Race2");
    CHECK(tell(6, 6, 0, 0, 500, 0, 0, "gave \x81 to \x8F\x90") == "gave 500 to your");
    CHECK(tell(7, 6, 1, 0, 4, 3, 8, "\x80 \x81 \x8F\x90 \x82 b\x84") == "Colony4 3  the Race1 8 bs");
    CHECK(tell(7, 6, 1, 0, 4, 0, 1, "\x80 \x81 b\x83 \x8F\x90") == "Colony4 1 b  the Race1");
    CHECK(tell(8, 6, 1, 0, 0, -1, 0, "\x85 ship") == "Race1 ship");
    CHECK(tell(8, 6, 1, 0, 0, 12, 0, "\x85 ship \x89") == "Race1 ship Leader12");
}

TEST_CASE("story per kind: accident, minerals, pirates, plague, boom, breakthrough", "[app][reports]") {
    CHECK(tell(10, 6, 1, 0, 3, 0, 0, "\x8B \x8F\x90") == "Star9  the Race1");
    CHECK(tell(11, 6, 1, 0, 3, 0, 0, "\x90 \x8B \x8C") == "Race1 Star9 Rich2");
    CHECK(tell(12, 6, 1, 0, 3, 0, 0, "\x8F\x90 \x8B \x8C") == " The Race1 Star9 Rich2");
    CHECK(tell(14, 6, 1, 0, 12, 0, 0, "\x8B") == "Star12");
    CHECK(tell(15, 6, 1, 0, 12, 300, 0, "\x8B \x81 \x8F\x90") == "Star12 300  the Race1");
    CHECK(tell(16, 6, 1, 0, 4, 0, 0, "\x80 \x90") == "Colony4 Race1");
    CHECK(tell(16, 4, 1, 0, 4, 6, 0, "\x80 \x8F\x90 \x81 turn\x83") == "Colony4  the Race1 6 turns");
    CHECK(tell(17, 6, 1, 0, 4, 0, 0, "\x80 \x8F\x90") == "Colony4  the Race1");
    CHECK(tell(18, 6, 1, 0, 13, 0, 0, "\x90 \x86") == "Race1 Field13");
}

TEST_CASE("story per kind: monsters, supernova, anomaly, wormhole, endgame", "[app][reports]") {
    CHECK(tell(19, 5, 1, 0, 0, 2, 0, "\x8F\x90") == " The Race1");
    CHECK(tell(21, 4, 1, 0, 3, 0, 0, "\x8B") == "Star9");
    CHECK(tell(24, 6, 1, 4, 12, 0, 0, "\x8B \x81 year\x83") == "Star12 4 years");
    CHECK(tell(24, 4, 1, 2, 12, 40, 0, "\x81 year\x83 \x8B \x82 pt\x84") == "2 years Star12 40 pts");
    CHECK(tell(25, 5, 1, 0, 12, 0, 0, "\x8B") == "Star12");
    CHECK(tell(28, 6, 1, 0, 7, 12, 0, "\x81 ship\x83 \x8F\x90 \x8B") == "7 ships  the Race1 Star12");
    CHECK(tell(29, 6, 1, 0, 0, 0, 0, "\x8F\x90 \x85") == " The Race1 Race1");
    CHECK(tell(30, 6, 1, 0, 5, 1, 0, "\x8F\x90 \x81") == " The Race1 5");
    CHECK(tell(34, 6, 1, 0, 3, 0, 0, "\x8F\x90 \x91\x92") == " The Race1  the Race3");
}

TEST_CASE("story per kind: a value the kind cannot give hides the story", "[app][reports]") {
    // a planet that does not exist has no colony, no star
    const auto args = openmoo2::sim::story_args(10, 6, 1, 0, 500, 0, 0, planets());
    StoryValues base;
    base.third_word = " the ";
    CHECK(expand_story("\x8B", story_values(args, 0, names(), base)).missing_code == 0x8B);
    // an empire that does not exist has no race word
    const auto none = openmoo2::sim::story_args(29, 6, -1, 0, 0, 0, 0, planets());
    CHECK(expand_story("\x90", story_values(none, 0, names(), base)).missing_code == 0x90);
}
