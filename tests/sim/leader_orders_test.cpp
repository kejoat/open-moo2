// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's leader orders (docs/re/leaders-screen.md "Actions", #247) on a small hand-made state: what each step
// changes, the travel times, the refusals and the text form. The parity with the original's saves is the data-gated
// commands_parity_test.cpp.
#include "openmoo2/sim/leader_orders.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/rule_fixes.hpp"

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

constexpr int kOfficer = 3, kOfficer2 = 4, kGovernor = 10, kGovernor2 = 11, kOffer = 12, kForeign = 20;

// Fills one leader record.
void leader(TurnState& s, int lid, int kind, int status, int employer, int place, int timer = 0) {
    s.leaders.w8(lid, 0x23, kind);
    s.leaders.w16(lid, 0x32, 2);  // hire value
    s.leaders.w16(lid, 0x35, place);
    s.leaders.w8(lid, 0x37, timer);
    s.leaders.w8(lid, 0x39, status);
    s.leaders.w8(lid, 0x3A, employer);
}

// Empire 0 with colonies at the stars 0 (capital) and 1; the ships 0 (at home), 1 and 2 (at star 1), 3 (a support
// ship at home) and 4 (foreign).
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
        s.leaders.w8(l, 0x39, 0xFF);
        s.leaders.w8(l, 0x3A, 0xFF);
        s.leaders.w16(l, 0x35, 0xFFFF);
    }
    for (int sh = 0; sh < kShipSlotCount; ++sh) {
        s.ships.w8(sh, 0x63, 0xFF);
        s.ships.w8(sh, 0x64, 5);
        s.ships.w16(sh, 0x74, 0xFFFF);
    }
    s.num_players = 2;
    s.num_colonies = 0;
    s.num_ships = 5;
    s.num_stars = 3;
    s.num_planets = 2;
    s.players.w8(0, 0x28, 100);
    s.players.w8(1, 0x28, 1);
    s.players.w32(0, 0x32, 1000);
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x5A1, 0xFF);
    }
    for (int st = 0; st < 3; ++st) {
        s.stars.w16(st, 0x0F, 100 * (st + 1));
        s.stars.w16(st, 0x11, 50);
    }
    s.stars.w8(0, 0x38, 1);
    s.stars.w8(1, 0x38, 1);
    for (int sh = 0; sh < 5; ++sh) {
        const int star = sh == 1 || sh == 2 ? 1 : 0;
        s.ships.w8(sh, 0x63, sh == 4 ? 1 : 0);
        s.ships.w8(sh, 0x64, 0);
        s.ships.w16(sh, 0x65, star);
        s.ships.w16(sh, 0x67, 100 * (star + 1));
        s.ships.w16(sh, 0x69, 50);
    }
    s.ships.w8(3, 0x11, 1);
    leader(s, kOfficer, 0, 0, 0, 0xFFFF);
    leader(s, kOfficer2, 0, 1, 0, 1, 3);
    s.ships.w16(1, 0x74, kOfficer2);
    leader(s, kGovernor, 1, 0, 0, 0xFFFF);
    leader(s, kGovernor2, 1, 1, 0, 1, 2);
    s.stars.w8(1, 0x42, kGovernor2);
    leader(s, kOffer, 1, 4, 0, 0xFFFF, 7);
    leader(s, kForeign, 0, 0, 1, 0xFFFF);
    return s;
}

// The command with the given steps, and an assign step.
Command orders(std::vector<LeaderStep> steps) {
    return {.player = 0, .order = LeaderOrders{.steps = std::move(steps)}};
}

LeaderStep assign(int lid, int target) {
    return {LeaderAction::assign, static_cast<std::uint8_t>(lid), static_cast<std::uint16_t>(target)};
}

// True when the game's record tables are byte for byte the same.
bool same_tables(const TurnState& a, const TurnState& b) {
    return a.leaders.bytes() == b.leaders.bytes() && a.ships.bytes() == b.ships.bytes() &&
           a.stars.bytes() == b.stars.bytes() && a.players.bytes() == b.players.bytes();
}

}  // namespace

TEST_CASE("leader orders: hiring pays the price and the leader waits in the pool", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    const auto r = apply_command(s, rules, orders({{LeaderAction::hire, kOffer}}));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(r.bc > 0);
    CHECK(s.players.u32(0, 0x32) == 1000U - static_cast<unsigned>(r.bc));
    CHECK(s.leaders.u8(kOffer, 0x39) == 0);
    CHECK(s.leaders.u8(kOffer, 0x37) == 0);

    TurnState poor = state();
    poor.players.w32(0, 0x32, r.bc - 1);
    const TurnState before = poor;
    const auto no = apply_command(poor, rules, orders({{LeaderAction::hire, kOffer}}));
    CHECK(no.refusal == CommandRefusal::cannot_afford);
    CHECK(no.bc == 1);
    CHECK(same_tables(poor, before));
}

TEST_CASE("leader orders: travel times follow the state at opening", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    const TurnState s = state();
    const LeaderVisit v = open_leader_visit(s, 0);
    const auto turns = [&](int lid, int target) { return leader_travel_turns(s, rules.leaders, v, 0, lid, target); };
    CHECK(turns(kOfficer, 0) == 0);   // from the pool to a ship at the capital
    CHECK(turns(kOfficer, 1) == 5);   // elsewhere
    CHECK(turns(kOfficer2, 2) == 3);  // another ship at the place it travels to
    CHECK(turns(kOfficer2, 0) == 5);  // at work: the capital is not near
    CHECK(turns(kGovernor, 0) == 0);
    CHECK(turns(kGovernor, 1) == 5);
    CHECK(turns(kGovernor2, 1) == 2);
    CHECK(turns(kGovernor2, 0) == 5);
}

TEST_CASE("leader orders: without a home world a ship between the stars is not at home (#2665)",
          "[leaders][commands]") {
    TurnState s = state();
    s.players.w16(0, 0x29, 0xFFFF);
    s.ships.w8(0, 0x64, 1);   // on the way ...
    s.ships.w16(0, 0x67, 7);  // ... and at no star's place
    TurnRules rules = classic_rules();
    const auto turns = [&] { return leader_travel_turns(s, rules.leaders, open_leader_visit(s, 0), 0, kOfficer, 0); };
    CHECK(turns() == 0);  // Classic: "no home world" meets "no star here"
    use_whole_numbers(rules);
    CHECK(turns() == 5);
    REQUIRE(apply_command(s, rules, orders({assign(kOfficer, 0)})).ok());
    CHECK(s.leaders.u8(kOfficer, 0x37) == 5);
}

TEST_CASE("leader orders: assigning frees the old post and pools its holder", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    REQUIRE(apply_command(s, rules, orders({assign(kGovernor, 1), assign(kOfficer, 1)})).ok());
    CHECK(s.leaders.u8(kGovernor, 0x39) == 1);
    CHECK(s.leaders.i16(kGovernor, 0x35) == 1);
    CHECK(s.leaders.u8(kGovernor, 0x37) == 5);
    CHECK(s.stars.u8(1, 0x42) == kGovernor);
    CHECK(s.leaders.u8(kGovernor2, 0x39) == 0);
    CHECK(s.leaders.i16(kGovernor2, 0x35) == -1);
    CHECK(s.ships.i16(1, 0x74) == kOfficer);
    CHECK(s.leaders.u8(kOfficer2, 0x39) == 0);

    // Away and back in one visit: nothing is lost.
    TurnState back = state();
    const TurnState before = back;
    REQUIRE(apply_command(back, rules, orders({assign(kGovernor2, 0), assign(kGovernor2, 1)})).ok());
    CHECK(back.leaders.bytes() == before.leaders.bytes());
    CHECK(back.stars.bytes() == before.stars.bytes());
}

TEST_CASE("leader orders: the pool is left when the screen closes", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState open = state();
    REQUIRE(run_leader_steps(open, rules, 0, {{LeaderAction::pool, kGovernor2}}, false).ok());
    CHECK(open.leaders.u8(kGovernor2, 0x39) == 2);
    CHECK(open.leaders.u8(kGovernor2, 0x37) == 2);  // the timer stays until the screen closes
    CHECK(open.stars.u8(1, 0x42) == 0xFF);

    TurnState s = state();
    REQUIRE(apply_command(s, rules, orders({{LeaderAction::pool, kGovernor2}, {LeaderAction::pool, kOfficer2}})).ok());
    CHECK(s.leaders.u8(kGovernor2, 0x39) == 0);
    CHECK(s.leaders.u8(kGovernor2, 0x37) == 0);
    CHECK(s.leaders.i16(kGovernor2, 0x35) == -1);
    CHECK(s.ships.i16(1, 0x74) == -1);
}

TEST_CASE("leader orders: dismissing frees the leader for other empires", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    REQUIRE(
        apply_command(s, rules, orders({{LeaderAction::dismiss, kOfficer2}, {LeaderAction::dismiss, kOffer}})).ok());
    for (const int lid : {kOfficer2, kOffer}) {
        CHECK(s.leaders.u8(lid, 0x39) == 0xFF);
        CHECK(s.leaders.u8(lid, 0x3A) == 0xFF);
        CHECK(s.leaders.i16(lid, 0x35) == -1);
    }
    CHECK(s.ships.i16(1, 0x74) == -1);
    CHECK(s.players.u32(0, 0x32) == 1000);
}

TEST_CASE("leader orders: a visit without an order recalculates the empire", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    const auto leaders = s.leaders.bytes();
    const auto treasury = s.players.u32(0, 0x32);
    s.players.w16(0, 0xAC, 777);  // the sum the empire's calculation writes
    REQUIRE(apply_command(s, rules, orders({})).ok());
    CHECK(s.players.i16(0, 0xAC) != 777);
    CHECK(s.leaders.bytes() == leaders);
    CHECK(s.players.u32(0, 0x32) == treasury);
}

TEST_CASE("leader orders: impossible steps refuse the whole order", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    const auto refusal = [&](std::vector<LeaderStep> steps) {
        TurnState s = state();
        const TurnState before = s;
        const auto r = apply_command(s, rules, orders(std::move(steps)));
        CHECK(same_tables(s, before));
        CHECK_FALSE(r.message.empty());
        return r.refusal;
    };
    CHECK(refusal({{LeaderAction::pool, kForeign}}) == CommandRefusal::bad_leader);
    CHECK(refusal({{LeaderAction::dismiss, 30}}) == CommandRefusal::bad_leader);
    CHECK(refusal({{LeaderAction::hire, kOfficer}}) == CommandRefusal::not_possible);
    CHECK(refusal({{LeaderAction::pool, kOffer}}) == CommandRefusal::not_possible);
    CHECK(refusal({assign(kOffer, 0)}) == CommandRefusal::not_possible);
    CHECK(refusal({assign(kOfficer, 3)}) == CommandRefusal::bad_ship);  // support ship
    CHECK(refusal({assign(kOfficer, 4)}) == CommandRefusal::bad_ship);  // foreign
    CHECK(refusal({assign(kOfficer, 9)}) == CommandRefusal::bad_ship);
    CHECK(refusal({assign(kGovernor, 2)}) == CommandRefusal::bad_star);  // no colony there
    CHECK(refusal({assign(kGovernor2, 1)}) == CommandRefusal::not_possible);
    // A good step before the bad one leaves no trace either.
    CHECK(refusal({{LeaderAction::hire, kOffer}, assign(kGovernor, 2)}) == CommandRefusal::bad_star);
}

TEST_CASE("leader gifts: what is named before the hire is what the hire gives (#704)", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    constexpr int kApps = 0x117, kKnown = 3, kGift = 0x2E, kRace13 = 0x34;
    const auto techs = [](const LeaderGifts& g) {
        std::vector<std::pair<int, bool>> out;
        for (const LeaderGift& t : g.techs) {
            out.emplace_back(t.tech, t.known);
        }
        return out;
    };
    TurnState s = state();
    CHECK(leader_gifts(s, rules, 0, kOffer).empty());
    s.leaders.w8(kOffer, kGift, 6);
    s.leaders.w8(kOffer, kGift + 1, 7);
    s.leaders.w8(kOffer, kGift + 2, kRace13);
    s.players.w8(0, kApps + 7, kKnown);
    s.players.w8(1, kApps + 6, kKnown);  // what another empire knows changes nothing

    // Without the invaders their technology is never had: nothing is promised.
    CHECK(techs(leader_gifts(s, rules, 0, kOffer)) == std::vector<std::pair<int, bool>>{{6, false}, {7, true}});
    s.options.invader_attacks = 1;
    const LeaderGifts all = leader_gifts(s, rules, 0, kOffer);
    CHECK(techs(all) == std::vector<std::pair<int, bool>>{{6, false}, {7, true}, {kRace13, false}});
    CHECK_FALSE(all.government.has_value());

    for (const int invaders : {0, 1}) {
        TurnState hired = s;
        hired.options.invader_attacks = invaders;
        const LeaderGifts told = leader_gifts(hired, rules, 0, kOffer);
        const TurnState before = hired;
        CHECK(same_tables(hired, before));  // only a look
        REQUIRE(apply_command(hired, rules, orders({{LeaderAction::hire, kOffer}})).ok());
        for (int tech = 1; tech < 212; ++tech) {
            const bool gained =
                hired.players.u8(0, kApps + tech) == kKnown && before.players.u8(0, kApps + tech) != kKnown;
            const bool named =
                std::ranges::find(told.techs, LeaderGift{static_cast<std::uint8_t>(tech), false}) != told.techs.end();
            CAPTURE(invaders, tech);
            CHECK(gained == named);
        }
        CHECK(std::ranges::all_of(leader_gifts(hired, rules, 0, kOffer).techs, &LeaderGift::known));
    }
    CHECK(leader_gifts(s, rules, 0, -1).empty());
    CHECK(leader_gifts(s, rules, 0, kLeaderSlotCount).empty());
    CHECK(leader_gifts(s, rules, 7, kOffer).empty());  // no such empire in this game
}

TEST_CASE("leader gifts: one leader brings the next government, once (#704)", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    constexpr int kGovernment = 0x89F;
    const int bringer = rules.leaders.gov_gift_leader;
    for (int government = 0; government < 8; ++government) {
        CAPTURE(government);
        TurnState s = state();
        leader(s, bringer, 1, 4, 0, 0xFFFF);
        s.players.w8(0, kGovernment, government);
        const LeaderGifts told = leader_gifts(s, rules, 0, bringer);
        CHECK(told.techs.empty());
        CHECK(told.government.has_value() == (government % 2 == 0));
        REQUIRE(apply_command(s, rules, orders({{LeaderAction::hire, static_cast<std::uint8_t>(bringer)}})).ok());
        CHECK(s.players.u8(0, kGovernment) == told.government.value_or(static_cast<std::uint8_t>(government)));
    }
}

TEST_CASE("leader orders: an officer with the lore skill shows the owners of all stars at once (#235)",
          "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    s.num_planets = 3;
    s.num_colonies = 3;
    s.planets.w16(2, 0, 2);  // a colony of an empire nobody has met, at star 2
    s.planets.w8(2, 2, 2);
    s.stars.w16(2, 0x4A, 2);
    s.colonies.w8(2, 0, 1);
    s.colonies.w16(2, 2, 2);
    s.stars.w8(2, 0x14, 0xFF);
    leader(s, 15, 0, 0xFF, 0, 0xFFFF);
    s.players.w8(0, 0x5A1, 15);

    TurnState plain = s;
    REQUIRE(apply_command(plain, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = true}}).ok());
    CHECK(plain.stars.u8(2, 0x14) == 0xFF);

    s.leaders.w32(15, 0x2A, 0x10);
    REQUIRE(apply_command(s, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = true}}).ok());
    CHECK(s.players.u8(0, 0xE75) == 1);
    CHECK(s.stars.u8(2, 0x14) == 1);
}

TEST_CASE("leader orders: the answer to an offer after the turn", "[leaders][commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = state();
    CHECK_FALSE(pending_leader_offer(s, 0).has_value());
    CHECK(apply_command(s, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = true}}).refusal ==
          CommandRefusal::not_possible);
    leader(s, 15, 1, 0xFF, 0, 0xFFFF);
    s.players.w8(0, 0x5A1, 15);
    CHECK(pending_leader_offer(s, 0) == 15);

    TurnState no = s;
    REQUIRE(apply_command(no, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = false}}).ok());
    CHECK(no.leaders.u8(15, 0x39) == 4);
    CHECK(no.players.u8(0, 0x5A1) == 0xFF);
    CHECK(no.players.u32(0, 0x32) == 1000);

    TurnState yes = s;
    const auto r = apply_command(yes, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = true}});
    REQUIRE(r.ok());
    CHECK(yes.leaders.u8(15, 0x39) == 0);
    CHECK(yes.players.marks().empty());
    CHECK(yes.players.u8(0, 0x5A1) == 0xFF);
    CHECK(yes.players.u32(0, 0x32) == 1000U - static_cast<unsigned>(r.bc));

    // The popup draws one number for each colony of an empire without a capitol, none with one (#291).
    TurnState homeless = s;
    homeless.num_colonies = 4;
    for (const int c : {0, 2, 3}) {
        homeless.colonies.w8(c, 0, 0);
    }
    TurnState at_home = homeless;
    at_home.colonies.w8(3, 0x13F, 1);
    Rng expected = homeless.rng;
    REQUIRE(apply_command(at_home, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = false}}).ok());
    CHECK(at_home.rng.seed() == expected.seed());
    REQUIRE(apply_command(homeless, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = false}}).ok());
    for (const std::uint32_t n : {1U, 2U, 3U}) {
        (void)expected.rnd(n);
    }
    CHECK(homeless.rng.seed() == expected.seed());

    // The same box on the leaders screen draws at every opening, whatever the answer; Classic says so (#1399).
    TurnState asked = s;
    asked.num_colonies = 4;
    for (const int c : {0, 2, 3}) {
        asked.colonies.w8(c, 0, 0);
    }
    TurnState seated = asked;
    seated.colonies.w8(3, 0x13F, 1);
    TurnState plain = asked;
    Rng after = asked.rng;
    REQUIRE(apply_command(asked, rules, orders({{LeaderAction::ask, kOffer}, {LeaderAction::ask, kOffer}})).ok());
    for (const std::uint32_t n : {1U, 2U, 3U, 1U, 2U, 3U}) {
        (void)after.rnd(n);
    }
    CHECK(asked.rng.seed() == after.seed());
    CHECK(asked.leaders.u8(kOffer, 0x39) == 4);  // looking hires nobody
    REQUIRE(apply_command(seated, rules, orders({{LeaderAction::ask, kOffer}})).ok());
    CHECK(seated.rng.seed() == plain.rng.seed());
    // The Remake sends no such step: a hire alone draws nothing, as its recordings have it.
    const std::uint32_t before = plain.rng.seed();
    REQUIRE(apply_command(plain, rules, orders({{LeaderAction::hire, kOffer}})).ok());
    CHECK(plain.rng.seed() == before);
    CHECK(apply_command(s, rules, orders({{LeaderAction::ask, kOfficer}})).refusal == CommandRefusal::not_possible);

    TurnState poor = s;
    poor.players.w32(0, 0x32, 0);
    CHECK(apply_command(poor, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = true}}).refusal ==
          CommandRefusal::cannot_afford);
}

TEST_CASE("leader orders: a hero who takes the last place sends the waiting offer away (#1155)", "[leaders][fixes]") {
    constexpr int kThird = 13, kHero = 14, kWaiting = 15, kStar = 2;
    const auto found = [&](bool fix, int own) {
        TurnRules rules = classic_rules();
        rules.leaders.fix_discovery_first = fix;
        TurnState s = state();
        leader(s, kOffer, 1, 0xFF, 0xFF, 0xFFFF);
        if (own == 3) {  // with the two of the state: the hero takes the last place
            leader(s, kThird, 1, 0, 0, 0xFFFF);
        }
        leader(s, kHero, 1, 5, 0xFF, kStar);
        leader(s, kWaiting, 1, 0xFF, 0, 0xFFFF);
        s.leaders.w16(kWaiting, 0x24, 0);
        s.players.w8(0, 0x5A1, kWaiting);
        LeaderState ls;
        ls.leaders = s.leaders;
        ls.players = s.players;
        ls.stars = s.stars;
        ls.ships = s.ships;
        ls.num_players = s.num_players;
        ls.num_stars = s.num_stars;
        CHECK(Leaders(ls, rules.leaders).rescue_marooned(kStar, 0));
        CHECK(ls.leaders.u8(kHero, 0x3A) == 0);
        CHECK(ls.leaders.u8(kHero, 0x39) == 0);
        CHECK(ls.leaders.u16(kWaiting, 0x24) == (fix && own == 3 ? rules.leaders.level_start[1] : 0));
        return std::pair{ls.players.u8(0, 0x5A1), ls.leaders.u8(kWaiting, 0x3A)};
    };
    CHECK(found(true, 3) == std::pair{0xFF, 0xFF});        // nobody asks, and he can be offered again later
    CHECK(found(true, 2) == std::pair{kWaiting + 0, 0});   // a place is left: he is asked for
    CHECK(found(false, 3) == std::pair{kWaiting + 0, 0});  // 1.31 asks before the discovery, its routine knows nothing
}

TEST_CASE("leader orders: the text form round-trips and names what does not fit", "[leaders][commands]") {
    const Command c = orders({{LeaderAction::hire, 12},
                              {LeaderAction::pool, 3},
                              assign(10, 7),
                              {LeaderAction::dismiss, 4},
                              {LeaderAction::ask, 12}});
    CHECK(to_text(c) == "leaders 0 hire 12 pool 3 assign 10 7 dismiss 4 ask 12");
    const Command offer{.player = 1, .order = AnswerLeaderOffer{.accept = true}};
    CHECK(to_text(offer) == "leader-offer 1 1");
    // A game can have 13 empires.
    Command last = c;
    last.player = kMostEmpires - 1;
    const Command last_offer{.player = kMostEmpires - 1, .order = AnswerLeaderOffer{.accept = false}};
    for (const Command& k : {c, offer, last, last_offer}) {
        const auto back = parse_command(to_text(k));
        REQUIRE(back.has_value());
        CHECK(*back == k);
    }
    const auto look = parse_command("leaders 0");  // a visit without an order: only the empire is recalculated
    REQUIRE(look.has_value());
    CHECK(to_text(*look) == "leaders 0");
    CHECK(parse_command("leaders").error().find("needs more words") != std::string::npos);
    CHECK(parse_command("leader-offer 0").error().find("needs more words") != std::string::npos);
    CHECK(parse_command("leaders 0 fire 3").error().find("\"fire\"") != std::string::npos);
    CHECK(parse_command("leaders 0 assign 3").error().find("needs 2") != std::string::npos);
    CHECK(parse_command("leaders 0 hire 67").error().find("leader \"67\"") != std::string::npos);
    CHECK(parse_command("leader-offer 0 2").error().find("answer \"2\"") != std::string::npos);
}

namespace {

// Empire 0 with `serving` colony leaders in service and record 15 waiting for its answer.
TurnState crowded(int serving) {
    TurnState s = state();
    constexpr std::array<int, 4> kGovernors{kGovernor, kGovernor2, 13, 14};
    s.leaders.w8(kGovernor, 0x39, 0xFF);
    s.leaders.w8(kGovernor, 0x3A, 0xFF);
    s.leaders.w8(kGovernor2, 0x39, 0xFF);
    s.leaders.w8(kGovernor2, 0x3A, 0xFF);
    s.stars.w8(1, 0x42, 0xFF);
    for (int k = 0; k < serving; ++k) {
        leader(s, kGovernors[static_cast<std::size_t>(k)], 1, 0, 0, 0xFFFF);
    }
    leader(s, 15, 1, 0xFF, 0, 0xFFFF);
    s.players.w8(0, 0x5A1, 15);
    return s;
}

}  // namespace

TEST_CASE("leader orders: with numbers of its own nobody pays for a leader who has no place (#2117)",
          "[leaders][commands]") {
    TurnRules rules = classic_rules();
    rules.leaders.stop_sums = true;
    for (const bool accept : {true, false}) {
        CAPTURE(accept);
        TurnState s = crowded(4);
        const auto r = apply_command(s, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = accept}});
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(r.bc == 0);
        CHECK(s.players.u32(0, 0x32) == 1000);
        CHECK(s.players.u8(0, 0x5A1) == 0xFF);
        CHECK(s.leaders.u8(15, 0x39) == 0xFF);
        CHECK(s.leaders.u8(15, 0x3A) == 0xFF);  // free for a later offer
    }
    // The offer on the list cannot be hired either.
    TurnState full = crowded(4);
    const TurnState before = full;
    CHECK(apply_command(full, rules, orders({{LeaderAction::hire, kOffer}})).refusal == CommandRefusal::not_possible);
    CHECK(same_tables(full, before));
    // With one place free the older offer goes and the hire works.
    TurnState room = crowded(3);
    const auto r = apply_command(room, rules, {.player = 0, .order = AnswerLeaderOffer{.accept = true}});
    REQUIRE(r.ok());
    CHECK(r.bc > 0);
    CHECK(room.leaders.u8(15, 0x39) == 0);
    CHECK(room.leaders.u8(kOffer, 0x3A) == 0xFF);
    // With the shipped numbers the original stays: the price is paid and nobody joins (docs/re/leaders.md, section 4).
    TurnState shipped = crowded(4);
    shipped.leaders.w8(kOffer, 0x39, 0xFF);
    shipped.leaders.w8(kOffer, 0x3A, 0xFF);
    const auto paid =
        apply_command(shipped, classic_rules(), {.player = 0, .order = AnswerLeaderOffer{.accept = true}});
    REQUIRE(paid.ok());
    CHECK(paid.bc > 0);
    CHECK(shipped.leaders.u8(15, 0x39) == 0xFF);
}

TEST_CASE("leader orders: with numbers of its own hiring from a long list sends nobody away (#2117)",
          "[leaders][commands]") {
    TurnRules rules = classic_rules();
    rules.leaders.stop_sums = true;
    TurnState s = state();
    s.leaders.w8(kGovernor, 0x39, 0xFF);
    s.leaders.w8(kGovernor, 0x3A, 0xFF);
    s.leaders.w8(kGovernor2, 0x39, 0xFF);
    s.leaders.w8(kGovernor2, 0x3A, 0xFF);
    s.stars.w8(1, 0x42, 0xFF);
    // Six colony leaders on offer since a turn, as an older game with a mod's many start offers holds them.
    constexpr std::array<int, 6> kListed{kOffer, 13, 14, 15, 16, 17};
    for (const int lid : kListed) {
        leader(s, lid, 1, 4, 0, 0xFFFF, 1);
    }
    const auto r = apply_command(s, rules, orders({{LeaderAction::hire, kOffer}}));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(s.leaders.u8(kOffer, 0x39) == 0);
    for (const int lid : kListed) {
        CAPTURE(lid);
        CHECK(s.leaders.u8(lid, 0x3A) == 0);
    }
}

TEST_CASE("leader rules: a computer empire with no place pays nothing and lets the leader go (#2117)", "[leaders]") {
    LeaderRules rules = classic_rules().leaders;
    rules.stop_sums = true;
    TurnState t = crowded(4);
    LeaderState s;
    s.leaders = t.leaders;
    s.players = t.players;
    s.ships = t.ships;
    s.stars = t.stars;
    s.num_players = 1;
    s.players.w8(0, 0x28, 1);      // the computer's
    s.leaders.w8(15, 0x27, 0x03);  // a skill it wants
    Leaders(s, rules).ai_offers();
    CHECK(s.players.u32(0, 0x32) == 1000);
    CHECK(s.leaders.u8(15, 0x3A) == 0xFF);
    CHECK(s.players.u8(0, 0x5A1) == 0xFF);
    // A person who was not asked: the turn frees the leader.
    s.players.w8(0, 0x28, 100);
    s.players.w8(0, 0x5A1, 15);
    s.leaders.w8(15, 0x3A, 0);
    Leaders(s, rules).ai_offers();
    CHECK(s.leaders.u8(15, 0x3A) == 0xFF);
    CHECK(s.players.u8(0, 0x5A1) == 0xFF);
}

TEST_CASE("leader rules: a start with many offers stays within the places of the screen (#2117)", "[leaders]") {
    LeaderRules rules = classic_rules().leaders;
    rules.offers_per_empire = 9;
    LeaderState s;
    s.num_players = 2;
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        s.leaders.w8(lid, 0x23, lid % 3 == 0 ? 0 : 1);
        s.leaders.w8(lid, 0x39, 0xFF);
        s.leaders.w8(lid, 0x3A, 0xFF);
    }
    s.rng.set_seed(7);
    Leaders leaders(s, rules);
    leaders.initial_offers();
    for (int p = 0; p < 2; ++p) {
        CAPTURE(p);
        CHECK(leaders.count_kind(p, 0) <= 4);
        CHECK(leaders.count_kind(p, 1) <= 4);
        CHECK(leaders.count_kind(p, 0) + leaders.count_kind(p, 1) == 8);
    }
}

TEST_CASE("leader rules: with numbers of its own the price and the hero's discount stop at 32767 (#2117)",
          "[leaders]") {
    LeaderRules rules = classic_rules().leaders;
    rules.cost_scale = 1000;
    rules.hero_value_a = 10000;
    rules.hero_divisor = 1;
    rules.stop_sums = true;
    LeaderState s;
    s.leaders.w16(0, 0x32, 100);  // hire value
    s.leaders.w8(0, 0x3A, 0xFF);
    const Leaders price(s, rules);
    CHECK(price.officer_cost(0, 0) == 32767);
    s.leaders.w8(1, 0x3A, 0);  // a famous hero of empire 0 at the top
    s.leaders.w8(1, 0x39, 0);
    s.leaders.w16(1, 0x24, 30000);
    s.leaders.w32(1, 0x26, 0x40);
    CHECK(price.famous_bonus(0) == 32767);
}
