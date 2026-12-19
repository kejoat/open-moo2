// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows after a turn that depend on the game's state (issue #257, docs/re/turn-reports.md section 1): which one
// comes next, what reading it changes and when the reports of the turn are through. Synthetic states, no game data.
#include "openmoo2/sim/turn_windows.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <memory>

#include "openmoo2/content/rule_set.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

constexpr PlayerId kMe = 0;

// Three empires (0 = the human), four stars, no colony; nothing waits.
std::unique_ptr<TurnState> quiet_state() {
    auto t = std::make_unique<TurnState>();
    t->rng.set_seed(1);
    t->stardate = 35010;
    t->num_players = 3;
    t->num_stars = 4;
    for (int p = 0; p < kPlayerSlotCount; ++p) {
        t->players.w8(p, 0xE72, 0xFF);
        t->players.w8(p, 0x5A1, 0xFF);
    }
    t->players.w8(kMe, 0x28, 100);
    for (int c = 0; c < kColonySlotCount; ++c) {
        t->colonies.w8(c, 0, 0xFF);
    }
    for (int s = 0; s < kStarSlotCount; ++s) {
        t->stars.w8(s, 0x37, 0xFF);
        for (int k = 0; k < 5; ++k) {
            t->stars.w16(s, 0x4A + 2 * k, 0xFFFF);
        }
    }
    return t;
}

Command read(ReadReport::Kind kind, int number = 0) {
    return {.player = kMe, .order = ReadReport{.kind = kind, .number = static_cast<std::uint8_t>(number)}};
}

}  // namespace

TEST_CASE("turn windows: arrivals from the last star to the first, with what was found", "[sim][reports]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    CHECK(!next_arrival_report(*t, kMe));
    t->stars.w8(0, 0x34, 1);
    t->stars.w8(0, 0x28, 4);  // a special that stays
    t->stars.w8(1, 0x34, 2);  // only the other empire arrived here
    t->stars.w8(2, 0x34, 3);
    t->stars.w8(2, 0x28, 60);  // the cash find of empire 0
    update_reports_done(*t);
    CHECK(t->reports_done == 0);

    REQUIRE(next_arrival_report(*t, kMe) == ArrivalReport{.star = 2, .special = 3});
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::arrival, 2)).ok());
    CHECK(t->stars.u8(2, 0x34) == 2);  // the other empire's mark stays
    CHECK(t->stars.u8(2, 0x28) == 0);
    CHECK(t->reports_done == 0);
    REQUIRE(next_arrival_report(*t, kMe) == ArrivalReport{.star = 0, .special = 4});
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::arrival, 0)).ok());
    CHECK(t->stars.u8(0, 0x28) == 4);
    CHECK(!next_arrival_report(*t, kMe));
    CHECK(t->reports_done == 1);
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::arrival, 1)).refusal == CommandRefusal::bad_star);
}

TEST_CASE("turn windows: the find shown for every value of the star's special byte", "[sim][reports]") {
    auto t = quiet_state();
    t->stars.w8(0, 0x34, 1);
    const auto shown = [&t](int special) {
        t->stars.w8(0, 0x28, special);
        return static_cast<int>(next_arrival_report(*t, kMe).value().special);
    };
    for (const int none : {0, 1, 2, 3, 7, 8, 9, 12, 51, 62, 71, 81}) {
        INFO(none);
        CHECK(shown(none) == 0);
    }
    for (const int own : {4, 5, 6, 10, 11}) {
        CHECK(shown(own) == own);
    }
    CHECK(shown(50) == 2);
    CHECK(shown(60) == 3);
    CHECK(shown(70) == 7);
    CHECK(shown(80) == 8);
    CHECK(shown(91) == 10);
}

TEST_CASE("turn windows: a leader who waits at a star joins with the report, or leaves when the empire has enough",
          "[sim][reports]") {
    constexpr int kStar = 1, kWaiting = 5, kStatus = 0x39, kPlace = 0x35, kEmployer = 0x3A, kKind = 0x23;
    const TurnRules rules = classic_rules();
    for (const int officers : {0, 4}) {
        INFO(officers);
        auto t = quiet_state();
        for (int l = 0; l < t->leaders.count(); ++l) {
            t->leaders.w8(l, kStatus, 0xFF);
            t->leaders.w8(l, kEmployer, 0xFF);
            t->leaders.w16(l, kPlace, 0xFFFF);
        }
        for (int l = 0; l < officers; ++l) {
            t->leaders.w8(10 + l, kStatus, 0);
            t->leaders.w8(10 + l, kEmployer, kMe);
        }
        t->leaders.w8(3, kKind, 0);
        t->leaders.w8(3, kStatus, kWaiting);
        t->leaders.w16(3, kPlace, kStar);
        t->stars.w8(kStar, 0x34, 1);
        t->stars.w8(kStar, 0x28, 80);
        REQUIRE(next_arrival_report(*t, kMe) == ArrivalReport{.star = kStar, .special = 8, .leader = 3});
        REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::arrival, kStar)).ok());
        CHECK(t->leaders.u8(3, kEmployer) == (officers == 0 ? kMe : 0xFF));
        CHECK(t->leaders.u8(3, kStatus) == (officers == 0 ? 0 : 0xFF));
        CHECK(t->stars.u8(kStar, 0x28) == 0);
        CHECK(!next_arrival_report(*t, kMe));
    }
}

TEST_CASE("turn windows: an empire that sees the galaxy only hears of its own finds", "[sim][reports]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->players.w8(kMe, 0x8BA, 1);
    t->stars.w8(0, 0x34, 1);
    t->stars.w8(1, 0x34, 1);
    t->stars.w8(1, 0x28, 50);
    REQUIRE(next_arrival_report(*t, kMe) == ArrivalReport{.star = 1, .special = 2});
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::arrival, 1)).ok());
    CHECK(!next_arrival_report(*t, kMe));
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::all)).ok());
    CHECK(t->stars.u8(0, 0x34) == 0);
}

TEST_CASE("turn windows: a breakthrough names the known applications of the field", "[sim][reports]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    CHECK(!next_breakthrough(*t, rules.research, kMe));
    const int field = 9;
    const auto& apps = rules.research.field_apps[field];
    REQUIRE(apps[1] > 0);
    t->players.w8(kMe, 0x30, 1);
    CHECK(next_breakthrough(*t, rules.research, kMe).value().apps.empty());  // no target: no scene
    t->players.w8(kMe, 0x321, field);
    t->players.w8(kMe, 0x117 + apps[1], 3);
    const auto b = next_breakthrough(*t, rules.research, kMe);
    REQUIRE(b);
    CHECK(b->field == field);
    CHECK(b->apps == std::vector<std::uint16_t>{static_cast<std::uint16_t>(apps[1])});
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::breakthrough)).ok());
    CHECK(!next_breakthrough(*t, rules.research, kMe));
    CHECK(t->reports_done == 1);
}

TEST_CASE("turn windows: messages of the empires in order, those of ignored empires not", "[sim][reports]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->players.w8(1, 0x657, 0x61);  // a proposal
    t->players.w8(2, 0x657, 3);
    REQUIRE(next_empire_message(*t, kMe) == EmpireMessage{.empire = 1, .message = 0x61});
    t->players.w8(kMe, 0xE60, 6);
    CHECK(!next_empire_message(*t, kMe));
    t->players.w8(kMe, 0xE60, 2);
    REQUIRE(next_empire_message(*t, kMe) == EmpireMessage{.empire = 2, .message = 3});
    // A proposal wants an answer, a statement none.
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::message, 1)).refusal == CommandRefusal::not_possible);
    CHECK(apply_command(*t, rules, {.player = kMe, .order = AnswerEmpire{.empire = 2}}).refusal ==
          CommandRefusal::not_possible);
    const int treaty = t->players.u8(2, 0x627);
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::message, 2)).ok());
    CHECK(t->players.u8(2, 0x657) == 0);
    CHECK(t->players.u8(2, 0x627) == treaty);  // a greeting changes nothing
    Rng scene(1);                              // the scene's music and, twice, the wording
    (void)scene.rnd(3);
    (void)scene.next_raw();
    (void)scene.next_raw();
    CHECK(t->rng.seed() == scene.seed());
    CHECK(!next_empire_message(*t, kMe));
}

TEST_CASE("turn windows: what a statement announces happens when it is heard", "[sim][reports]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    SECTION("a war") {
        t->players.w8(1, 0x657, 0x39);
        REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::message, 1)).ok());
        CHECK(t->players.u8(1, 0x627) >= 4);
        CHECK(t->players.u8(kMe, 0x627 + 1) >= 4);
    }
    SECTION("the end of the trade treaty") {
        t->players.w8(1, 0x62F, 1);
        t->players.w8(kMe, 0x62F + 1, 1);
        t->players.w8(1, 0x657, 0x31);
        REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::message, 1)).ok());
        CHECK(t->players.u8(1, 0x62F) == 0);
        CHECK(t->players.u8(kMe, 0x62F + 1) == 0);
    }
    SECTION("a gift of money, never more than the treasury shows as debt") {
        t->players.w32(kMe, 0x32, 10);
        t->players.w32(1, 0x32, 30);
        t->players.w16(1, 0x777, 50);
        t->players.w8(1, 0x657, 0x60);
        REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::message, 1)).ok());
        CHECK(t->players.u32(kMe, 0x32) == 60);
        CHECK(t->players.u32(1, 0x32) == 0);
    }
}

TEST_CASE("turn windows: colonies without a project from the last to the first, no outposts", "[sim][reports]") {
    auto t = quiet_state();
    t->num_colonies = 4;
    for (int c = 0; c < 4; ++c) {
        t->colonies.w8(c, 0, kMe);
        t->colonies.w16(c, 0x115, 0xFFFF);
    }
    t->colonies.w8(3, 6, 1);            // an outpost
    t->colonies.w16(2, 0x115, 0xFFFE);  // trade goods
    CHECK(next_idle_colony(*t, kMe) == std::uint16_t{1});
    CHECK(turn_window_waits(*t, kMe));
    t->colonies.w8(1, 0, 2);
    CHECK(next_idle_colony(*t, kMe) == std::uint16_t{0});
}

TEST_CASE("turn windows: a statement draws its tune and twice its wording, before what it announces",
          "[sim][reports]") {
    // Recorded in the original: a message with ten wordings opened with this state of the generator.
    constexpr std::uint32_t kBefore = 0x795E2B51, kAfter = 0x44F54424;
    Rng rng{kBefore};
    CHECK(draw_message_scene(rng, 10) == MessageDraws{.tune = 1, .wording = 2});
    CHECK(rng.seed() == kAfter);
    CHECK(draw_message_scene(rng, 0) == MessageDraws{});
    CHECK(rng.seed() == kAfter);

    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->rng.set_seed(kBefore);
    t->players.w8(1, 0x657, 1);
    t->players.w8(2, 0x657, 1);
    Command c = read(ReadReport::Kind::message, 1);
    std::get<ReadReport>(c.order).wordings = 10;
    CHECK(to_text(c) == "read 0 3 1 10");
    const auto back = parse_command(to_text(c));
    REQUIRE(back);
    CHECK(*back == c);
    REQUIRE(apply_command(*t, rules, c).ok());
    CHECK(t->rng.seed() == kAfter);
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::message, 2)).ok());  // an order without the number
    CHECK(t->rng.seed() == kAfter);
    t->players.w8(1, 0x657, 0x39);  // a war, which draws too: the scene comes first
    t->rng.set_seed(kBefore);
    auto later = *t;
    later.rng.set_seed(kAfter);
    REQUIRE(apply_command(*t, rules, c).ok());
    REQUIRE(apply_command(later, rules, read(ReadReport::Kind::message, 1)).ok());
    CHECK(t->rng.seed() == later.rng.seed());
}

TEST_CASE("turn windows: the command's text form", "[sim][reports]") {
    const Command c = read(ReadReport::Kind::message, 2);
    CHECK(to_text(c) == "read 0 3 2");
    const auto back = parse_command(to_text(c));
    REQUIRE(back);
    CHECK(*back == c);
    CHECK(!parse_command("read 0 4 0"));
    CHECK(!parse_command("read 0"));
}

TEST_CASE("empire requests: an offered pact is signed or not", "[sim][reports][diplomacy]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->players.w8(1, 0x657, 0x61);
    const bool accept = GENERATE(true, false);
    const CommandResult r =
        apply_command(*t, rules, {.player = kMe, .order = AnswerEmpire{.empire = 1, .accept = accept}});
    REQUIRE(r.ok());
    CHECK(r.reply == 0);
    CHECK(t->players.u8(1, 0x627) == (accept ? 1 : 0));
    CHECK(t->players.u8(kMe, 0x627 + 1) == (accept ? 1 : 0));
    CHECK(t->players.u8(1, 0x657) == 0);
    CHECK(!next_empire_message(*t, kMe));
    CHECK(t->reports_done == 1);
}

TEST_CASE("empire requests: a demand is paid or refused", "[sim][reports][diplomacy]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    const auto money = [&](int p) { return t->players.u32(p, 0x32); };
    const auto answer = [&](bool accept) {
        return apply_command(*t, rules, {.player = kMe, .order = AnswerEmpire{.empire = 1, .accept = accept}});
    };
    t->players.w32(kMe, 0x32, 100);
    t->players.w16(kMe, 0x777 + 2, 60);  // what it wants from the player
    t->players.w16(1, 0x837, -1);        // no planet in mind
    SECTION("paid") {
        t->players.w8(1, 0x657, 0x69);
        const CommandResult r = answer(true);
        REQUIRE(r.ok());
        CHECK(r.reply == 0x26);
        CHECK(money(kMe) == 40);
        CHECK(money(1) == 60);
    }
    SECTION("refused: only words") {
        t->players.w8(1, 0x657, 0x69);
        CHECK(answer(false).reply == 0x25);
        CHECK(money(kMe) == 100);
        CHECK(t->players.u8(1, 0x627) < 4);
    }
    SECTION("refused tribute: war at once") {
        t->players.w8(1, 0x657, 0x6A);
        CHECK(answer(false).reply == 0xB3);
        CHECK(t->players.u8(1, 0x627) >= 4);
    }
    SECTION("refused tribute with a planet in mind: the war comes later") {
        t->players.w8(1, 0x657, 0x6A);
        t->players.w16(1, 0x837, 12);
        t->players.w8(1, 0x887, 0x22);
        CHECK(answer(false).reply == 0);
        CHECK(t->players.i16(1, 0x7C7) == 12);
        CHECK(t->players.u8(1, 0x7C9) == 0x22);
        CHECK(t->players.u8(1, 0x627) < 4);
    }
}

TEST_CASE("empire requests: the escape key's answer when nobody reads the windows", "[sim][reports][diplomacy]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->players.w8(1, 0x657, 0x62);
    t->players.w8(2, 0x657, 0x7D);
    read_turn_windows(*t, rules, kMe);
    CHECK(!next_empire_message(*t, kMe));
    CHECK(t->players.u8(1, 0x627) == 0);
}

TEST_CASE("empire requests: an exchange needs a technology of the list", "[sim][reports][diplomacy]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->players.w8(1, 0x657, 0x65);
    const CommandResult r =
        apply_command(*t, rules, {.player = kMe, .order = AnswerEmpire{.empire = 1, .accept = true, .take = 20}});
    CHECK(r.refusal == CommandRefusal::not_possible);
    CHECK(t->players.u8(1, 0x657) == 0x65);  // still waiting
}

TEST_CASE("empire requests: the order has a text form", "[sim][commands]") {
    const Command c{.player = 2, .order = AnswerEmpire{.empire = 5, .accept = true, .take = 140}};
    CHECK(to_text(c) == "answer 2 5 1 140");
    const auto back = parse_command("answer 2 5 1 140");
    REQUIRE(back.has_value());
    CHECK(*back == c);
    CHECK(!parse_command("answer 2 5 2 0").has_value());
    CHECK(!parse_command("answer 2 5 1").has_value());
}
