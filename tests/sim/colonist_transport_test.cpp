// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sending colonists to another colony (docs/re/colony-jobs.md): the checks in the original's order, the list of
// colonists under way and the colonies of the same star, on a small hand-made state. The parity with the original is
// data-gated (commands_parity_test.cpp, order cases).
#include "openmoo2/sim/colonist_transport.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/settlers.hpp"
#include "openmoo2/sim/turn_small.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

constexpr int kPlayer = 0;
constexpr int kHome = 0, kNear = 1, kFar = 2;  // colonies: two at star 0, one at star 1
constexpr std::uint32_t kWorker = 0x200 | (1U << 7);
constexpr std::uint32_t kFarmer = 0x200;

// One human empire with three colonies on large good planets; the home colony has two farmers and two workers. The
// stars are 90 galaxy units (three parsecs) apart.
TurnState state() {
    TurnState s;
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int st = 0; st < kStarSlotCount; ++st) {
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(st, 0x42 + k, 0xFF);
        }
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    for (int sh = 0; sh < kShipSlotCount; ++sh) {
        s.ships.w8(sh, 0x63, 0xFF);
        s.ships.w8(sh, 0x64, 5);
        s.ships.w16(sh, 0x74, 0xFFFF);
    }
    s.num_players = 2;
    s.num_colonies = 3;
    s.num_stars = 2;
    s.players.w8(kPlayer, 0x28, 100);
    s.players.w8(1, 0x28, 1);
    s.players.w16(kPlayer, 0x36, 10);  // freighters
    s.stars.w16(1, 0x0F, 90);
    for (int c = 0; c < 3; ++c) {
        s.planets.w16(c, 0, static_cast<std::uint16_t>(c));
        s.planets.w8(c, 2, c == kFar ? 1 : 0);
        s.planets.w8(c, 4, 3);
        s.planets.w8(c, 5, 4);  // huge
        s.planets.w8(c, 6, 1);
        s.planets.w8(c, 8, 8);  // a good climate
        s.planets.w8(c, 0x0B, 4);
        s.stars.w16(c == kFar ? 1 : 0, 0x4A + (c == kNear ? 2 : 0), static_cast<std::uint16_t>(c));
        s.colonies.w8(c, 0, kPlayer);
        s.colonies.w16(c, 2, static_cast<std::uint16_t>(c));
        s.colonies.w8(c, 0x0A, c == kHome ? 4 : 1);
        s.colonies.w8(c, 0xE0, 0xFF);
        s.colonies.w8(c, 0xE2, 8);
        for (int k = 0; k < (c == kHome ? 4 : 1); ++k) {
            s.colonies.w32(c, 0x0C + 4 * k, c == kHome && k < 2 ? kFarmer : kWorker);
        }
        for (int k = 0; k < kQueueSlots; ++k) {
            s.colonies.w16(c, 0x115 + 2 * k, 0xFFFF);
        }
    }
    return s;
}

// The order to send colonists, and its plan without carrying it out.
Command send(int pop, int to, int job = kKeepJob, int count = 1) {
    return {.player = kPlayer,
            .order = SendColonists{.from = kHome,
                                   .pop = static_cast<std::uint8_t>(pop),
                                   .to = static_cast<std::uint16_t>(to),
                                   .job = static_cast<std::int8_t>(job),
                                   .count = static_cast<std::uint8_t>(count)}};
}

SettlePlan plan(const TurnState& s, const TurnRules& rules, int pop, int to, int job = kKeepJob) {
    return plan_send_colonists(s, rules, kPlayer, std::get<SendColonists>(send(pop, to, job).order));
}

// The 32-bit record of colonist `k`.
std::uint32_t pop_word(const TurnState& s, int c, int k) {
    return s.colonies.u32(c, 0x0C + 4 * k);
}

// True when the game's record tables are byte for byte the same.
bool same_tables(const TurnState& a, const TurnState& b) {
    return a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes() &&
           a.planets.bytes() == b.planets.bytes() && a.stars.bytes() == b.stars.bytes();
}

}  // namespace

TEST_CASE("colonists sent to another star travel with the freighters", "[commands][transport]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    const SettlePlan p = plan(s, rules, 0, kFar, 1);
    REQUIRE(p.pick_up.ok());
    CHECK(p.waiting == 2);  // both farmers, not the workers
    CHECK(p.job_changes);
    REQUIRE(p.steps.size() == 2);
    CHECK(p.steps[0] == SettleStep{.turns = 2});  // three parsecs at two per turn
    CHECK(p.steps[1] == SettleStep{.turns = 2});
    CHECK(same_tables(s, state()));  // the plan changes nothing

    const CommandResult r = apply_command(s, rules, send(0, kFar, 1, 2));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(r.production == 2);
    CHECK(s.colonies.u8(kHome, 0x0A) == 2);
    CHECK(pop_word(s, kHome, 0) == kWorker);
    CHECK(pop_word(s, kHome, 1) == kWorker);
    CHECK(s.colonies.u8(kFar, 0x0A) == 1);
    REQUIRE(s.players.i16(kPlayer, 0x40) == 2);
    // source colony 0, planet 2, race 0, two turns, job 1
    CHECK(s.players.u32(kPlayer, 0x42) == ((2U << 8) | (2U << 20) | (1U << 24)));
    CHECK(s.players.u32(kPlayer, 0x46) == s.players.u32(kPlayer, 0x42));
}

// #702: what the Remake's turn summary lists.
TEST_CASE("colonists under way are grouped by planet and turn, and the turn of arrival is kept", "[sim][transport]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    CHECK(settlers_under_way(s, kPlayer).empty());
    REQUIRE(apply_command(s, rules, send(0, kFar, 1, 2)).ok());
    const SettlerGroup far{.planet = 2, .star = 1, .colony = kFar, .count = 2, .turns = 2};
    CHECK(settlers_under_way(s, kPlayer) == std::vector{far});
    CHECK(settlers_under_way(s, 1).empty());  // nobody sees the colonists of another empire
    CHECK(settlers_under_way(s, 9).empty());

    // A third one, sent later but there earlier, comes first; a colony that is lost meanwhile has no screen to open.
    s.players.w16(kPlayer, 0x40, 3);
    s.players.w32(kPlayer, 0x4A, (1U << 8) | (1U << 20));
    s.colonies.w8(kNear, 0, 1);
    const TurnState before = s;
    const SettlerGroup near{.planet = 1, .star = 0, .colony = -1, .count = 1, .turns = 1};
    CHECK(settlers_under_way(s, kPlayer) == std::vector{near, far});
    CHECK(same_tables(s, before));

    // The figure is the turn end that brings them.
    int arrived = 0;
    const auto turn = [&] {
        arrived = 0;
        pop_transports_step(
            s, [](int, int) { return 20; },
            [&](int, int planet, int count, int, bool, SettlersLost) { arrived += planet == 2 ? count : 0; });
    };
    turn();
    CHECK(arrived == 0);
    CHECK(settlers_under_way(s, kPlayer) == std::vector{SettlerGroup{2, 1, kFar, 2, 1}});
    turn();
    CHECK(arrived == 2);
    CHECK(settlers_under_way(s, kPlayer).empty());
}

TEST_CASE("colonists under way to a planet with only an own outpost have no colony to reach (#1477)",
          "[sim][transport]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    REQUIRE(apply_command(s, rules, send(0, kFar, 1, 2)).ok());
    s.colonies.w8(kFar, 6, 1);  // the colony was lost, and an outpost stands there now
    CHECK(settlers_under_way(s, kPlayer) == std::vector{SettlerGroup{2, 1, -1, 2, 2}});
    s.colonies.w8(kFar, 6, 0);  // settled again before they arrive
    CHECK(settlers_under_way(s, kPlayer) == std::vector{SettlerGroup{2, 1, kFar, 2, 2}});
    s.colonies.w8(kFar, 6, 1);
    int lost = 0;
    for (int turn = 0; turn < 2; ++turn) {
        pop_transports_step(
            s, [](int, int) { return 20; },
            [&](int, int, int count, int, bool, SettlersLost why) {
                lost += why == SettlersLost::colony_gone ? count : 0;
            });
    }
    CHECK(lost == 2);  // the turn does what the list said
}

TEST_CASE("colonists sent to a colony of the same star are there at once", "[commands][transport]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    s.players.w16(kPlayer, 0x36, 0);  // no freighter needed
    const CommandResult r = apply_command(s, rules, send(2, kNear, kKeepJob, 1));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(r.production == 0);
    CHECK(s.colonies.u8(kHome, 0x0A) == 3);
    CHECK(pop_word(s, kHome, 2) == kWorker);  // the other worker was not sent and works
    CHECK(s.colonies.u8(kNear, 0x0A) == 2);
    CHECK((pop_word(s, kNear, 1) & 0x3FFU) == kWorker);
    CHECK(s.players.i16(kPlayer, 0x40) == 0);
}

// The list of a colony has 42 words, and no save with more people can be loaded.
TEST_CASE("settlers of another race find no room beyond the 42 people a colony can hold", "[commands][transport]") {
    constexpr int kMorePeople = 0x117 + 3, kKnown = 3, kDomes = 0x136 + 15, kHardy = 0x8B6;
    const TurnRules rules = classic_rules();
    TurnState s = state();
    s.players.w8(kPlayer, kMorePeople, kKnown);
    s.players.w8(1, kHardy, 1);  // race 1 may have 32 people there, the empire's own race 27
    s.colonies.w8(kNear, kDomes, 1);
    s.colonies.w8(kNear, 0x0A, 32);
    for (int k = 0; k < 32; ++k) {
        s.colonies.w32(kNear, 0x0C + 4 * k, kWorker | 1U);
    }
    s.colonies.w8(kHome, 0x0A, 14);
    for (int k = 0; k < 14; ++k) {
        s.colonies.w32(kHome, 0x0C + 4 * k, kWorker);
    }
    const SettlePlan p = plan(s, rules, 0, kNear);
    REQUIRE(p.steps.size() >= 11);
    CHECK_FALSE(p.steps[9].no_room);  // number 42
    CHECK(p.steps[10].no_room);
    const CommandResult r = apply_command(s, rules, send(0, kNear, kKeepJob, 11));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(s.colonies.u8(kNear, 0x0A) == 42);
    CHECK(s.colonies.u8(kHome, 0x0A) == 3);  // the last one is lost, as with every colony without room
}

TEST_CASE("what stops a colonist, in the original's order", "[commands][transport]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    const auto first = [&](int to) {
        const SettlePlan p = plan(s, rules, 0, to);
        REQUIRE(p.pick_up.ok());
        REQUIRE_FALSE(p.steps.empty());
        return p.steps.back().refusal;
    };
    SECTION("freighters: five per colonist under way, so the third of three stays") {
        s.colonies.w32(kHome, 0x0C + 8, kFarmer);
        const SettlePlan p = plan(s, rules, 0, kFar);
        REQUIRE(p.steps.size() == 3);
        CHECK(p.steps[1].refusal == SettleRefusal::none);
        CHECK(p.steps[2].refusal == SettleRefusal::no_freighters);
        const TurnState before = s;
        const CommandResult r = apply_command(s, rules, send(0, kFar, kKeepJob, 3));
        CHECK(r.refusal == CommandRefusal::cannot_settle);
        CHECK(r.message.find("too few freighters") != std::string::npos);
        CHECK(same_tables(s, before));  // all or nothing
        CHECK(apply_command(s, rules, send(0, kFar, kKeepJob, 2)).ok());
    }
    SECTION("25 colonists under way") {
        s.players.w16(kPlayer, 0x36, 1000);
        s.players.w16(kPlayer, 0x40, 25);
        CHECK(first(kFar) == SettleRefusal::too_many);
        CHECK(first(kNear) == SettleRefusal::none);
    }
    SECTION("an outpost, before the freighters") {
        s.players.w16(kPlayer, 0x36, 0);
        CHECK(first(kFar) == SettleRefusal::no_freighters);
        s.colonies.w8(kFar, 6, 1);
        CHECK(first(kFar) == SettleRefusal::target_outpost);
    }
    SECTION("a blockade where they leave stops them, one where they go only warns") {
        s.stars.w8(1, 0x2A, 1U << kPlayer);
        const SettlePlan p = plan(s, rules, 0, kFar);
        CHECK(p.steps[0].refusal == SettleRefusal::none);
        CHECK(p.steps[0].target_blockaded);
        s.stars.w8(0, 0x2A, 1U << kPlayer);
        CHECK(first(kFar) == SettleRefusal::source_blockaded);
    }
    SECTION("the events at the star and at the colony they leave") {
        s.events.w8(16, 1, 2);
        s.events.w16(16, 3, kHome);
        CHECK(first(kFar) == SettleRefusal::source_plague);
        s.events.w8(25, 1, 2);
        s.events.w16(25, 3, 0);
        CHECK(first(kFar) == SettleRefusal::source_closed);
    }
    SECTION("the last colonist and conquered ones") {
        s.colonies.w32(kHome, 0x0C, kFarmer | 0x400);
        CHECK(first(kFar) == SettleRefusal::conquered);
        s.colonies.w8(kHome, 0x0A, 1);
        CHECK(first(kFar) == SettleRefusal::last_colonist);
    }
}

TEST_CASE("colonists sent as farmers: the fields of the target count with the switch, else those they leave (#771)",
          "[commands][transport]") {
    const TurnRules none = classic_rules();
    TurnRules fixed = classic_rules();
    fixed.small.fix_settler_job_check = true;
    constexpr int kFields = 0xE0;
    constexpr int kAsFarmers = 0;
    TurnState s = state();
    // From a world without fields to one with fields.
    s.colonies.w8(kHome, kFields, 0);
    s.colonies.w8(kFar, kFields, 4);
    CHECK(plan(s, none, 2, kFar, kAsFarmers).pick_up.refusal == CommandRefusal::no_food_here);
    CHECK(plan(s, fixed, 2, kFar, kAsFarmers).pick_up.ok());
    CHECK(plan(s, fixed, 2, kFar, kAsFarmers).steps.size() == 2);
    // One field: the second one on the way finds no place; at the same star the first one stands on it already.
    for (const int target : {kFar, kNear}) {
        CAPTURE(target);
        s.colonies.w8(target, kFields, 1);
        CHECK(plan(s, fixed, 2, target, kAsFarmers).pick_up.refusal == CommandRefusal::job_full);
        CHECK(apply_command(s, fixed, send(2, target, kAsFarmers, 1)).ok());
        s = state();
        s.colonies.w8(kHome, kFields, 0);
    }
    // To a world without fields.
    s.colonies.w8(kHome, kFields, 4);
    s.colonies.w8(kFar, kFields, 0);
    CHECK(plan(s, none, 2, kFar, kAsFarmers).pick_up.ok());
    CHECK(plan(s, fixed, 2, kFar, kAsFarmers).pick_up.refusal == CommandRefusal::no_food_here);
}

TEST_CASE("colonists who farm already are asked for a field, too, when they are put onto the farmers (#1147)",
          "[commands][transport]") {
    const TurnRules none = classic_rules();
    TurnRules fixed = classic_rules();
    fixed.small.fix_settler_job_check = true;
    constexpr int kFields = 0xE0;
    constexpr int kAsFarmers = 0, kFarmers = 0;  // the first colonists of the list farm
    TurnState s = state();
    s.colonies.w8(kHome, kFields, 4);
    s.colonies.w8(kFar, kFields, 0);
    // Nothing grows there: refused with the switch. 1.31 lets them go, and they are scientists after the landing.
    CHECK(plan(s, none, kFarmers, kFar, kAsFarmers).pick_up.ok());
    CHECK(plan(s, fixed, kFarmers, kFar, kAsFarmers).pick_up.refusal == CommandRefusal::no_food_here);
    // Put down on the colony's name they keep their job, as ever.
    CHECK(plan(s, fixed, kFarmers, kFar, kKeepJob).pick_up.ok());
    // Fields for all of them: the order is the same as without the switch, and no job changes.
    s.colonies.w8(kFar, kFields, 9);
    const SettlePlan before = plan(s, none, kFarmers, kFar, kAsFarmers);
    const SettlePlan after = plan(s, fixed, kFarmers, kFar, kAsFarmers);
    CHECK(after.pick_up.ok());
    CHECK(after.steps.size() == before.steps.size());
    CHECK_FALSE(after.job_changes);
    // Fewer fields than farmers: the row is full.
    s.colonies.w8(kFar, kFields, 1);
    CHECK(before.steps.size() > 1);
    CHECK(plan(s, fixed, kFarmers, kFar, kAsFarmers).pick_up.refusal == CommandRefusal::job_full);
}

TEST_CASE("orders that cannot be given at all", "[commands][transport]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    CHECK(apply_command(s, rules, send(0, kHome)).refusal == CommandRefusal::bad_pop);
    CHECK(apply_command(s, rules, send(4, kFar)).refusal == CommandRefusal::bad_pop);
    CHECK(apply_command(s, rules, send(0, kFar, 3)).refusal == CommandRefusal::bad_pop);
    CHECK(apply_command(s, rules, send(0, kFar, kKeepJob, 0)).refusal == CommandRefusal::bad_pop);
    CHECK(apply_command(s, rules, send(0, kFar, kKeepJob, 3)).refusal == CommandRefusal::bad_pop);  // two farmers
    CHECK(apply_command(s, rules, send(0, 9)).refusal == CommandRefusal::unknown_colony);
    s.colonies.w8(kFar, 0, 1);
    CHECK(apply_command(s, rules, send(0, kFar)).refusal == CommandRefusal::not_owner);
    s.colonies.w8(kFar, 0, kPlayer);
    // The new job is checked in the colony they leave.
    s.colonies.w8(kHome, 0xE0, 0);
    CHECK(apply_command(s, rules, send(2, kFar, 0)).refusal == CommandRefusal::no_food_here);
    s.colonies.w32(kHome, 0x0C, kWorker | 8);
    CHECK(apply_command(s, rules, send(0, kFar, 2)).refusal == CommandRefusal::pop_locked);
    s.colonies.w32(kHome, 0x0C, kFarmer | 9);
    CHECK(apply_command(s, rules, send(0, kFar)).refusal == CommandRefusal::pop_locked);
}

TEST_CASE("the text form of the order that sends colonists", "[commands][transport]") {
    const Command c = send(3, 12, kKeepJob, 2);
    CHECK(to_text(c) == "send 0 0 3 12 -1 2");
    const auto back = parse_command(to_text(c));
    REQUIRE(back.has_value());
    CHECK(*back == c);
    CHECK(parse_command("send 0 0 3 12 -1").error().find("needs 6 words") != std::string::npos);
    CHECK(parse_command("send 0 0 3 12 3 2").error().find("job \"3\"") != std::string::npos);
}
