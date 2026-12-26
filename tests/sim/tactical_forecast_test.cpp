// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of a shot before it is fired (#468): compared with thousands of real shots of the same state.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

struct Field {
    CombatRules combat;
    TacticalRules tactical;
    TacticalState state;
};

// Ship 1 of the attacker and ship 2 of the defender, `apart` cells; ship 2 cannot die and has neither shields nor
// special systems.
Field field(int apart) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto c = CombatRules::from_rule_file(*file);
    const auto t = TacticalRules::from_rule_file(*file);
    const auto battle = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE((c.has_value() && t.has_value() && battle.has_value()));
    Field f{*c, *t, battle->state};
    RecordTable& S = f.state.combat.ships;
    REQUIRE(f.state.combat.count > 2);
    for (const int i : {1, 2}) {
        S.w8(i, sf::removed, 0);
        S.w8(i, sf::hull_class, 0);
        S.w8(i, sf::grid_x, i == 1 ? 10 : 10 + apart);
        S.w8(i, sf::grid_y, 30);
        S.w8(i, sf::owner, i == 1 ? f.state.combat.attacker_player : f.state.combat.defender_player);
        S.w8(i, sf::original_owner, S.u8(i, sf::owner));
        for (int k = 0; k < 5; ++k) {
            S.w8(i, sf::specials + k, 0);
            S.w8(i, sf::damaged_specials + k, 0);
        }
    }
    S.w8(2, sf::shield_type, 0);
    for (int k = 0; k < 4; ++k) {
        S.w16(2, sf::shield_facing + 2 * k, 0);
    }
    S.w16(2, sf::armour, 32000);
    S.w8(2, sf::armour_type, 6);  // nothing pierces it
    S.w16(2, sf::structure_max, 32000);
    S.w16(2, sf::structure_damage, 0);
    f.state.current = 1;
    return f;
}

void give(RecordTable& S, int ship, int special) {
    S.w8(ship, sf::specials + (special >> 3), S.u8(ship, sf::specials + (special >> 3)) | (1 << (special & 7)));
}

}  // namespace

TEST_CASE("shot forecast: chance and damage are those of real shots", "[tactical][forecast]") {
    constexpr int kShots = 3000;
    constexpr int kOnlyShields = 1, kHalfMore = 0x20, kAuto = 0x80, kSides = 0x100;
    int compared = 0;
    for (const int apart : {1, 9, 20}) {
        for (const int diff : {-120, 0, 38, 90}) {
            Field f = field(apart);
            RecordTable& S = f.state.combat.ships;
            S.w16(1, sf::beam_attack, diff);
            S.w16(2, sf::beam_defence, 0);
            if (diff == 38) {
                give(S, 2, sp::miss_chance);
            }
            TacticalBattle b(f.state, f.combat, f.tactical, {}, {});
            for (int weapon = 1; weapon < static_cast<int>(kCombatWeaponCount); ++weapon) {
                const CombatWeapon w = f.combat.weapon(weapon);
                if (w.kind != 0 || w.dmax == 0 || (w.flags & (kOnlyShields | kHalfMore)) != 0) {
                    continue;
                }
                for (const int mods : {0, 2, 4, 0x10, 0x20, kAuto, kSides}) {
                    if (weapon % 3 != 0 && mods != 0) {
                        continue;  // every modification with a third of the weapons is enough
                    }
                    INFO("apart " << apart << " diff " << diff << " weapon " << weapon << " mods " << mods);
                    const std::uint32_t seed = f.state.combat.rng.seed();
                    const ShotForecast told = b.shot_forecast(1, weapon, mods, 2, false);
                    CHECK(f.state.combat.rng.seed() == seed);  // no random number
                    REQUIRE(told.damages());
                    CHECK(told.shots == ((mods & kAuto) != 0 ? 3 : 1));
                    int hits = 0, least = 1 << 20, most = 0;
                    for (int k = 0; k < kShots; ++k) {
                        const BeamResult r = b.combat().beam_fire(1, 2, weapon, mods, 0);
                        if (r.total > 0) {
                            ++hits;
                            least = std::min(least, r.total);
                            most = std::max(most, r.total);
                        }
                        S.w16(2, sf::armour, 32000);
                    }
                    CHECK(least >= told.low);
                    CHECK(most <= told.shots * told.high);
                    if (told.shots == 1) {
                        CHECK(hits * 100 >= (told.chance - 4) * kShots);
                        CHECK(hits * 100 <= (told.chance + 4) * kShots);
                        if (told.chance >= 40) {  // both ends are met in so many hits
                            CHECK(most == told.high);
                            CHECK(least <= told.low + (told.high - told.low) / 10 + 4);
                        }
                    }
                    ++compared;
                }
            }
        }
    }
    CHECK(compared > 100);
}

TEST_CASE("shot forecast: missiles, bombs and devices tell no chance", "[tactical][forecast]") {
    Field f = field(5);
    const TacticalBattle b(f.state, f.combat, f.tactical, {}, {});
    const int ordnance = f.state.combat.ordnance[static_cast<std::size_t>(f.state.combat.ships.u8(1, sf::owner))];
    for (int weapon = 1; weapon < static_cast<int>(kCombatWeaponCount); ++weapon) {
        const CombatWeapon w = f.combat.weapon(weapon);
        INFO("weapon " << weapon);
        const ShotForecast told = b.shot_forecast(1, weapon, 0, 2, false);
        CHECK((told.chance >= 0) == (w.kind == 0));
        if (w.kind == 1 || w.kind == 2) {
            CHECK(told.low == ordnance * w.dmax / 100);
            CHECK(told.high == told.low);
            CHECK(b.shot_forecast(1, weapon, 0x100, 2, false).high == 4 * told.high);
            CHECK(b.shot_forecast(1, weapon, 0x200, 2, false).shots == 4);
        } else if (w.kind == 3) {
            CHECK(told.low == ordnance * w.dmin / 100);
            CHECK(told.high == ordnance * w.dmax / 100);
        } else if (w.kind > 3) {
            CHECK_FALSE(told.damages());
        }
        CHECK(b.shot_forecast(1, weapon, 0, -1, false).chance == -1);  // nothing is aimed at
    }
    CHECK(b.shot_forecast(99, 3, 0, 2, false) == ShotForecast{});
    CHECK(b.shot_forecast(1, 3, 0, 9999, false) == ShotForecast{});
}

TEST_CASE("shot forecast: the planet takes half, and nothing is known behind the lists", "[tactical][forecast]") {
    Field f = field(5);
    f.state.combat.ships.w16(1, sf::beam_attack, 300);
    f.state.combat.ships.w16(0, sf::beam_defence, 0);
    const TacticalBattle b(f.state, f.combat, f.tactical, {}, {});
    const ShotForecast nominal = b.shot_forecast(1, 11, 0x20, -1, false);  // no loss with the distance
    const ShotForecast planet = b.shot_forecast(1, 11, 0x20, 0, false);
    CHECK(planet.high == nominal.high / 2);
    CHECK_FALSE(b.slot_reaches(1, 8, 2, false));
    CHECK_FALSE(b.slot_reaches(1, 0, 9999, false));
    CHECK(b.shield_towards(99, 1) == 0);
}
