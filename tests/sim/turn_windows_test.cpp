// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows after a turn that depend on the game's state (issue #257, docs/re/turn-reports.md section 1): which one
// comes next, what reading it changes and when the reports of the turn are through. Synthetic states, no game data.
#include "openmoo2/sim/turn_windows.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <memory>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/research.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic turn rules from data/rules.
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

// The command that says a report has been read.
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

TEST_CASE("turn windows: the reports of leaders alone, before all others (#817, #1753)", "[sim][reports]") {
    auto t = quiet_state();
    t->stars.w8(0, 0x34, 1);
    t->stars.w8(0, 0x28, 80);  // a leader waited there for empire 0
    t->stars.w8(2, 0x34, 1);
    CHECK(next_arrival_report(*t, kMe).value().star == 2);
    CHECK_FALSE(next_arrival_report(*t, kMe, true));  // nobody waits there any more
    t->leaders.w8(3, 0x39, 5);
    t->leaders.w16(3, 0x35, 0);
    CHECK(next_arrival_report(*t, kMe, true) == ArrivalReport{.star = 0, .special = 8, .leader = 3});
    CHECK(next_arrival_report(*t, kMe).value().star == 2);
}

TEST_CASE("turn windows: the choice of a planet tells the arrival at its star alone (#1753)", "[sim][reports]") {
    auto t = quiet_state();
    CHECK_FALSE(arrival_at(*t, kMe, 0));
    t->stars.w8(0, 0x34, 1);
    t->stars.w8(1, 0x34, 2);  // only the other empire arrived here
    t->stars.w8(2, 0x34, 1);
    t->stars.w8(2, 0x28, 60);  // the cash find of empire 0
    CHECK(arrival_at(*t, kMe, 0) == ArrivalReport{.star = 0});
    CHECK_FALSE(arrival_at(*t, kMe, 1));
    CHECK(arrival_at(*t, kMe, 2) == ArrivalReport{.star = 2, .special = 3});
    CHECK_FALSE(arrival_at(*t, kMe, -1));
    CHECK_FALSE(arrival_at(*t, kMe, t->num_stars));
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

// The person's way through a field with opt.research.repeat_each_tech: breakthrough, what the scientist shows, choice.
TEST_CASE("turn windows: every breakthrough of a field names the one new technology (#1692)", "[sim][reports]") {
    TurnRules rules = classic_rules();
    rules.research.repeat_each_tech = true;
    auto t = quiet_state();
    const int field = 5;  // an ordinary one with three technologies
    const auto& apps = rules.research.field_apps[field];
    REQUIRE(apps[2] > 0);
    t->players.w8(kMe, 0xC4 + field, 2);
    for (std::size_t i = 0; i < 3; ++i) {
        t->players.w8(kMe, 0x117 + apps[i], 1);
    }
    for (const std::size_t i : {std::size_t{1}, std::size_t{0}, std::size_t{2}}) {
        CAPTURE(i);
        const Command choose{.player = kMe,
                             .order = ChooseResearch{.field = field, .app = static_cast<std::uint16_t>(apps[i])}};
        const CommandResult chosen = apply_command(*t, rules, choose);
        INFO(chosen.message);
        REQUIRE(chosen.ok());
        CHECK(!next_breakthrough(*t, rules.research, kMe));
        ResearchState& rs = t->research_shell;
        std::swap(rs.players, t->players);
        rs.num_players = t->num_players;
        rs.players.w32(kMe, 0x1EB, 1'000'000);
        const auto found = Research(rs, rules.research).check_breakthrough(kMe);
        std::swap(rs.players, t->players);
        REQUIRE(found == true);
        const auto report = next_breakthrough(*t, rules.research, kMe);
        REQUIRE(report);
        CHECK(report->field == field);
        CHECK(report->apps == std::vector<std::uint16_t>{static_cast<std::uint16_t>(apps[i])});
        CHECK(report->one_by_one);
        CHECK(turn_window_waits(*t, kMe));
        REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::breakthrough)).ok());
        CHECK(!next_breakthrough(*t, rules.research, kMe));
    }
    CHECK(t->players.u8(kMe, 0xC4 + field) == 3);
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

TEST_CASE("turn windows: a leader who reached a new level, lowest record first, only the viewer's", "[sim][reports]") {
    constexpr int kLevel = 0x38, kStatus = 0x39, kPlace = 0x35, kEmployer = 0x3A;
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    for (int l = 0; l < t->leaders.count(); ++l) {
        t->leaders.w8(l, kEmployer, 0xFF);
        t->leaders.w8(l, kStatus, 0xFF);
        t->leaders.w16(l, kPlace, 0xFFFF);
    }
    CHECK(!next_leader_level(*t, kMe));
    const auto mark = [&t](int leader, int employer, int status, int place) {
        t->leaders.w8(leader, kEmployer, employer);
        t->leaders.w8(leader, kStatus, status);
        t->leaders.w16(leader, kPlace, place);
        t->leaders.w8(leader, kLevel, 1);
    };
    mark(2, 1, 0, 0xFFFF);    // another empire's leader
    mark(4, kMe, 1, 0xFFFF);  // on the way, no ship yet: not here
    CHECK(!next_leader_level(*t, kMe));
    mark(9, kMe, 1, 3);       // at work on a ship
    mark(6, kMe, 0, 0xFFFF);  // in the officer pool
    update_reports_done(*t);
    CHECK(t->reports_done == 0);
    CHECK(turn_window_waits(*t, kMe));
    REQUIRE(next_leader_level(*t, kMe) == std::uint8_t{6});
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::leader, 2)).refusal == CommandRefusal::not_possible);
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::leader, 6)).ok());
    CHECK(t->leaders.u8(6, kLevel) == 0);
    REQUIRE(next_leader_level(*t, kMe) == std::uint8_t{9});
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::leader, 6)).refusal == CommandRefusal::not_possible);
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::leader, 9)).ok());
    CHECK(!next_leader_level(*t, kMe));
    CHECK(t->leaders.u8(2, kLevel) == 1);  // the other empire's mark stays
    CHECK(t->reports_done == 1);
}

TEST_CASE("turn windows: the spies' reports, each for the empire that is told, once", "[sim][reports]") {
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    CHECK(!next_spy_deed(*t, kMe));
    // Layout: kind (1 told to the spy's empire, 2 to the victim), empire told (s16), 0 theft / 1 sabotage, then the
    // fields of `next_spy_deed`.
    const auto record = [](int kind, int told, int sabotage, int x, int y, int z, int w) {
        return std::array<std::uint8_t, kSpyReportBytes>{
            static_cast<std::uint8_t>(kind),     static_cast<std::uint8_t>(told), 0,
            static_cast<std::uint8_t>(sabotage), static_cast<std::uint8_t>(x),    static_cast<std::uint8_t>(y),
            static_cast<std::uint8_t>(z),        static_cast<std::uint8_t>(w)};
    };
    t->spy_reports.push_back(record(1, 1, 0, 0xFF, 2, 69, 0));   // for empire 1
    t->spy_reports.push_back(record(1, 0, 0, 0xFF, 2, 109, 1));  // own theft, tech 365
    t->spy_reports.push_back(record(2, 0, 1, 2, 0, 9, 20));      // sabotage told to the victim, culprit 2
    t->spy_reports.push_back(record(1, 0, 1, 1, 2, 9, 20));      // own sabotage, empire 1 framed, victim 2
    update_reports_done(*t);
    CHECK(t->reports_done == 0);
    CHECK(turn_window_waits(*t, kMe));
    CHECK(next_spy_deed(*t, 1)->record == 0);

    auto deed = next_spy_deed(*t, kMe);
    REQUIRE(deed);
    CHECK(*deed == SpyDeed{.record = 1, .own = true, .sabotage = false, .other = 2, .framed = -1, .tech = 365});
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::spies, 0)).refusal == CommandRefusal::not_possible);
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::spies, 9)).refusal == CommandRefusal::not_possible);
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::spies, 1)).ok());
    CHECK(t->spy_reports[1][1] == 0xFF);
    CHECK(t->spy_reports[1][2] == 0xFF);
    CHECK(apply_command(*t, rules, read(ReadReport::Kind::spies, 1)).refusal == CommandRefusal::not_possible);

    deed = next_spy_deed(*t, kMe);
    REQUIRE(deed);
    CHECK(*deed ==
          SpyDeed{.record = 2, .own = false, .sabotage = true, .other = 2, .framed = -1, .planet = 9, .building = 20});
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::spies, 2)).ok());
    deed = next_spy_deed(*t, kMe);
    REQUIRE(deed);
    CHECK(*deed ==
          SpyDeed{.record = 3, .own = true, .sabotage = true, .other = 2, .framed = 1, .planet = 9, .building = 20});
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::spies, 3)).ok());
    CHECK(!next_spy_deed(*t, kMe));
    CHECK(t->reports_done == 1);
    CHECK(next_spy_deed(*t, 1)->record == 0);  // the other empire still has its report
}

TEST_CASE("turn windows: colonies with conquered people nobody was asked about, last colony first", "[sim][reports]") {
    constexpr int kOwner = 0, kPops = 0x0A, kPopList = 0x0C, kState = 0x12F, kNobodyAsked = 4;
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->num_colonies = 4;
    for (int c = 0; c < 4; ++c) {
        t->colonies.w8(c, kOwner, kMe);
        t->colonies.w16(c, 0x115, 0xFFFE);  // something to build: no idle colony
        t->colonies.w8(c, kPops, 2);
        t->colonies.w32(c, kPopList + 4, 0x400);  // the second pop is conquered
        t->colonies.w8(c, kState, kNobodyAsked);
    }
    t->colonies.w8(3, kOwner, 1);         // another empire's colony
    t->colonies.w8(2, kState, 0);         // the question was answered
    t->colonies.w32(1, kPopList + 4, 0);  // nobody is conquered here
    CHECK(next_conquered_colony(*t, kMe) == std::uint16_t{0});
    t->colonies.w32(1, kPopList + 4, 0x400);
    CHECK(next_conquered_colony(*t, kMe) == std::uint16_t{1});
    CHECK(turn_window_waits(*t, kMe));
    t->colonies.w8(1, kPops, 1);  // the conquered pop is not counted any more
    CHECK(next_conquered_colony(*t, kMe) == std::uint16_t{0});
    t->colonies.w8(1, kPops, 2);
    REQUIRE(apply_command(*t, rules, {.player = kMe, .order = TreatConquered{.colony = 1}}).ok());
    CHECK(next_conquered_colony(*t, kMe) == std::uint16_t{0});
    REQUIRE(apply_command(*t, rules, {.player = kMe, .order = TreatConquered{.colony = 0}}).ok());
    CHECK(!next_conquered_colony(*t, kMe));
}

TEST_CASE("turn windows: reading the windows for the empire leaves nothing that waits", "[sim][reports]") {
    constexpr int kLevel = 0x38, kStatus = 0x39, kPlace = 0x35, kEmployer = 0x3A;
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    for (int l = 0; l < t->leaders.count(); ++l) {
        t->leaders.w8(l, kEmployer, 0xFF);
        t->leaders.w8(l, kStatus, 0xFF);
        t->leaders.w16(l, kPlace, 0xFFFF);
    }
    t->leaders.w8(5, kEmployer, kMe);
    t->leaders.w8(5, kStatus, 0);
    t->leaders.w8(5, kLevel, 2);
    std::array<std::uint8_t, kSpyReportBytes> deed{1, 0, 0, 0, 0xFF, 2, 69, 0};
    t->spy_reports.assign(3, deed);
    t->num_colonies = 1;
    t->colonies.w8(0, 0, kMe);
    t->colonies.w16(0, 0x115, 0xFFFF);  // idle as well
    t->colonies.w8(0, 0x0A, 1);
    t->colonies.w32(0, 0x0C, 0x400);
    t->colonies.w8(0, 0x12F, 4);
    REQUIRE(turn_window_waits(*t, kMe));
    read_turn_windows(*t, rules, kMe);
    CHECK(!turn_window_waits(*t, kMe));
    CHECK(!next_leader_level(*t, kMe));
    CHECK(!next_spy_deed(*t, kMe));
    CHECK(!next_conquered_colony(*t, kMe));
    CHECK(!next_idle_colony(*t, kMe));
    CHECK(t->reports_done == 1);
    CHECK(t->spy_reports.size() == 3);  // the list stays until the next turn, only the empire's marks are gone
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
    for (const auto kind : {ReadReport::Kind::leader, ReadReport::Kind::spies, ReadReport::Kind::no_room}) {
        const auto same = parse_command(to_text(read(kind, 7)));
        REQUIRE(same);
        CHECK(*same == read(kind, 7));
    }
    CHECK(!parse_command("read 0 7 0"));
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

TEST_CASE("empire requests: a wish that a campaign's lock overtook is void, nobody pays (#1536)",
          "[sim][reports][diplomacy][campaign]") {
    const TurnRules rules = classic_rules();
    constexpr int kThirdOne = 2;
    for (const int message : {0x53, 0x54, 0x55, 0x56, 0x61, 0x62, 0x66, 0x67, 0x68}) {
        const bool about_third = message == 0x56 || message >= 0x66;
        for (const bool kept : {false, true}) {
            CAPTURE(message, kept);
            auto t = quiet_state();
            const int war = message <= 0x55 ? 5 : 0;
            t->players.w8(kMe, 0x627 + 1, war);
            t->players.w8(1, 0x627 + kMe, war);
            t->players.w8(kMe, 0x627 + kThirdOne, message == 0x68 ? 1 : 0);
            t->players.w8(kThirdOne, 0x627 + kMe, message == 0x68 ? 1 : 0);
            t->players.w8(1, 0x787 + kMe, kThirdOne);
            for (const int p : {static_cast<int>(kMe), 1}) {
                t->players.w32(p, 0x32, 100);
                t->players.w16(p, 0x777 + 2 * (1 - p), 60);  // the price of either side
            }
            t->players.w8(1, 0x657, message);
            if (kept) {
                lock_treaty(t->players, kMe, about_third ? kThirdOne : 1, 0x7FFFFFFFU);
            }
            const CommandResult r =
                apply_command(*t, rules, {.player = kMe, .order = AnswerEmpire{.empire = 1, .accept = true}});
            REQUIRE(r.ok());
            CHECK(r.treaty_kept == kept);
            CHECK_FALSE(next_empire_message(*t, kMe));  // the next window follows
            if (kept) {
                CHECK(r.answer == 0);
                CHECK(t->players.u32(kMe, 0x32) == 100);
                CHECK(t->players.u32(1, 0x32) == 100);
                CHECK(t->players.u8(kMe, 0x627 + 1) == war);
            } else if (message == 0x54) {
                CHECK(t->players.u32(kMe, 0x32) == 40);
                CHECK(t->players.u8(kMe, 0x627 + 1) == 3);
            }
        }
    }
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

TEST_CASE("turn windows: the arrival report, the idle colony and the colonise answer draw no random number",
          "[sim][reports][draws]") {
    // Recorded in the original (docs/re/turn-reports.md "Draws of the windows", #314): none of these windows leaves a
    // different generator state behind, so the remake's orders must not draw either.
    constexpr std::uint32_t kSeed = 0x76E3D32E;
    const TurnRules rules = classic_rules();
    auto t = quiet_state();
    t->rng.set_seed(kSeed);
    t->stars.w8(2, 0x34, 3);
    t->stars.w8(2, 0x28, 60);  // a find
    t->num_colonies = 1;
    t->colonies.w8(0, 0, kMe);
    t->colonies.w16(0, 0x115, 0xFFFF);  // idle
    REQUIRE(next_arrival_report(*t, kMe));
    REQUIRE(apply_command(*t, rules, read(ReadReport::Kind::arrival, 2)).ok());
    CHECK(t->rng.seed() == kSeed);
    REQUIRE(next_idle_colony(*t, kMe));
    read_turn_windows(*t, rules, kMe);
    CHECK(t->rng.seed() == kSeed);
    // an answer for a ship that does not wait is refused and touches nothing
    (void)apply_command(*t, rules, {.player = kMe, .order = ColoniseShip{.ship = 0, .accept = false}});
    (void)apply_command(*t, rules, {.player = kMe, .order = SettleStar{.star = 0, .planet = -1}});
    CHECK(t->rng.seed() == kSeed);
}
