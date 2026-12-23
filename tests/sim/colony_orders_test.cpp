// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A building sold and colonists put down where not all fit (docs/re/colony-jobs.md, docs/re/colony-screen.md, #245)
// on a small hand-made state: two colonies at two stars and one at the first star's second planet.
#include "openmoo2/sim/colony_orders.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"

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

constexpr std::uint16_t kHome = 0;
constexpr std::uint16_t kNeighbour = 1;  // the same star
constexpr std::uint16_t kFar = 2;        // another star
constexpr std::uint32_t kWorks = 0x200;
constexpr std::uint32_t kWorker = 1U << 7;
constexpr std::uint32_t kScientist = 2U << 7;

// Every colony: colony k on planet k, star 0, 0, 1; planets of medium size that grow food.
TurnState three_colonies() {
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
    s.num_players = 2;
    s.num_colonies = 3;
    s.num_stars = 2;
    s.stardate = 35120;
    s.players.w8(0, 0x28, 100);
    s.players.w8(1, 0x28, 1);
    s.players.w32(0, 0x32, 1000);
    s.players.w16(0, 0x36, 20);    // free freighters
    s.players.w8(0, 0x5A0, 2);     // their speed
    s.stars.w16(1, 0x0F, 30 * 5);  // five parsecs away
    for (int c = 0; c < 3; ++c) {
        const int star = c == kFar ? 1 : 0;
        s.stars.w16(star, 0x4A + (c == kNeighbour ? 2 : 0), static_cast<std::uint16_t>(c));
        s.planets.w16(c, 0, static_cast<std::uint16_t>(c));
        s.planets.w8(c, 2, static_cast<std::uint8_t>(star));
        s.planets.w8(c, 4, 3);
        s.planets.w8(c, 5, 2);
        s.planets.w8(c, 6, 1);
        s.planets.w8(c, 8, 8);
        s.colonies.w8(c, 0, 0);
        s.colonies.w16(c, 2, static_cast<std::uint16_t>(c));
        s.colonies.w8(c, 0xE0, 5);  // fields for five farmers
        s.colonies.w8(c, 0xE2, 8);
        for (int k = 0; k < kQueueSlots; ++k) {
            s.colonies.w16(c, 0x115 + 2 * k, 0xFFFF);
        }
    }
    s.colonies.w8(kHome, 0x0A, 5);
    for (int k = 0; k < 5; ++k) {  // three workers, two scientists
        s.colonies.w32(kHome, 0x0C + 4 * k, kWorks | (k < 3 ? kWorker : kScientist));
    }
    s.colonies.w8(kNeighbour, 0x0A, 1);
    s.colonies.w32(kNeighbour, 0x0C, kWorks);
    s.colonies.w8(kFar, 0x0A, 1);
    s.colonies.w32(kFar, 0x0C, kWorks);
    return s;
}

// A command of a player, a colonist's record and a comparison of all tables.
template <typename Order>
Command order(Order o, int player = 0) {
    return {.player = static_cast<PlayerId>(player), .order = o};
}

std::uint32_t pop(const TurnState& s, int colony, int k) {
    return s.colonies.u32(colony, 0x0C + 4 * k);
}

bool same(const TurnState& a, const TurnState& b) {
    return a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes() &&
           a.planets.bytes() == b.planets.bytes() && a.stars.bytes() == b.stars.bytes() && a.rng.seed() == b.rng.seed();
}

}  // namespace

TEST_CASE("colony orders: the text form of a sale", "[commands][colony]") {
    const Command c = order(SellBuilding{.colony = 2, .building = 17});
    CHECK(to_text(c) == "sell 0 2 17");
    const auto back = parse_command("sell 0 2 17");
    REQUIRE(back.has_value());
    CHECK(*back == c);
    CHECK_FALSE(parse_command("sell 0 2 49").has_value());
    CHECK_FALSE(parse_command("sell 0 2").has_value());
}

TEST_CASE("colony orders: only as many farmers as there are fields", "[commands][colony]") {
    const TurnRules rules = classic_rules();
    TurnState s = three_colonies();
    const auto farm = order(MoveColonists{.colony = kHome, .pop = 1, .job = 0});
    SECTION("one of two fits: the other one works on as before") {
        s.colonies.w8(kHome, 0xE0, 1);
        const auto r = apply_command(s, rules, farm);
        REQUIRE(r.ok());
        CHECK(r.rest == CommandRefusal::job_full);
        CHECK(pop(s, kHome, 1) == kWorks);
        CHECK(pop(s, kHome, 2) == (kWorks | kWorker));
    }
    SECTION("nobody fits: refused, nothing changes") {
        s.colonies.w8(kHome, 0xE0, 1);
        s.colonies.w32(kHome, 0x0C, kWorks);
        const TurnState before = s;
        CHECK(apply_command(s, rules, farm).refusal == CommandRefusal::job_full);
        CHECK(same(s, before));
    }
    SECTION("all fit") {
        const auto r = apply_command(s, rules, farm);
        REQUIRE(r.ok());
        CHECK(r.rest == CommandRefusal::none);
        CHECK(pop(s, kHome, 2) == kWorks);
    }
}

TEST_CASE("colony orders: a building is sold for half its price, one per turn", "[commands][colony]") {
    const TurnRules rules = classic_rules();
    TurnState s = three_colonies();
    constexpr std::uint8_t kFirst = 22;
    constexpr std::uint8_t kSecond = 4;
    s.colonies.w8(kHome, 0x136 + kFirst, 1);
    s.colonies.w8(kHome, 0x136 + kSecond, 1);
    const std::uint32_t seed = s.rng.seed();
    const auto sell = [](int building) {
        return order(SellBuilding{.colony = kHome, .building = static_cast<std::uint8_t>(building)});
    };
    const auto r = apply_command(s, rules, sell(kFirst));
    REQUIRE(r.ok());
    CHECK(r.bc == rules.economy.building_cost[kFirst] / 2);
    CHECK(r.bc == building_refund(rules, kFirst));
    CHECK(s.players.u32(0, 0x32) == 1000U + static_cast<std::uint32_t>(r.bc));
    CHECK(s.colonies.u8(kHome, 0x136 + kFirst) == 0);
    CHECK(s.colonies.u16(kHome, 0x167) == 35120);
    CHECK(s.rng.seed() == seed);

    const TurnState before = s;
    CHECK(apply_command(s, rules, sell(kSecond)).refusal == CommandRefusal::already_sold);
    CHECK(same(s, before));
    s.stardate += 10;
    CHECK(apply_command(s, rules, sell(kFirst)).refusal == CommandRefusal::item_not_available);
    CHECK(apply_command(s, rules, sell(9)).refusal == CommandRefusal::bad_item);
    CHECK(apply_command(s, rules, sell(kSecond)).ok());
}

TEST_CASE("colony orders: what happens to conquered people", "[commands][colony]") {
    const TurnRules rules = classic_rules();
    TurnState s = three_colonies();
    constexpr int kChoice = 0x12F;
    constexpr int kGovernment = 0x89F;
    const auto treat = [](bool annihilate) { return order(TreatConquered{.colony = kHome, .annihilate = annihilate}); };
    CHECK(to_text(treat(true)) == "conquered 0 0 1");
    const auto back = parse_command("conquered 0 0 0");
    REQUIRE(back.has_value());
    CHECK(*back == treat(false));
    CHECK_FALSE(parse_command("conquered 0 0 2").has_value());
    CHECK_FALSE(parse_command("conquered 0 0").has_value());

    s.colonies.w8(kHome, kChoice, 4);
    SECTION("killing can be ended, integrating cannot") {
        REQUIRE(apply_command(s, rules, treat(true)).ok());
        CHECK(s.colonies.u8(kHome, kChoice) == 0);
        REQUIRE(apply_command(s, rules, treat(false)).ok());
        CHECK(s.colonies.u8(kHome, kChoice) == 3);
        const TurnState before = s;
        CHECK(apply_command(s, rules, treat(true)).refusal == CommandRefusal::not_possible);
        CHECK(same(s, before));
    }
    SECTION("two governments kill nobody") {
        for (const int government : {4, 5}) {
            s.colonies.w8(kHome, kChoice, 4);
            s.players.w8(0, kGovernment, government);
            CHECK(apply_command(s, rules, treat(true)).refusal == CommandRefusal::not_possible);
            REQUIRE(apply_command(s, rules, treat(false)).ok());
            CHECK(s.colonies.u8(kHome, kChoice) == 3);
        }
    }
    SECTION("only for the own colony") {
        CHECK_FALSE(apply_command(s, rules, order(TreatConquered{.colony = kHome}, 1)).ok());
    }
}
