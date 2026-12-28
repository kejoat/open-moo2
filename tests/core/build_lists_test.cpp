// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's build lists (#295): what a list holds, which new colony gets which, the lines of the settings file and
// of the save.
#include "openmoo2/core/build_lists.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/core/comfort_settings.hpp"

using namespace openmoo2;
using Items = std::vector<std::int16_t>;

TEST_CASE("build lists: every item once, the endless one last, nothing foreign", "[core][build-lists]") {
    CHECK(tidy_build_items({5, kListHousing, 7, 5, 0, 11, 49, -12, -1, 9}) == Items{5, 7, 9, kListHousing});
    CHECK(tidy_build_items({kListTradeGoods, 3, kListHousing}) == Items{3, kListHousing});
    CHECK(tidy_build_list_name("  a\tname\n ") == "a name");
    CHECK(tidy_build_list_name(" \n").empty());
    // Cut at whole characters.
    CHECK(tidy_build_list_name(std::string(23, 'x') + "ü") == std::string(23, 'x'));
}

TEST_CASE("build lists: a new colony gets the list for its minerals, else the one for every colony",
          "[core][build-lists]") {
    std::vector<BuildList> lists{
        {"a", BuildListStart::none, {1}}, {"b", BuildListStart::none, {2}}, {"c", BuildListStart::none, {3}}};
    CHECK(build_list_for_new_colony(lists, 2) == nullptr);
    assign_build_list(lists, 0, BuildListStart::every);
    assign_build_list(lists, 1, BuildListStart::rich);
    CHECK(build_list_for_new_colony(lists, 4)->name == "b");
    CHECK(build_list_for_new_colony(lists, 3)->name == "b");
    CHECK(build_list_for_new_colony(lists, 2)->name == "a");
    CHECK(build_list_for_new_colony(lists, 0)->name == "a");  // none for poor planets
    assign_build_list(lists, 2, BuildListStart::poor);
    CHECK(build_list_for_new_colony(lists, 1)->name == "c");
    assign_build_list(lists, 2, BuildListStart::every);  // taken from the first one
    CHECK(lists[0].start == BuildListStart::none);
    CHECK(build_list_for_new_colony(lists, 1)->name == "c");
}

TEST_CASE("build lists: the settings file keeps them", "[core][build-lists]") {
    ComfortSettings s;
    s.build_lists = {{"Grüne | Welten", BuildListStart::every, {5, 7, kListHousing}},
                     {"empty", {}, {}},
                     {"#1; *(a|b) = \"{%s}_", {}, {}}};
    const ComfortParse back = parse_comfort_settings(format_comfort_settings(s));
    CHECK(back.warnings.empty());
    CHECK(back.settings.build_lists == s.build_lists);
    CHECK(effective_comfort_settings(s, true).build_lists == s.build_lists);  // kept, but the switch is off
    CHECK_FALSE(effective_comfort_settings(s, true).comforts.build_lists);
    CHECK(format_comfort_settings(ComfortSettings{}).find("\nbuild_list =") == std::string::npos);

    const ComfortParse bad = parse_comfort_settings(
        "build_list = every | 5 11 | number 11\nbuild_list = often | 5 | x\nbuild_list = none | 5\n"
        "build_list = none | 5 |  \nbuild_list = every | 5 | one\nbuild_list = every | trade | two\n");
    CHECK(bad.warnings.size() == 4);
    REQUIRE(bad.settings.build_lists.size() == 2);
    CHECK(bad.settings.build_lists[0].start == BuildListStart::none);  // the last line wins
    CHECK(bad.settings.build_lists[1].start == BuildListStart::every);
}

TEST_CASE("build lists: the lines of what waits", "[core][build-lists]") {
    const BuildWait wait{3, 41, {9, 4, kListTradeGoods}};
    CHECK(format_build_wait(wait) == "3 41 9 4 trade");
    CHECK(parse_build_wait("3 41 9 4 trade") == wait);
    for (const std::string_view bad : {"", "3 41", "13 41 9", "-1 2 9", "3 70000 9", "3 41 60", "3 41 9 x"}) {
        CHECK_FALSE(parse_build_wait(bad).has_value());
    }
}

TEST_CASE("build lists: a new colony that still waits for its list is a line of its own (#2073)",
          "[core][build-lists]") {
    const BuildWait wait{.empire = 2, .colony = 17, .items = {}, .new_colony = true};
    CHECK(format_build_wait(wait) == "2 17 new");
    CHECK(parse_build_wait("2 17 new") == wait);
    CHECK_FALSE(parse_build_wait("2 17 new 1"));
    CHECK_FALSE(parse_build_wait("2 17 1 new"));
}
