// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the window with all data of a ship (issue #268, docs/re/ship-window.md). The comparison with the original
// is the data-gated ui/ship_window_data_test.cpp.
#include "openmoo2/sim/ship_window.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/fleet_details.hpp"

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

constexpr int kHull = 0x10, kShield = 0x12, kDrive = 0x13, kSpecials = 0x17, kOwner = 0x63, kLeader = 0x74;

// A state with one warship.
TurnState one_warship() {
    TurnState s;
    s.num_players = 1;
    s.num_ships = 1;
    s.ships.w8(0, 0, 'A');
    s.ships.w8(0, kHull, 1);
    s.ships.w8(0, kShield, 1);
    s.ships.w8(0, kDrive, 1);
    s.ships.w8(0, kOwner, 0);
    s.ships.w16(0, kLeader, 0xFFFF);
    return s;
}

}  // namespace

TEST_CASE("review 3028: fleet and campaign defence follow the speed bonuses and floor", "[sim][ship-window]") {
    TurnState s = one_warship();
    TurnRules rules = classic_rules();
    s.ships.w8(0, 0x60, 2);
    s.ships.w8(0, kSpecials, 1 << 2);
    s.players.w8(0, 0x8BC, 1);
    const int base = ship_details(s, rules, 0).defence - 5 * (2 + 5 + 4);
    rules.combat.speed_bonus[2] = 3;
    rules.combat.speed_bonus[3] = 1;
    CHECK(ship_details(s, rules, 0).defence == base + 5 * 6);
    rules.combat.minimum_speed[0] = 7;
    CHECK(ship_details(s, rules, 0).defence == base + 5 * 7);
    CHECK(campaign_ship_window(s, rules, 0).record.i16(0, sf::beam_defence) == base + 5 * 7);
    rules.combat.minimum_speed[0] = 1;
    s.ships.w8(0, 0x76, 1 << 2);  // the speed device is installed but damaged
    const auto window = campaign_ship_window(s, rules, 0);
    CHECK(window.record.i16(0, sf::speed) == 3);
    CHECK(window.record.i16(0, sf::beam_defence) == base + 5 * window.record.i16(0, sf::speed));
}

TEST_CASE("ship window: a campaign ship gets the record a battle starts with, the state stays", "[sim][ship-window]") {
    TurnState s = one_warship();
    const RecordTable before = s.ships;
    const ShipWindowView v = campaign_ship_window(s, classic_rules(), 0);
    for (int k = 0; k < 0x81; ++k) {
        CHECK(s.ships.u8(0, k) == before.u8(0, k));
    }
    CHECK(!v.battle);
    CHECK(!v.planet);
    CHECK(v.officer_portrait == -1);
    CHECK(v.record.u8(0, 0) == 'A');
    CHECK(v.record.u8(0, sf::hull_class) == 1);
    CHECK(v.record.i16(0, sf::shield_hp) == v.record.i16(0, sf::shield_hp_max));
    CHECK(v.record.i16(0, sf::drive_hp) == v.record.i16(0, sf::drive_max));
    CHECK(campaign_ship_window(s, classic_rules(), 7).campaign_ship == -1);  // no such ship
}

TEST_CASE("ship window: special 0x1B triples the hit points of the drive", "[sim][ship-window]") {
    constexpr int kStrongHull = 0x1B;
    TurnState s = one_warship();
    const int plain = campaign_ship_window(s, classic_rules(), 0).record.i16(0, sf::drive_max);
    REQUIRE(plain > 0);
    s.ships.w8(0, kSpecials + kStrongHull / 8, 1 << (kStrongHull % 8));
    CHECK(campaign_ship_window(s, classic_rules(), 0).record.i16(0, sf::drive_max) == 3 * plain);
}

TEST_CASE("ship window: the planet of a battle tells its troops and defences", "[sim][ship-window]") {
    TacticalState state;
    CHECK(!planet_garrison(state).colony);
    state.combat.colony_slot = 1;
    RecordTable& c = state.combat.colony_tab;
    c.w8(1, 0x0A, 8);
    c.w16(1, 0x130, 3);
    c.w16(1, 0x132, 5);
    c.w8(1, 0x136 + 0x1A, 1);
    c.w8(1, 0x136 + 0x2A, 1);
    c.w8(1, 0x136 + 0x2F, 1);
    const PlanetGarrison g = planet_garrison(state);
    CHECK(g.colony);
    CHECK(g.population == 8);
    CHECK(g.infantry == 3);
    CHECK(g.tanks == 5);
    CHECK(g.defences == std::vector<int>{0x1A, 0x2F, 0x2A});
}

TEST_CASE("ship window: a whole ship without a drive has the full armour of its hull (#1047)", "[sim][ship-window]") {
    const TurnRules rules = classic_rules();
    TurnState s = one_warship();
    s.ships.w8(0, 0x16, 1);  // the plainest armour
    const int full = campaign_ship_window(s, rules, 0).full_armour;
    REQUIRE(full > 0);
    s.ships.w8(0, kDrive, 0);
    CHECK(campaign_ship_window(s, rules, 0).full_armour == full);
    // In a battle the original takes such a ship for an orbital base; the switch tells them apart.
    TacticalState battle;
    battle.combat = CombatState(2, 1, 8, 1);
    RecordTable& ships = battle.combat.ships;
    ships.w16(1, 0x1E, 0);  // its ship record
    ships.w8(1, sf::hull_class, 1);
    ships.w8(1, sf::armour_type, 1);
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        battle.combat.fast_without_drive = fixed;
        const int shown = combat_ship_window(battle, rules.combat, rules.design, 1).full_armour;
        CHECK((shown == rules.design.hull[1][2]) == fixed);
    }
}

TEST_CASE("ship window: the race's trait counts in full against missiles, as in a battle (#852)",
          "[sim][ship-window]") {
    TurnState s = one_warship();
    TurnRules rules = classic_rules();
    const auto evasion = [&] { return campaign_ship_window(s, rules, 0).record.i16(0, sf::missile_defence); };
    const int plain = evasion();
    s.players.w8(0, 0x8A5, 50);
    CHECK(evasion() == plain + 25);
    rules.combat.fix_ship_numbers = true;
    CHECK(evasion() == plain + 50);
    s.players.w8(0, 0x8A5, static_cast<std::uint8_t>(-20));
    CHECK(evasion() == plain - 20);
}

// Seen in the original (2026-12-26): the trait changes the combat speed of the window, not its parsecs.
TEST_CASE("ship window: the parsecs are those the ship flies, also of a race with fast ships (#1081)",
          "[sim][ship-window]") {
    TurnState s = one_warship();
    TurnRules rules = classic_rules();
    const int plain = campaign_ship_window(s, rules, 0).drive_parsecs;
    REQUIRE(plain > 0);
    s.players.w8(0, 0x8BC, 1);
    CHECK(campaign_ship_window(s, rules, 0).drive_parsecs == plain);
    rules.combat.fix_ship_numbers = true;
    REQUIRE(rules.movement.fast_ships_bonus > 0);
    CHECK(campaign_ship_window(s, rules, 0).drive_parsecs == plain + rules.movement.fast_ships_bonus);
    s.players.w8(0, 0x8BC, 0);
    CHECK(campaign_ship_window(s, rules, 0).drive_parsecs == plain);
}

TEST_CASE("ship window: without Tactical Combat damage goes off the armour first (#854)", "[sim][ship-window]") {
    TurnState s = one_warship();
    s.options.tactical_combat_off = 1;
    TurnRules rules = classic_rules();
    const ShipWindowView whole = campaign_ship_window(s, rules, 0);
    REQUIRE(whole.record.i16(0, sf::armour) > 0);
    REQUIRE(whole.record.i16(0, sf::structure_max) > 0);
    // Every hull: the battle gives the large ones more points than the window has, and damage up to its last point.
    for (int hull = 0; hull <= 5; ++hull) {
        CAPTURE(hull);
        s.ships.w8(0, kHull, hull);
        s.ships.w16(0, 0x7D, 0);
        rules.combat.fix_ship_numbers = false;
        const ShipWindowView full = campaign_ship_window(s, rules, 0);
        const int plates = full.record.i16(0, sf::armour);
        const int own = plates + full.record.i16(0, sf::structure_max);
        const int points = ship_hits(s, rules, 0).max;
        REQUIRE(points > 0);
        int before = own;
        for (const int damage : {0, 1, points / 4, points / 2, points - 1, points, points + 5}) {
            CAPTURE(damage);
            s.ships.w16(0, 0x7D, damage);
            rules.combat.fix_ship_numbers = false;
            const ShipWindowView original = campaign_ship_window(s, rules, 0);
            CHECK(original.record.i16(0, sf::armour) == plates);
            CHECK(original.record.i16(0, sf::structure_damage) == damage);
            rules.combat.fix_ship_numbers = true;
            const ShipWindowView fixed = campaign_ship_window(s, rules, 0);
            const int armour_left = fixed.record.i16(0, sf::armour);
            const int structure_left =
                fixed.record.i16(0, sf::structure_max) - fixed.record.i16(0, sf::structure_damage);
            CHECK(structure_left >= 1);
            CHECK(armour_left >= 0);
            CHECK((armour_left == 0 || structure_left == fixed.record.i16(0, sf::structure_max)));  // the armour first
            const int left = armour_left + structure_left;
            CHECK(left <= before);
            CHECK(std::abs(left * points - own * std::max(points - damage, 0)) <= points);  // the share of the battle
            CHECK(fixed.full_armour == full.full_armour);
            before = left;
        }
    }
    s.ships.w16(0, 0x7D, 3);
    s.options.tactical_combat_off = 0;  // with Tactical Combat the two have words of their own
    CHECK(campaign_ship_window(s, rules, 0).record.i16(0, sf::structure_damage) == 3);
}

TEST_CASE("ship window: the scan of a battle tells how many fighters came home (#1152)", "[sim][ship-window]") {
    const TurnRules rules = classic_rules();
    constexpr int kFighters = 0x1C;
    TacticalState battle;
    battle.combat = CombatState(2, 1, 8, 1);
    RecordTable& ships = battle.combat.ships;
    ships.w16(1, sf::weapon(2, sf::w_id), kFighters);
    ships.w8(1, sf::weapon(2, sf::w_count), 3);
    ships.w16(1, sf::weapon(2, sf::w_ammo), 1);
    const auto bays = [&] { return combat_ship_window(battle, rules.combat, rules.design, 1).bays[2]; };
    REQUIRE(combat_ship_window(battle, rules.combat, rules.design, 1).weapon_kind[2] == 4);
    CHECK(bays().room == 0);  // full: the window writes the original's number
    battle.combat.fighters_aboard[{1, 2}] = 11;
    CHECK(bays().aboard == 11);
    CHECK(bays().room == 12);
    ships.w16(1, sf::weapon(2, sf::w_ammo), 0);  // they are out
    CHECK(bays().room == 0);
}

TEST_CASE("ship window: the owner's ship shield protects a planet's defences only (#853)", "[sim][ship-window]") {
    TacticalState state;
    TurnRules rules = classic_rules();
    CombatState& c = state.combat;
    c.count = 1;
    c.colony_slot = 1;
    c.ships.w8(0, sf::owner, 0);
    for (int app = 0; app < 0xCB; ++app) {
        c.players.w8(0, 0x117 + app, 3);  // the owner knows the best shield
    }
    const auto best = [&] { return combat_ship_window(state, rules.combat, rules.design, 0).best_shield; };
    c.colony_tab.w8(1, 0x136 + 0x1A, 1);
    const int shield = best();
    REQUIRE(shield > 0);
    rules.combat.fix_ship_numbers = true;
    CHECK(best() == shield);  // a defence stands
    c.colony_tab.w8(1, 0x136 + 0x1A, 0);
    CHECK(best() == 0);
    rules.combat.fix_ship_numbers = false;
    CHECK(best() == shield);
}

TEST_CASE("ship window: the scan of a battle names the parsecs of a race with fast ships too (#1833)",
          "[sim][ship-window]") {
    TurnRules rules = classic_rules();
    TacticalState battle;
    battle.combat = CombatState(2, 1, 8, 1);
    battle.combat.ships.w8(1, sf::owner, 0);
    battle.combat.ships.w8(1, sf::drive, 1);
    battle.combat.players.w8(0, 0x8BC, 1);
    const int bonus = rules.movement.fast_ships_bonus;
    const auto parsecs = [&] { return combat_ship_window(battle, rules.combat, rules.design, 1, bonus).drive_parsecs; };
    const int plain = parsecs();
    REQUIRE(plain > 0);
    rules.combat.fix_ship_numbers = true;
    CHECK(parsecs() == plain + bonus);
    battle.combat.players.w8(0, 0x8BC, 0);
    CHECK(parsecs() == plain);
}

TEST_CASE("ship window: an orbital base of a race with fast ships flies no parsecs (#1833)", "[sim][ship-window]") {
    TurnRules rules = classic_rules();
    rules.combat.fix_ship_numbers = true;
    TacticalState battle;
    battle.combat = CombatState(2, 1, 8, 1);
    battle.combat.ships.w8(1, sf::owner, 0);
    battle.combat.ships.w8(1, sf::drive, 0);
    battle.combat.players.w8(0, 0x8BC, 1);
    const int bonus = rules.movement.fast_ships_bonus;
    CHECK(combat_ship_window(battle, rules.combat, rules.design, 1, bonus).drive_parsecs == 0);
}

TEST_CASE("ship window: an officer on the way counts only in the original's window (#2664)", "[sim][ship-window]") {
    constexpr int kOfficer = 3, kSkills = 0x2A, kTravel = 0x37;
    TurnRules rules = classic_rules();
    TurnState s = one_warship();
    s.leaders.w8(kOfficer, kSkills, 0x40);      // helmsman
    s.leaders.w8(kOfficer, kSkills + 1, 0x40);  // weapons
    for (const bool fixed : {false, true}) {
        for (const int eta : {3, 0}) {
            CAPTURE(fixed, eta);
            rules.combat.fix_ship_numbers = fixed;
            s.ships.w16(0, kLeader, 0xFFFF);
            const RecordTable alone = campaign_ship_window(s, rules, 0).record;
            s.ships.w16(0, kLeader, kOfficer);
            s.leaders.w8(kOfficer, kTravel, eta);
            const RecordTable led = campaign_ship_window(s, rules, 0).record;
            const int bonus = fixed && eta != 0 ? 0 : 5;  // level 0
            CHECK(led.i16(0, sf::beam_attack) == alone.i16(0, sf::beam_attack) + bonus);
            CHECK(led.i16(0, sf::beam_defence) == alone.i16(0, sf::beam_defence) + bonus);
            CHECK(led.i16(0, sf::missile_defence) == alone.i16(0, sf::missile_defence) + bonus / 2);
            CHECK(ship_details(s, rules, 0).officer_eta == eta);  // he is still shown
        }
    }
}
