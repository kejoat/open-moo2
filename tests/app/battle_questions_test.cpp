// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before an attack on a treaty partner (issue #187): which lines it has. Invented texts.
#include "../../src/app/src/battle_questions.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("battle questions: an attack on a treaty partner asks first", "[app][battle]") {
    sim::EconomyState s;
    const app::TreatyTexts texts{.heading = "H",
                                 .trade = "T",
                                 .research = "R",
                                 .tribute = "G",
                                 .question = "?",
                                 .treaties = {"none", "one", "two", "three"}};
    CHECK(app::treaty_warning(s, 0, 2, texts).empty());
    s.players.w8(0, 0x627 + 2, 1);
    CHECK(app::treaty_warning(s, 0, 2, texts) == "H\none\n?");
    CHECK(app::treaty_warning(s, 0, 1, texts).empty());
    s.players.w8(0, 0x627 + 2, 4);  // at war: no treaty
    s.players.w8(0, 0x62F + 2, 1);
    s.players.w8(0, 0x637 + 2, 1);
    s.players.w16(2, 0x63F, 5);  // what empire 2 pays to empire 0
    CHECK(app::treaty_warning(s, 0, 2, texts) == "H\nT\nR\nG\n?");
}

TEST_CASE("battle questions: the report names the sides that are no empires from the player's texts", "[app][battle]") {
    const auto text = [](std::size_t n) { return n == 0x1FF ? std::string{"Ze Foo fleet"} : "e" + std::to_string(n); };
    CHECK(app::report_side_name(8, true, text) == "Foo");
    CHECK(app::report_side_name(8, false, text) == "e658");
    CHECK(app::report_side_name(8, true, [](std::size_t n) { return n == 0x1FF ? "One two" : "race"; }) == "race");
    CHECK(app::report_side_name(9, true, text) == "e659");
    CHECK(app::report_side_name(14, true, text) == "e324");
    CHECK(app::report_side_name(7, true, text).empty());
    CHECK(app::report_side_name(15, true, text).empty());
    CHECK(app::extra_star_name("Where to: Place") == "Place");
    CHECK(app::extra_star_name("Place").empty() == false);
    CHECK(app::extra_star_name("").empty());
}
