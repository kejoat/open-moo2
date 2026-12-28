// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The end of a tactical battle with a ship that has no combat speed whatever its drive (docs/re/original-bugs.md L10):
// the original adds drive points for ever there; the port must come back with the ship's drive as it was.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kShipRecord = 0x1E, kDriveDamage = 0x6F;
constexpr int kRepairTech = 0x11B, kRepairTrait = 0x8B0;  // player bytes: every ship is repaired after a battle

// The classic rules from data/rules, loaded once.
const TurnRules& classic() {
    static const TurnRules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto r = TurnRules::from_rule_file(*file);
        REQUIRE(r.has_value());
        return *r;
    }();
    return rules;
}

// A battle the attacker has won: record 1 (his) survives, and record 2 (the defender's, alive: the battle ended by the
// round limit) may hold it. Both belong to a campaign ship.
struct Ended {
    TacticalSetup setup;
    EconomyState tables;
    BattleFight fight;
    TacticalCampaign campaign;

    Ended() {
        const auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        setup.state = file->state;
        CombatState& c = setup.state.combat;
        REQUIRE(c.count > 2);
        for (int i = 1; i < c.count; ++i) {
            c.ships.w8(i, sf::removed, i < 3 ? 0 : 5);
            c.ships.w8(i, sf::departed, 0);
            c.ships.w8(i, sf::retreating, 0);
            c.ships.w16(i, sf::leader, -1);
            c.ships.w16(i, kShipRecord, i < 3 ? i : -1);
        }
        c.ships.w8(1, sf::owner, c.attacker_player);
        c.ships.w8(1, sf::original_owner, c.attacker_player);
        c.ships.w8(2, sf::owner, c.defender_player);
        c.ships.w8(2, sf::original_owner, c.defender_player);
        c.ships.w8(1, sf::drive, 1);
        c.ships.w16(1, sf::drive_max, 40);
        c.ships.w16(1, sf::drive_hp, 30);
        for (int k = 0; k < 5; ++k) {  // no repair at the end
            c.ships.w8(1, sf::specials + k, 0);
        }
        c.ships.w16(2, sf::speed, 5);
        for (int p = 0; p < c.players.count(); ++p) {
            c.players.w8(p, kRepairTech, 0);
            c.players.w8(p, kRepairTrait, 0);
            c.players.w8(p, pf::fast_ships, 0);
        }
        campaign.combat = &classic().combat;
        campaign.tactical = &classic().tactical;
        campaign.design = &classic().design;
        campaign.setup = &classic().tactical_setup;
        campaign.num_players = c.players.count();
        fight.star = 0;
        fight.colony = -1;
        c.colony_slot = -1;
        fight.fa = {1};
        fight.fd = {2};
        setup.attackers = fight.fa;
        setup.defenders = fight.fd;
    }

    std::vector<int> gone;  // the campaign ships the end took for destroyed

    int end() {
        TacticalCampaignEnv env;
        env.remove_ship = [this](int ship) { gone.push_back(ship); };
        return tactical_end_of_combat(tables, setup, fight, -1, campaign, env);
    }
};

}  // namespace

TEST_CASE("tactical end: a ship without combat speed does not hang the program", "[sim][tactical]") {
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        Ended e;
        e.campaign.options.immobile_ship_end = fixed;
        RecordTable& S = e.setup.state.combat.ships;
        S.w8(1, sf::base_speed, 0);
        S.w16(1, sf::speed, 0);
        (void)e.end();
        CHECK(e.tables.ships.u8(1, kDriveDamage) == 25);  // 30 of 40 points, as at the end of the battle
        CHECK(e.setup.fault.empty() == fixed);
    }
}

TEST_CASE("tactical end: a ship held by enemy beams does not hang the program", "[sim][tactical]") {
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        Ended e;
        e.campaign.options.immobile_ship_end = fixed;
        RecordTable& S = e.setup.state.combat.ships;
        S.w8(1, sf::base_speed, 10);
        S.w16(1, sf::speed, 0);
        S.w8(2, sf::tractor_target, 1);
        S.w16(2, sf::weapon(0, sf::w_id), kWeaponSlowing);
        S.w8(2, sf::weapon(0, sf::w_count), 20);
        (void)e.end();
        CHECK(e.setup.fault.empty() == fixed);
        // with the fix the beams let go and the first drive point is added, as for any ship that stood still
        CHECK(e.tables.ships.u8(1, kDriveDamage) == (fixed ? 100 - 31 * 100 / 40 : 25));
    }
}

TEST_CASE("tactical end: a damaged drive is raised until the ship moves", "[sim][tactical]") {
    Ended e;
    RecordTable& S = e.setup.state.combat.ships;
    S.w8(1, sf::base_speed, 10);
    S.w16(1, sf::speed, 0);
    S.w16(1, sf::drive_hp, 0);
    (void)e.end();
    CHECK(e.setup.fault.empty());
    CHECK(e.tables.ships.u8(1, kDriveDamage) == 100 - 22 * 100 / 40);  // (22 - 20) x 10 / 20 = the first speed > 0
}

// A ship that has left (removed 5, order byte 2) with a drive below half: 1.31 clears the byte while it raises the
// drive for the campaign, and so takes the ship for a destroyed one (docs/re/original-bugs.md M77).
TEST_CASE("tactical end: a ship that got away with a broken drive is not lost (#1033)", "[sim][tactical]") {
    for (const bool immobile_ship_end : {false, true}) {
        for (const bool fixed : {false, true}) {
            for (const int drive : {15, 30}) {  // of 40
                CAPTURE(immobile_ship_end, fixed, drive);
                Ended e;
                CombatRules rules = classic().combat;
                rules.fix_fled_ship_saved = fixed;
                e.campaign.combat = &rules;
                e.campaign.options.immobile_ship_end = immobile_ship_end;
                RecordTable& S = e.setup.state.combat.ships;
                S.w8(1, sf::removed, 5);
                S.w8(1, sf::retreating, 2);
                S.w8(1, sf::base_speed, 10);
                S.w16(1, sf::drive_hp, drive);
                S.w16(1, sf::speed, drive > 20 ? 5 : 0);
                (void)e.end();
                CHECK(e.setup.fault.empty());
                CHECK(e.gone == (drive < 20 && !fixed ? std::vector<int>{1} : std::vector<int>{}));
            }
        }
    }
}

// The launcher of a missile changed sides while the missile flies: the missile still belongs to the first owner, but
// the computer takes it for an enemy's. The anti-missile weapon refuses stacks of its own side and keeps its shots; the
// original asks it again for ever (docs/re/original-bugs.md L11).
// The original gives the weapons their points back, but writes the few that were left into the campaign ship.
TEST_CASE("tactical end: the complete repair brings lost weapons back (#750)", "[sim][tactical]") {
    constexpr int kWeapons = 0x1C;  // per slot 8 bytes: +2 the number of the design, +3 those that work
    for (const bool fixed : {false, true}) {
        for (const bool repairs : {false, true}) {
            CAPTURE(fixed, repairs);
            Ended e;
            CombatRules rules = classic().combat;
            rules.fixes.repaired_parts_work = fixed;
            e.campaign.combat = &rules;
            RecordTable& S = e.setup.state.combat.ships;
            S.w8(1, sf::damaged_specials, 0);
            S.w8(1, sf::specials, repairs ? 1 << 3 : 0);  // a repair unit on board
            S.w8(1, sf::weapon(0, sf::w_count), 4);
            RecordTable& campaign_ships = e.setup.state.combat.ship_tab;  // the battle's copy; its end writes it back
            campaign_ships.w8(1, kWeapons + 2, 10);
            campaign_ships.w8(1, kWeapons + 3, 10);
            (void)e.end();
            CHECK(e.tables.ships.u8(1, kWeapons + 3) == (fixed && repairs ? 10 : 4));
            CHECK(e.tables.ships.u8(1, kWeapons + 2) == 10);
        }
    }
}

TEST_CASE("tactical: an anti-missile weapon at a missile of its own side does not hang the program",
          "[sim][tactical]") {
    for (const int stack_owner_is_firer : {0, 1}) {
        CAPTURE(stack_owner_is_firer);
        Ended e;
        TacticalState& s = e.setup.state;
        RecordTable& S = s.combat.ships;
        RecordTable& K = s.combat.stacks;
        for (int k = 0; k < 8; ++k) {
            S.w16(2, sf::weapon(k, sf::w_id), 0);
        }
        S.w16(2, sf::weapon(0, sf::w_id), kWeaponMissileKiller);
        S.w8(2, sf::weapon(0, sf::w_count), 2);
        S.w8(2, sf::weapon(0, sf::w_shots), 2);
        S.w8(2, sf::weapon(0, sf::w_arc), 0xF);
        S.w8(2, sf::weapon(0, sf::w_state), 1);
        S.w16(2, sf::weapon(0, sf::w_mods), 0);
        S.w16(2, sf::weapon(0, sf::w_ammo), 9);
        const int x = S.u8(2, sf::grid_x) * 20 + 25;
        const int y = S.u8(2, sf::grid_y) * 20 + 5;
        K.w16(0, mf::weapon, 14);
        K.w16(0, mf::ship, 1);
        K.w16(0, mf::owner, stack_owner_is_firer != 0 ? S.u8(2, sf::owner) : S.u8(1, sf::owner));
        K.w16(0, mf::target, 2);
        K.w8(0, mf::target_is_stack, 0);
        K.w16(0, mf::x, x);
        K.w16(0, mf::y, y);
        K.w16(0, mf::count, 200);
        TacticalBattle b(s, classic().combat, classic().tactical, {}, {});
        TacticalTestAccess::fire_at_stack(b, 2, 0);
        CHECK(S.u8(2, sf::weapon(0, sf::w_shots)) == 0);
        CHECK((K.i16(0, mf::count) == 200) == (stack_owner_is_firer != 0));
    }
}

TEST_CASE("tactical end: a monster that is still there was not beaten (#2113)", "[sim][tactical][fixes]") {
    constexpr int kCampaignDrive = 0x13, kMonster = 10, kEmpire = 0;
    for (const bool repaired : {false, true}) {
        for (const bool falls : {false, true}) {
            CAPTURE(repaired, falls);
            Ended e;
            CombatState& c = e.setup.state.combat;
            c.attacker_player = kMonster;
            c.defender_player = kEmpire;
            e.fight.attacker = kMonster;
            e.fight.defender = kEmpire;
            for (const int part : {sf::owner, sf::original_owner}) {
                c.ships.w8(1, part, kMonster);
                c.ships.w8(2, part, kEmpire);
            }
            c.ships.w8(1, sf::removed, falls ? 5 : 0);
            c.ship_tab.w8(1, kCampaignDrive, 1);  // it wanders
            CombatRules combat = classic().combat;
            combat.fix_monster_news = repaired;
            e.campaign.combat = &combat;
            std::vector<std::array<int, 3>> told;
            TacticalCampaignEnv env;
            env.monster = [&told](int side, int planet, int winner) { told.push_back({side, planet, winner}); };
            CHECK(tactical_end_of_combat(e.tables, e.setup, e.fight, -1, e.campaign, env) == -1);
            CHECK(told.size() == (falls || !repaired ? 1U : 0U));
            CHECK(std::ranges::all_of(told, [](const auto& t) { return t == std::array{kMonster, -1, kEmpire}; }));
        }
    }
}
