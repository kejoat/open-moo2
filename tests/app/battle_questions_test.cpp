// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before an attack on a treaty partner (issue #187): which lines it has. Invented texts.
#include "../../src/app/src/battle_questions.hpp"

#include <catch2/catch_test_macros.hpp>
#include <utility>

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
    CHECK(app::report_side_name(sim::kLayout8, 8, true, text) == "Foo");
    CHECK(app::report_side_name(sim::kLayout8, 8, false, text) == "e658");
    CHECK(app::report_side_name(sim::kLayout8, 8, true,
                                [](std::size_t n) { return n == 0x1FF ? "One two" : "race"; }) == "race");
    CHECK(app::report_side_name(sim::kLayout8, 9, true, text) == "e659");
    CHECK(app::report_side_name(sim::kLayout8, 14, true, text) == "e324");
    CHECK(app::report_side_name(sim::kLayout8, 7, true, text).empty());
    CHECK(app::report_side_name(sim::kLayout8, 15, true, text).empty());
    // With 13 empires the side 8 is an empire, and the others stand behind number 23.
    CHECK(app::report_side_name(sim::kLayout13, 8, true, text).empty());
    CHECK(app::report_side_name(sim::kLayout13, 24, true, text) == "Foo");
    CHECK(app::report_side_name(sim::kLayout13, 30, true, text) == "e324");
    CHECK(app::extra_star_name("Where to: Place") == "Place");
    CHECK(app::extra_star_name("Place").empty() == false);
    CHECK(app::extra_star_name("").empty());
}

TEST_CASE("battle questions: the bombing results box lists what the record says", "[app][battle]") {
    app::BombTexts texts{.bombed_by = "%s <- %s",
                         .pops = "pops %d",
                         .infantry = "inf %d",
                         .tanks = "tank %d",
                         .biological = "bio %d",
                         .destroyed = "gone %s"};
    for (int k = 0; k < 49; ++k) {
        texts.buildings.push_back("b" + std::to_string(k));
    }
    sim::BombRecord r{};
    CHECK(app::bombing_report_lines(r, "P", "A", texts) == std::vector<std::string>{"P <- A"});
    r[0xC] = 3;
    r[8] = 0xFF;  // -1 as a signed 16 bit number is still "not 0"
    r[9] = 0xFF;
    r[0xA] = 7;
    r[5] = 1;
    r[0x3F] = 2;
    r[0xE + 4] = 1;
    r[0xE + 48] = 1;
    r[0x42] = 1;
    CHECK(app::bombing_report_lines(r, "P", "A", texts) ==
          std::vector<std::string>{"P <- A", "pops 3", "inf -1", "tank 7", "bio 2", "gone b4", "gone b48", "gone P"});
    // The building lines stop at 15 lines in all; the colony's own line still follows.
    sim::BombRecord many{};
    many[0xC] = 1;
    for (std::size_t k = 0; k < 49; ++k) {
        many[0xE + k] = 1;
    }
    many[0x42] = 1;
    const auto lines = app::bombing_report_lines(many, "P", "A", texts);
    CHECK(lines.size() == 16);
    CHECK(lines[14] == "gone b12");
    CHECK(lines.back() == "gone P");
}

TEST_CASE("battle questions: an answer counts only when the window offers it (#2983)", "[app][battle-save]") {
    using Kind = app::BattleQuestion::Kind;
    constexpr int kStar = 2, kOther = 3, kMe = 0, kFoe = 1, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;
    sim::TurnState turn;
    sim::EconomyState tables;
    turn.num_stars = 5;
    const auto colony = [&tables](int c, int owner, int star, int people) {
        tables.colonies.w8(c, 0, owner);
        tables.colonies.w16(c, 2, c);
        tables.colonies.w8(c, 0x0A, people);
        tables.planets.w8(c, 2, star);
    };
    colony(0, kMe, kStar, 5);
    colony(1, kFoe, kStar, 5);
    colony(2, kFoe, kOther, 5);
    colony(3, kFoe, kStar, 0);  // an outpost
    tables.num_colonies = 4;
    for (int s = 0; s < 3; ++s) {
        tables.ships.w8(s, kShipOwner, s == 0 ? kMe : 2 + s);  // empires 3 and 4 have no colony
        tables.ships.w8(s, kShipMode, 0);
        tables.ships.w16(s, kShipStar, s == 2 ? kOther : kStar);
    }
    tables.num_ships = 3;
    const auto taken = [&](app::BattleQuestion q, int first, int second = -1) {
        q.turn = &turn;
        q.tables = &tables;
        return app::allowed_answer(q, {first, second}) == app::BattleAnswer{first, second};
    };
    const app::BattleQuestion target{.kind = Kind::target, .star = kStar, .human = kMe};
    CHECK(taken(target, -1, -1));
    CHECK(taken(target, -1, 1));
    CHECK(taken(target, 3));
    for (const auto& [side, c] : {std::pair{-1, 0}, {-1, 2}, {-1, 9999}, {kMe, -1}, {kFoe, -1}, {4, -1}, {999, -1}}) {
        CAPTURE(side, c);
        CHECK_FALSE(taken(target, side, c));
    }
    for (const Kind kind : {Kind::choice, Kind::bombing}) {
        CAPTURE(static_cast<int>(kind));
        app::BattleQuestion q{.kind = kind};
        q.choice = {.colony = 1, .attacker = kMe, .bombs = 7};
        CHECK(taken(q, -1));
        CHECK(taken(q, 2) == (kind == Kind::choice));  // no second bombing
        for (const int button : {1, 3, 4, 0, 5, 99}) {
            CAPTURE(button);
            CHECK_FALSE(taken(q, button));
        }
        q.choice.converter = true;
        q.choice.troops = 3;
        q.choice.attackers = {0, 3, 0, 0};
        q.choice.mind_control = sim::MindControlRefusal::none;
        tables.players.w8(kMe, 0x8B8, 1);
        CHECK(taken(q, 1));
        CHECK(taken(q, 3));
        q.choice.colony = 3;  // nobody lives there
        CHECK(taken(q, -1));
        for (int button = 1; button < 5; ++button) {
            CAPTURE(button);
            CHECK_FALSE(taken(q, button));
        }
    }
    const app::BattleQuestion monster{.kind = Kind::monster, .star = kStar, .human = kMe};
    CHECK(taken(monster, kOther));
    CHECK_FALSE(taken(monster, kStar));
    CHECK_FALSE(taken(monster, 5));
}
