// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The minefield of a system in the automatic battle (#808): it strikes before the fight, for every pair of empires, in
// games with 8 and with 13 records. The parity with the original is in turn_steps_test.cpp (references bugs-652-b).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/battle_forecast.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStars = 6;
constexpr int kStar = 3;
constexpr int kMinefieldMark = 0x3F;  // star record: empires with a minefield
constexpr int kShipDamage = 0x7D;
constexpr std::size_t kLargest = 5;  // hull class whose chance of a hit is 100 percent

const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto t = TurnRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return *t;
    }();
    return r;
}

// Two large warships of empire 0, the first `worn` of them with one hit point left, above an undefended colony of
// `defender`.
EconomyState world(bool wide, int defender, int worn) {
    EconomyState s;
    s.rng.set_seed(0x2468ACE1U);
    if (wide) {
        s.players = RecordTable(wide::kPlayer, wide::kSlots);
        s.stars = RecordTable(wide::kStar, s.stars.count());
    }
    s.num_players = wide ? 13 : 8;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    s.colonies.w8(0, 0, defender);
    s.colonies.w16(0, 2, 7);
    s.colonies.w8(0, 0xA, 1);
    s.planets.w16(7, 0, 0);
    s.planets.w8(7, 2, kStar);
    s.num_colonies = 1;
    for (int i = 0; i < 2; ++i) {
        s.ships.w8(i, 0x10, static_cast<int>(kLargest));
        s.ships.w8(i, 0x64, 0);
        s.ships.w16(i, 0x65, kStar);
    }
    s.num_ships = 2;
    constexpr std::size_t kHitPoints = 5;  // column of combat.hull
    const TechLookups tech(s.players, rules().design, rules().combat);
    const int armour = rules().combat.armour_bonus.at(static_cast<std::size_t>(tech.armour(0)));
    const int points = rules().combat.hull[kLargest][kHitPoints] * (100 + armour) / 100;
    for (int i = 0; i < worn; ++i) {
        s.ships.w16(i, kShipDamage, points - 1);
    }
    return s;
}

struct Outcome {
    int result = 0;
    std::vector<int> lost{};  // ships removed
    bool operator==(const Outcome&) const = default;
};

Outcome fight(EconomyState& s, int defender, const CombatRules& combat = rules().combat) {
    BattleFight f;
    f.attacker = 0;
    f.defender = defender;
    f.star = kStar;
    f.colony = 0;
    f.fa = {0, 1};
    Outcome out;
    CampaignCombatEnv env;
    env.remove_ship = [&out](int ship) { out.lost.push_back(ship); };
    out.result = campaign_strategic_combat(s, f, kStars, 1, combat, rules().design, env);
    return out;
}

}  // namespace

TEST_CASE("minefield: it destroys attackers before an automatic battle", "[sim][battles][empires]") {
    for (const bool wide : {false, true}) {
        const int defender = wide ? 12 : 1;
        for (const int worn : {0, 1, 2}) {
            INFO("wide " << wide << ", worn out ships " << worn);
            EconomyState open = world(wide, defender, worn);
            EconomyState mined = world(wide, defender, worn);
            mined.stars.set_mask(kStar, kMinefieldMark, 1 << defender);
            const Outcome without = fight(open, defender);
            const Outcome with = fight(mined, defender);
            CHECK(without.result > 0);
            CHECK(without.lost.empty());
            if (worn == 0) {
                CHECK(with == without);  // both ships are hit and live on
                for (const int ship : {0, 1}) {
                    CHECK(mined.ships.i16(ship, kShipDamage) >= 75);  // the points of the hit stay
                    CHECK(mined.ships.i16(ship, kShipDamage) <= 274);
                }
            } else {
                CHECK(with.result == -1);  // the original counts a ship lost to the mines as a defender
                CHECK(with.lost.size() == static_cast<std::size_t>(worn));
            }
        }
    }
}

TEST_CASE("minefield: who is left has won, with the repair (#833)", "[sim][battles][fixes]") {
    CombatRules fixed = rules().combat;
    fixed.fix_minefield_winner = true;
    for (const int worn : {0, 1, 2}) {
        INFO("worn out ships " << worn);
        EconomyState s = world(false, 1, worn);
        s.stars.set_mask(kStar, kMinefieldMark, 1 << 1);
        const Outcome out = fight(s, 1, fixed);
        CHECK((out.result > 0) == (worn < 2));  // with both ships sunk the defender has won
        CHECK(out.lost.size() == static_cast<std::size_t>(worn));
    }
}

TEST_CASE("minefield: only that of the defender counts", "[sim][battles]") {
    EconomyState s = world(false, 1, 0);
    s.stars.set_mask(kStar, kMinefieldMark, 0xFF & ~(1 << 1));
    const Outcome out = fight(s, 1);
    CHECK(out.result > 0);
    CHECK(s.ships.i16(0, kShipDamage) == 0);
}

TEST_CASE("minefield: the forecast of a battle counts no defences of the system", "[sim][forecast]") {
    EconomyState s = world(false, 1, 1);
    s.ships.w8(2, 0x63, 1);  // a small ship of the defender
    s.ships.w8(2, 0x64, 0);
    s.ships.w16(2, 0x65, kStar);
    s.num_ships = 3;
    for (int tech = 0; tech < 0xCC; ++tech) {
        s.players.w8(0, 0x117 + tech, 3);
    }
    const auto ask = [&s] {
        return forecast_battle(s, {.star = kStar, .attacker = {0, 1}, .defender = {2}}, kStars, rules().combat,
                               rules().design, rules().economy);
    };
    const auto open = ask();
    s.stars.set_mask(kStar, kMinefieldMark, 1 << 1);
    const auto mined = ask();
    REQUIRE(open.has_value());
    REQUIRE(mined.has_value());
    CHECK(open->wins == open->runs);
    CHECK(mined->wins == open->wins);
    CHECK(s.stars.mask(kStar, kMinefieldMark) == 1 << 1);
}
