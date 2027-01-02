// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Battles in a game with 13 empires (#434): the numbers 8 and 11 are empires there, not the invaders and the monster
// that takes over ships.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"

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

TEST_CASE("13 empires: the ships of empire 11 stay its own when one of them is destroyed", "[sim][tactical][empires]") {
    const auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    // `taker`: the side the ships fight for, all of them once its own. The first of them blows itself up.
    const auto owner_after_loss = [&file](int taker) {
        TacticalState s = file->state;
        CombatState& c = s.combat;
        c.players = RecordTable(wide::kPlayer, wide::kSlots);
        c.attacker_player = taker;
        c.defender_player = 3;
        REQUIRE(c.count == 4);
        for (int i = 1; i < c.count; ++i) {
            const int owner = i <= 2 ? taker : 3;
            c.ships.w8(i, sf::owner, owner);
            c.ships.w8(i, sf::original_owner, owner);
            c.ships.w8(i, sf::removed, 0);
            c.ships.w8(i, sf::departed, 0);
        }
        s.effects = 0;
        TacticalBattle b(s, rules().combat, rules().tactical, file->pictures, {});
        b.combat().hooks.destroy_ship(1, 1);
        return c.ships.u8(2, sf::owner);  // whose the other one is now
    };
    CHECK(owner_after_loss(11) == 11);
    CHECK(owner_after_loss(5) == 5);
    CHECK(owner_after_loss(kLayout13.code(SpecialOwner::monster_2)) == 3);  // what the monster has taken goes back
}

TEST_CASE("13 empires: a monster beaten in a battle worked out at once is told with the game's own tables (#1634)",
          "[sim][battles]") {
    for (const bool wide : {false, true}) {
        for (const bool attacks : {false, true}) {
            CAPTURE(wide, attacks);
            EconomyState s = world(wide);
            const EmpireLayout& lay = wide ? kLayout13 : kLayout8;
            const int monster = lay.code(SpecialOwner::monster_1);
            const int empire = wide ? 12 : 1;
            for (int tech = 0; tech < 0xD4; ++tech) {
                s.players.w8(empire, 0x117 + tech, 3);
            }
            for (int i = 1; i <= 40; ++i) {
                for (int k = 0; k < s.ships.record_size(); ++k) {
                    s.ships.w8(i, k, s.ships.u8(0, k));
                }
                s.ships.w8(i, 0x10, 5);
                s.ships.w8(i, 0x63, empire);
            }
            s.num_ships = 41;
            s.ships.w8(0, 0x10, 0);
            s.ships.w8(0, 0x63, monster);
            for (int i = 0; i <= 40; ++i) {
                s.ships.w16(i, 0x65, 2);
            }
            BattleFight f;
            f.star = 2;
            f.attacker = attacks ? monster : empire;
            f.defender = attacks ? empire : monster;
            for (int i = 1; i <= 40; ++i) {
                (attacks ? f.fd : f.fa).push_back(i);
            }
            (attacks ? f.fa : f.fd).push_back(0);
            RecordTable events(10, 40);
            int told = 0;
            CampaignCombatEnv hooks;
            hooks.monster = [&](int side, int planet, int winner) {
                ++told;
                CHECK(side == monster);
                CHECK(winner == empire);
                CHECK(s.players.count() == (wide ? wide::kSlots : 8));
                monster_event(events, layout_of(s.players), side, planet, winner, -1);
            };
            (void)campaign_strategic_combat(s, f, kStars, 1, rules().combat, rules().design, hooks);
            CHECK(told == 1);
            CHECK(events.i16(19, 5) == empire);  // the slot of this kind of monster names who beat it
        }
    }
}

// Two fleets in a battle worked out at once; tells what the news hear of monsters (side, empire that beat it).
namespace {

struct Side {
    int owner = 0, ships = 1, hull = 0;
    bool tough = false;   // never destroyed: the battle ends by its 50 rounds
    bool wanders = true;  // a guard of a planet has no drive
};

struct Heard {
    std::vector<std::array<int, 2>> told{};
    int result = 0;
};

Heard battle_of(const Side& attacker, const Side& defender, bool repaired) {
    EconomyState s = world(false);
    for (int tech = 0; tech < 0xD4; ++tech) {
        s.players.w8(1, 0x117 + tech, 3);
    }
    BattleFight f;
    f.star = 2;
    f.attacker = attacker.owner;
    f.defender = defender.owner;
    int slot = 0;
    for (const Side* side : {&attacker, &defender}) {
        for (int n = 0; n < side->ships; ++n, ++slot) {
            for (int k = 0; slot > 0 && k < s.ships.record_size(); ++k) {
                s.ships.w8(slot, k, s.ships.u8(0, k));
            }
            s.ships.w8(slot, 0x10, side->hull);
            s.ships.w8(slot, 0x13, side->wanders ? 1 : 0);
            s.ships.w8(slot, 0x63, side->owner);
            s.ships.w16(slot, 0x65, 2);
            s.ships.w16(slot, 0x7D, side->tough ? -20000 : 0);
            (side == &attacker ? f.fa : f.fd).push_back(slot);
        }
    }
    s.num_ships = slot;
    CombatRules combat = rules().combat;
    combat.fix_monster_news = repaired;
    Heard heard;
    CampaignCombatEnv hooks;
    hooks.monster = [&heard](int side, int planet, int winner) {
        CHECK(planet == -1);
        heard.told.push_back({side, winner});
    };
    heard.result = campaign_strategic_combat(s, f, kStars, 1, combat, rules().design, hooks);
    return heard;
}

}  // namespace

TEST_CASE("event fixes: a monster that is still there was not beaten (#2113)", "[sim][battles][fixes]") {
    using Told = std::vector<std::array<int, 2>>;
    for (int monster = 10; monster <= 14; ++monster) {
        CAPTURE(monster);
        const Side beast{.owner = monster, .tough = true};
        const Side fleet{.owner = 0, .tough = true};  // an empire that knows nothing yet
        const Heard before = battle_of(beast, fleet, false);
        CHECK(before.result == -1);  // the rounds ran out: the attacker counts as beaten
        CHECK(before.told == Told{{monster, 0}});
        const Heard after = battle_of(beast, fleet, true);
        CHECK(after.result == -1);
        CHECK(after.told.empty());
        // One that really falls is told, with and without the switch.
        const Side weak{.owner = monster};
        const Side strong{.owner = 1, .ships = 40, .hull = 5};
        for (const bool repaired : {false, true}) {
            CHECK(battle_of(weak, strong, repaired).told == Told{{monster, 1}});
            CHECK(battle_of(strong, weak, repaired).told == Told{{monster, 1}});
        }
    }
}

// A colony without ships whose station falls in the same round as the monster: nobody is left (result 0). Which
// battles end so is up to chance, so many are fought with other numbers.
TEST_CASE("event fixes: a monster that falls together with the last defence of a colony is told as beaten (#2113)",
          "[sim][battles][fixes]") {
    constexpr int kStar = 2, kEmpire = 1, kPlanet = 7, kBattles = 600;
    constexpr int kStation = 0x15E;  // colony record
    const int monster = kLayout8.code(SpecialOwner::monster_1);
    int together = 0;
    for (int n = 0; n < kBattles; ++n) {
        for (const bool repaired : {false, true}) {
            CAPTURE(n, repaired);
            EconomyState s = world(false);
            s.rng.set_seed(0x1234567U + static_cast<std::uint32_t>(n) * 7919U);
            s.colonies.w8(0, 0, kEmpire);
            s.colonies.w16(0, 2, kPlanet);
            s.colonies.w8(0, 0xA, 1);
            s.colonies.w8(0, kStation, 1);
            s.planets.w16(kPlanet, 0, 0);
            s.planets.w8(kPlanet, 2, kStar);
            s.num_colonies = 1;
            s.ships.w8(0, 0x10, n % 6);
            s.ships.w8(0, 0x63, monster);
            s.ships.w16(0, 0x65, kStar);
            BattleFight f;
            f.attacker = monster;
            f.defender = kEmpire;
            f.star = kStar;
            f.colony = 0;
            f.fa = {0};
            CombatRules combat = rules().combat;
            combat.fix_monster_news = repaired;
            bool fallen = false;
            std::vector<int> beaten;
            CampaignCombatEnv env;
            env.remove_ship = [&fallen](int) { fallen = true; };
            env.monster = [&beaten](int, int, int winner) { beaten.push_back(winner); };
            const int result = campaign_strategic_combat(s, f, kStars, 1, combat, rules().design, env);
            const bool all_gone = result == 0 && fallen;
            together += all_gone ? 1 : 0;
            CHECK(beaten == (fallen && (repaired || !all_gone) ? std::vector<int>{kEmpire} : std::vector<int>{}));
        }
    }
    CHECK(together > 0);
}

TEST_CASE("event fixes: a monster that no empire destroys is told as gone (#2115)", "[sim][battles][fixes]") {
    using Told = std::vector<std::array<int, 2>>;
    const Told gone{{10, -1}};
    const int guardian = kLayout8.code(SpecialOwner::guardian);
    const int raiders = kLayout8.code(SpecialOwner::invaders);
    const Side beast{.owner = 10};
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const Told told = repaired ? gone : Told{};
        CHECK(battle_of({.owner = guardian}, beast, repaired).told == told);
        CHECK(battle_of(beast, {.owner = guardian}, repaired).told == told);
        const Side wave{.owner = raiders, .ships = 40, .hull = 5};
        CHECK(battle_of(wave, beast, repaired).told == told);
        CHECK(battle_of(beast, wave, repaired).told == told);
        const Side others{.owner = 13, .ships = 40, .hull = 5, .wanders = false};
        CHECK(battle_of(others, beast, repaired).told == told);
        CHECK(battle_of(beast, others, repaired).told == told);
        // The guard of a planet was never in the news, and nobody is gone while both stand.
        CHECK(battle_of({.owner = guardian}, {.owner = 10, .wanders = false}, repaired).told.empty());
        CHECK(battle_of({.owner = raiders, .tough = true}, {.owner = 10, .tough = true}, repaired).told.empty());
    }
}

TEST_CASE("13 empires: an engineer repairs the ships of every side after a computed battle (#3013)",
          "[sim][battles][empires]") {
    constexpr int kOfficer = 5, kEngineer = 2, kDamage = 0x7D, kPost = 0x74;
    for (const bool wide : {false, true}) {
        const EmpireLayout& lay = wide ? kLayout13 : kLayout8;
        for (const SpecialOwner side : {SpecialOwner::invaders, SpecialOwner::guardian, SpecialOwner::monster_1,
                                        SpecialOwner::monster_3, SpecialOwner::monster_5}) {
            for (const bool attacks : {false, true}) {
                CAPTURE(wide, static_cast<int>(side), attacks);
                EconomyState s = world(wide);
                for (int k = 0; k < s.ships.record_size(); ++k) {
                    s.ships.w8(1, k, s.ships.u8(0, k));
                }
                s.num_ships = 2;
                s.ships.w8(1, 0x63, lay.code(side));
                for (int i = 0; i < 2; ++i) {
                    s.ships.w16(i, 0x65, 2);
                    s.ships.w16(i, kDamage, -20000);  // more than 50 rounds can do
                }
                s.ships.w16(1, kPost, kOfficer);
                s.leaders.w8(kOfficer, lf::skills_a, kEngineer);
                s.leaders.w8(kOfficer, lf::unavailable, 0);
                BattleFight f;
                f.star = 2;
                f.attacker = attacks ? lay.code(side) : 0;
                f.defender = attacks ? 0 : lay.code(side);
                f.fa = {attacks ? 1 : 0};
                f.fd = {attacks ? 0 : 1};
                (void)campaign_strategic_combat(s, f, kStars, 1, rules().combat, rules().design, CampaignCombatEnv{});
                CHECK(s.ships.i16(1, kDamage) == 0);
                CHECK(s.ships.i16(0, kDamage) != 0);  // nobody repairs the other one
            }
        }
    }
}
