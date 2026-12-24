// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Battles in a game with 13 empires (#434): the number 8 is an empire there, not the invaders.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStars = 6;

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

// Empire 0 with one small armed ship at the extra star, in records for 8 or for 13 empires.
EconomyState world(bool wide) {
    EconomyState s;
    s.rng.set_seed(0x2468ACE1U);
    if (wide) {
        s.players = RecordTable(wide::kPlayer, wide::kSlots);
    }
    s.num_players = wide ? 13 : 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    s.ships.w8(0, 0x10, 1);
    s.ships.w8(0, 0x13, 1);
    s.ships.w8(0, 0x16, 1);
    s.ships.w8(0, 0x60, 10);
    s.ships.w8(0, 0x64, 0);
    s.ships.w16(0, 0x65, kStars);
    s.ships.w16(0, 0x1C, 3);
    s.ships.w8(0, 0x1E, 1);
    s.ships.w8(0, 0x1F, 1);
    s.ships.w8(0, 0x20, 0xF);
    s.num_ships = 1;
    return s;
}

int invaders(bool wide) {
    return (wide ? kLayout13 : kLayout8).code(SpecialOwner::invaders);
}

BattleFight fight_there(bool wide) {
    BattleFight f;
    f.defender = invaders(wide);
    f.star = kStars;
    f.fa = {0};
    return f;
}

}  // namespace

TEST_CASE("13 empires: the invaders defend their star in a tactical battle", "[sim][tactical][empires]") {
    std::array<int, 2> owned{};
    for (const bool wide : {false, true}) {
        INFO("wide " << wide);
        TacticalCampaign tc;
        tc.combat = &rules().combat;
        tc.tactical = &rules().tactical;
        tc.design = &rules().design;
        tc.setup = &rules().tactical_setup;
        tc.num_stars = kStars;
        tc.num_players = wide ? 13 : 2;
        tc.home_ships = {2, 0, 1};
        const TacticalSetup t = tactical_setup(world(wide), fight_there(wide), tc, TacticalCampaignEnv{});
        REQUIRE(t.unsupported.empty());
        const CombatState& c = t.state.combat;
        REQUIRE(c.count == 7);
        CHECK(c.ships.u8(0, sf::owner) == invaders(wide));
        for (int i = 1; i < c.count; ++i) {
            const int owner = c.ships.u8(i, sf::owner);
            CHECK((owner == 0 || owner == invaders(wide)));
            owned.at(wide ? 1 : 0) += owner == invaders(wide) ? 1 : 0;
        }
    }
    CHECK(owned == std::array<int, 2>{5, 5});
}

TEST_CASE("13 empires: the invaders defend their star with their own equipment at once", "[sim][battles][empires]") {
    std::array<std::vector<int>, 2> results;
    std::array<std::vector<int>, 2> fallen;
    for (const bool wide : {false, true}) {
        const std::size_t k = wide ? 1 : 0;
        for (const int ships : {1, 60}) {  // beaten, and strong enough to destroy some of them
            EconomyState s = world(wide);
            BattleFight f = fight_there(wide);
            for (int i = 1; i < ships; ++i) {
                for (int b = 0; b < kShipRecord; ++b) {
                    s.ships.w8(i, b, s.ships.u8(0, b));
                }
                f.fa.push_back(i);
            }
            for (int i = 0; i < ships; ++i) {
                s.ships.w8(i, 0x10, 5);
            }
            s.num_ships = ships;
            for (int tech = 0; tech < 0xD0; ++tech) {  // empire 0 knows everything, the empire 8 nothing
                s.players.w8(0, 0x117 + tech, 3);
            }
            CampaignCombatEnv hooks;
            hooks.home_ships = [] { return std::array<int, 9>{1, 1, 1, 1, 1}; };
            hooks.antaran = [&fallen, k](int hull, bool defence) { fallen.at(k).push_back(defence ? hull : -hull); };
            results.at(k).push_back(campaign_strategic_combat(s, f, kStars, 1, rules().combat, rules().design, hooks));
        }
    }
    CHECK_FALSE(fallen[0].empty());
    CHECK(results[1] == results[0]);
    CHECK(fallen[1] == fallen[0]);
}
