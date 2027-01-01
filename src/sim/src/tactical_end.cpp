// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The end of a tactical battle on the campaign tables (docs/re/tactical-ai.md section 13): what the combat routine
// 0x47939 does after its round loop, with the end of combat 0x4B184 and the record write-back 0x4B9E1, and the whole
// battle with AUTO for both sides. Checked against the original run in the routine oracle
// (original/tools/oracle/tactical_setup_ref.py, tests/sim/tactical_setup_played_test.cpp).
#include <algorithm>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/loop_guard.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"

namespace openmoo2::sim {

namespace {

constexpr int kShDrive = 0x13, kShWeapons = 0x1C, kShOwner = 0x63, kShShieldDamage = 0x6E, kShDriveDamage = 0x6F,
              kShComputerDamage = 0x70, kShExperience = 0x72, kShLeader = 0x74, kShDamagedSpecials = 0x76,
              kShArmourDamage = 0x7B, kShStructureDamage = 0x7D;
constexpr int kCoOutpost = 6, kCoPopulation = 0xA, kCoBuildings = 0x136;
constexpr int kLePlace = 0x35, kLeUnavailable = 0x37, kLeOwner = 0x3A;
constexpr int kPlLosses = 0x6EF, kPlKeepsOfficers = 0x1CA, kPlRepairTech = 0x11B, kPlRepairTrait = 0x8B0;
constexpr int kCampaignShip = 0x1E;

// Writes the battle's outcome into the campaign tables.
class End {
public:
    End(EconomyState& t, TacticalSetup& s, const BattleFight& f, const TacticalCampaign& c,
        const TacticalCampaignEnv& env)
        : t_(t), st_(s), s_(s.state), f_(f), c_(c), env_(env) {}

    int run(int result);

private:
    [[nodiscard]] RecordTable& R() { return s_.combat.ships; }
    void unload(TacticalBattle& tb, int i);
    void raise_drive(TacticalBattle& tb, int i);
    [[nodiscard]] std::int64_t armour_hits(int ship);

    EconomyState& t_;
    TacticalSetup& st_;
    TacticalState& s_;
    const BattleFight& f_;
    const TacticalCampaign& c_;
    const TacticalCampaignEnv& env_;
};

// The armour points the ship's design gives, with the empire's technology of now.
std::int64_t End::armour_hits(int ship) {
    DesignState ds;
    ds.players = t_.players;
    ds.ships = t_.ships;
    ds.num_ships = t_.num_ships;
    ds.num_players = c_.num_players;
    const ShipDesign sd(*c_.design, ds);
    return sd.ship_armour_hits(ship);
}

// The loop at the head of 0x4B9E1: drive points are added until the ship has a speed. It never ends for a ship that has
// none with any drive: a design without combat speed (ship +0x60 = 0, as every ship of a game with Tactical Combat off
// has) and a ship that the holding beams of a later record still hold (docs/re/original-bugs.md L10).
void End::raise_drive(TacticalBattle& tb, int i) {
    RecordTable& S = R();
    if (S.i16(i, sf::speed) > 0) {
        return;
    }
    const int drive_hp = S.i16(i, sf::drive_hp);
    const int retreating = S.u8(i, sf::retreating);  // the speed routine clears it for a ship without speed
    const auto keep = [&S, i, drive_hp, retreating] {
        S.w16(i, sf::drive_hp, drive_hp);
        S.w8(i, sf::retreating, retreating);
    };
    if (c_.options.immobile_ship_end) {
        for (int j = 0; j < s_.combat.count; ++j) {  // the battle is over: nobody holds the ship any more
            if (S.u8(j, sf::tractor_target) == i) {
                S.w8(j, sf::tractor_target, 0xFF);
            }
        }
        S.w16(i, sf::drive_hp, S.i16(i, sf::drive_max));
        const bool moves = tb.combat().current_speed(i) > 0;
        keep();
        if (!moves) {
            return;  // no drive repair gives it a speed: its drive stays as it is
        }
    }
    // the speed depends on the drive points alone here, so after every value of the word nothing new can come
    core::LoopGuard guard{"combat.unload_drive", 0x10000};
    while (S.i16(i, sf::speed) <= 0) {
        if (!guard.step()) {
            keep();
            st_.fault = "ship " + std::to_string(S.i16(i, kCampaignShip)) +
                        " cannot move with any drive: the original would hang at the end of this battle";
            OPENMOO2_LOG_WARN("sim", "battle end: {}", st_.fault);
            return;
        }
        S.w16(i, sf::drive_hp, S.i16(i, sf::drive_hp) + 1);
        S.w16(i, sf::speed, tb.combat().current_speed(i));
    }
}

// 0x4B9E1: a record back into its campaign ship
void End::unload(TacticalBattle& tb, int i) {
    RecordTable& S = R();
    const int ship = S.i16(i, kCampaignShip);
    if (ship == -1) {
        return;
    }
    raise_drive(tb, i);
    OPENMOO2_LOG_TRACE("sim", "battle end: record {} back to campaign ship {}", i, ship);
    if (S.i16(i, sf::drive_max) < S.i16(i, sf::drive_hp)) {
        S.w16(i, sf::drive_hp, S.i16(i, sf::drive_max));
    }
    RecordTable& sh = t_.ships;
    if (sh.u8(ship, kShOwner) != S.u8(i, sf::owner)) {
        sh.set_mark(ship, 0);  // captured: it leaves the group of its campaign
        // fix.leaders.captured_on_the_way: who was still travelling to it is not in the battle and goes home.
        const int leader = sh.i16(ship, kShLeader);
        if (c_.combat->fix_captured_on_the_way && leader > -1 && t_.leaders.i8(leader, kLeUnavailable) > 0) {
            OPENMOO2_LOG_DEBUG("sim", "battle end: ship {} is taken, leader {} on the way to it goes home", ship,
                               leader);
            env_.officer_pool(leader);
        }
    }
    sh.w8(ship, kShOwner, S.u8(i, sf::owner));
    for (int k = 0; k < 8; ++k) {
        sh.w8(ship, kShWeapons + 8 * k + 3, S.u8(i, sf::weapon(k, sf::w_count)));
    }
    for (int k = 0; k < 5; ++k) {
        sh.w8(ship, kShDamagedSpecials + k, S.u8(i, sf::damaged_specials + k));
    }
    sh.w16(ship, kShStructureDamage, S.i16(i, sf::structure_damage));
    sh.w16(ship, kShArmourDamage, s16(armour_hits(ship) - S.i16(i, sf::armour)));
    sh.w8(ship, kShComputerDamage, 0);
    if (S.i16(i, sf::shield_hp_max) > 0) {
        sh.w8(ship, kShShieldDamage, 100 - S.i16(i, sf::shield_hp) * 100 / S.i16(i, sf::shield_hp_max));
    }
    if (S.i16(i, sf::drive_max) > 0) {
        sh.w8(ship, kShDriveDamage, 100 - S.i16(i, sf::drive_hp) * 100 / S.i16(i, sf::drive_max));
    }
}

// Losses, officers, repairs, relations, experience and ship records; returns the result (666 counts as 0).
int End::run(int result) {
    const EmpireLayout& lay = layout_of(t_.players);
    // the battle's tables are the campaign's again
    t_.players = s_.combat.players;
    t_.leaders = s_.combat.leaders;
    t_.ships = s_.combat.ship_tab;
    // What a raid of the story does is no matter of the game's own counters and events (#2928). Asked before a
    // ship goes or is captured, for it loses its mark then.
    const bool own_attackers = some_not_raiding(t_.ships, st_.attackers),
               own_defenders = some_not_raiding(t_.ships, st_.defenders);
    t_.colonies = s_.combat.colony_tab;
    t_.planets = s_.planets;
    t_.rng = s_.combat.rng;
    const int colony = s_.combat.colony_slot;
    int lost = st_.population;
    if (colony != -1 && st_.screen) {
        lost = s16(lost - t_.colonies.u8(colony, kCoPopulation));
    }
    // 0x4B184 (star, population lost, result)
    const int att = s_.combat.attacker_player;
    const int def = s_.combat.defender_player;
    const int r16 = s16(result);
    int winner = def;
    if (r16 >= 0) {
        winner = r16 == 666 ? -1 : att;
    }
    OPENMOO2_LOG_DEBUG("sim", "battle end: result {}, winner side {}, attacker {}, defender {}, colony {}", r16, winner,
                       att, def, colony);
    TacticalBattle tb(s_, *c_.combat, *c_.tactical, c_.pictures, c_.options);
    RecordTable& S = R();
    // The ship losses of both sides, counted for relations and experience.
    int att_hulls = 0;  // hull classes + 1 of the attacker's ships lost
    int def_hulls = 0;
    int att_losses = 0;  // 2 << hull class per ship lost
    int def_losses = 0;
    std::vector<int> keep;  // officers of lost ships whose empire keeps them
    const auto engineer = [&tb, &S, this](int side) {
        int best = 0;
        for (int j = 0; j < s_.combat.count; ++j) {
            if (S.u8(j, sf::owner) == (side & 0xFFFF) && S.u8(j, sf::departed) == 0 && S.u8(j, sf::removed) == 0 &&
                S.i16(j, sf::leader) > -1) {
                best = std::max(best, s16(tb.combat().leader_engineer(S.i16(j, sf::leader))));
            }
        }
        return best;
    };
    for (int i = 1; i < s_.combat.count; ++i) {
        // the special devices of every record are reset (0x4C9F6)
        S.w8(i, sf::stasis_by, 0xFF);
        S.w8(i, sf::black_hole_by, 0xFF);
        S.w16(i, sf::absorbed_energy, 0);
        S.w8(i, sf::vortex_turns, 0);
        S.w8(i, sf::flag_48, 0);
        S.w8(i, sf::flag_49, 0);
        S.w16(i, sf::web_damage, 0);
        S.w8(i, sf::tractor_target, 0xFF);
        S.w8(i, sf::cloak_state + 1, 0);
        Combat& cmb = tb.combat();
        if (cmb.has_special(i, 6) != 0) {
            S.w8(i, sf::cloak_state, 1);
        } else if (cmb.has_special(i, 0x17) != 0) {
            S.w8(i, sf::cloak_state, 4);
            S.w8(i, sf::cloak_state + 1, 10);
        } else {
            S.w8(i, sf::cloak_state, 0);
        }
        for (const auto& [sp, kind] : {std::pair<int, int>{0x10, 0}, std::pair<int, int>{0xC, 1}}) {
            if (cmb.has_special(i, sp) != 0) {
                for (int k = 0; k < 8; ++k) {
                    if (c_.combat->weapon(S.i16(i, sf::weapon(k, sf::w_id))).kind == kind) {
                        S.w8(i, sf::weapon(k, 10), 1);
                    }
                }
            }
        }
        if (cmb.is_base(i) && (S.u8(i, sf::removed) == 5 || S.u8(i, sf::owner) != def)) {
            // an orbital base that was destroyed or taken: the colony loses its station building
            if (f_.star != c_.num_stars) {
                for (const int id : {40, 8, 41}) {
                    if (t_.colonies.u8(colony, kCoBuildings + id) != 0) {
                        t_.colonies.w8(colony, kCoBuildings + id, 0);
                        env_.building_lost(colony, id);
                        OPENMOO2_LOG_DEBUG("sim", "battle end: colony {} loses its orbital base (building {})", colony,
                                           id);
                        break;
                    }
                }
            }
            continue;
        }
        // Lost: destroyed and not fled, or left in the hands of the loser.
        const bool lost_ship = (S.u8(i, sf::removed) == 5 && S.u8(i, sf::retreating) != 2) ||
                               (S.u8(i, sf::departed) != 0 && S.u8(i, sf::owner) != (winner & 0xFFFF)) ||
                               (lay.special(S.u8(i, sf::owner)) && S.u8(i, sf::owner) != S.u8(i, sf::original_owner));
        if (lost_ship) {
            S.w8(i, sf::removed, 5);
            OPENMOO2_LOG_DEBUG("sim", "battle end: record {} (campaign ship {}) of side {} is lost", i,
                               S.i16(i, kCampaignShip), S.u8(i, sf::owner));
            const int hull = S.u8(i, sf::hull_class);
            if (S.u8(i, sf::owner) == att) {
                att_hulls = s16(att_hulls + hull + 1);
                att_losses = s16(att_losses + (1 << ((hull + 1) & 31)));
            } else {
                def_hulls = s16(def_hulls + hull + 1);
                def_losses = s16(def_losses + (1 << ((hull + 1) & 31)));
            }
            const int leader = S.i16(i, sf::leader);
            if (S.i16(i, kCampaignShip) != -1 && leader > -1) {
                if (t_.leaders.i8(leader, kLeUnavailable) < 1) {
                    if (t_.players.u8(S.u8(i, sf::owner), kPlKeepsOfficers) == 3) {
                        keep.push_back(leader);
                        t_.ships.w16(S.i16(i, kCampaignShip), kShLeader, -1);
                    } else {
                        env_.officer_remove(leader);
                    }
                } else {
                    env_.officer_pool(leader);
                }
            }
            continue;
        }
        // A surviving ship is repaired fully if it has the repair special, an engineer is left or its empire repairs.
        const int owner = S.u8(i, sf::owner);
        const bool repair = tb.combat().has_special(i, 3) == 1 || engineer(owner) > 0 ||
                            (!lay.special(owner) &&
                             (t_.players.u8(owner, kPlRepairTech) == 3 || t_.players.u8(owner, kPlRepairTrait) != 0));
        if (repair) {
            for (int k = 0; k < 0x36; ++k) {
                S.w8(i, sf::drive_hp + k, S.u8(i, sf::drive_max + k));
            }
            for (int k = 0; k < 5; ++k) {
                S.w8(i, sf::damaged_specials + k, 0);
            }
            S.w16(i, sf::structure_damage, 0);
            if (S.i16(i, kCampaignShip) != -1) {
                if (c_.combat->fixes.repaired_parts_work) {  // 1.31 forgets the lost weapons
                    for (int k = 0; k < 8; ++k) {
                        S.w8(i, sf::weapon(k, sf::w_count),
                             t_.ships.u8(S.i16(i, kCampaignShip), kShWeapons + 8 * k + 2));  // as designed
                    }
                }
                S.w16(i, sf::armour, s16(armour_hits(S.i16(i, kCampaignShip))));
            }
        }
        unload(tb, i);
    }
    // Ship losses, the biological weapon penalty and what the attack does to the relations.
    int amount_att = def_hulls;
    if (!lay.special(att)) {
        if (s_.bio_hit != 0) {
            env_.bio_penalty(att, f_.star, lost);
        }
        if (!lay.special(def)) {
            t_.players.w16_of(att, kPlLosses, def, t_.players.i16_of(att, kPlLosses, def) + att_losses);
            t_.players.w16_of(def, kPlLosses, att, t_.players.i16_of(def, kPlLosses, att) + def_losses);
            if (amount_att < 1) {
                amount_att = 1;
            }
            if (s16(lost) > 0 && s_.fired != 0) {
                env_.relations(-10000, att, def, 10, f_.star, s16(lost));
            }
            if (s_.fired != 0) {
                env_.relations(s16(amount_att * -15), att, def, 11, f_.star, 0);
            }
        }
    }
    // experience of the winner's officers and ships: half the hull classes the other side lost, at least 1
    const int xp = std::max(1, (winner == att ? amount_att : att_hulls) / 2);
    for (int i = 1; i < s_.combat.count; ++i) {
        if ((S.u8(i, sf::removed) == 0 || S.u8(i, sf::retreating) == 2) && S.i16(i, sf::leader) != -1 &&
            S.u8(i, sf::owner) == (winner & 0xFFFF) && S.i16(i, kCampaignShip) != -1) {
            env_.experience(winner, S.i16(i, sf::leader), xp);
        }
    }
    // Officers that were saved from lost ships move to another ship of their empire, else to the pool or die.
    for (const int leader : keep) {
        bool placed = false;
        bool same = false;
        for (int i = 1; i < s_.combat.count && !placed; ++i) {
            if (S.u8(i, sf::removed) == 5 && S.u8(i, sf::retreating) != 2) {
                continue;
            }
            const int ship = S.i16(i, kCampaignShip);
            if (ship == -1 || t_.leaders.i8(leader, kLeOwner) != S.u8(i, sf::owner)) {
                continue;
            }
            if (t_.ships.i16(ship, kShLeader) == -1) {
                t_.ships.w16(ship, kShLeader, leader);
                S.w16(i, sf::leader, leader);
                t_.ships.w16(t_.leaders.i16(leader, kLePlace), kShLeader, -1);
                placed = true;
                t_.leaders.w16(leader, kLePlace, ship);
            }
            same = true;
        }
        if ((placed || same) && t_.leaders.i8(leader, kLeOwner) == winner) {
            env_.experience(winner, leader, xp);
        }
        if (!placed) {
            if (same) {
                env_.officer_pool(leader);
            } else {
                env_.officer_remove(leader);
            }
        }
    }
    // Lost ships leave the campaign; surviving winners get the experience.
    for (int i = 1; i < s_.combat.count; ++i) {
        const int ship = S.i16(i, kCampaignShip);
        if (f_.star == c_.num_stars && lay.is(SpecialOwner::invaders, S.u8(i, sf::owner)) &&
            S.u8(i, sf::removed) == 5 && S.u8(i, sf::drive) != 0) {
            env_.antaran(S.u8(i, sf::hull_class), true);  // a ship of the extra star's defence
        } else if (S.u8(i, sf::removed) == 5 && ship != -1 && S.u8(i, sf::retreating) != 2) {
            if (lay.is(SpecialOwner::invaders, S.u8(i, sf::owner)) && !ship_raids(t_.ships, ship)) {
                env_.antaran(S.u8(i, sf::hull_class), false);
            }
            if (t_.ships.i16(ship, kShLeader) >= 0) {
                env_.officer_pool(t_.ships.i16(ship, kShLeader));
            }
            env_.remove_ship(ship);
        } else if (S.u8(i, sf::owner) == (winner & 0xFFFF) && ship != -1) {
            t_.ships.w16(ship, kShExperience, t_.ships.i16(ship, kShExperience) + xp);
        }
    }
    // A colony without people and buildings is gone.
    if (colony != -1 && t_.colonies.u8(colony, kCoOutpost) == 0 && t_.colonies.u8(colony, kCoPopulation) == 0) {
        bool any = false;
        for (int k = 0; k < 0x31 && !any; ++k) {
            any = t_.colonies.u8(colony, kCoBuildings + k) != 0;
        }
        if (!any) {
            OPENMOO2_LOG_DEBUG("sim", "battle end: colony {} is destroyed", colony);
            env_.destroy_colony(colony);
        }
    }
    // after 0x4B184: the monster bookkeeping
    const std::vector<int>& fa = st_.attackers;
    const std::vector<int>& fd = st_.defenders;
    if (own_defenders && (r16 == 1 || r16 == 666) && !lay.special(att) && lay.from_monsters(def) && !fd.empty() &&
        t_.ships.u8(fd.front(), kShDrive) != 0) {
        env_.monster(def, -1, att);
    }
    if (own_attackers && (r16 == -1 || r16 == 666) && !lay.special(def) && lay.from_monsters(att) && !fa.empty() &&
        t_.ships.u8(fa.front(), kShDrive) != 0) {
        // fix.events.monster_news: the rounds ran out and it is still there, so nobody has beaten it (#2113).
        bool lives = false;
        for (int i = 1; i < s_.combat.count; ++i) {
            lives = lives || (S.u8(i, sf::owner) == (att & 0xFFFF) && S.u8(i, sf::removed) != 5);
        }
        if (!c_.combat->fix_monster_news || !lives) {
            env_.monster(att, -1, def);
        }
    }
    return r16 == 666 ? 0 : r16;
}

}  // namespace

// The end of combat on the campaign tables (for the screen, after the last round).
int tactical_end_of_combat(EconomyState& tables, TacticalSetup& setup, const BattleFight& fight, int result,
                           const TacticalCampaign& campaign, const TacticalCampaignEnv& env) {
    return End(tables, setup, fight, campaign, env).run(result);
}

// A whole tactical battle with AUTO: set-up, rounds, end. nullopt if it cannot be played (`why` says why).
std::optional<int> campaign_tactical_battle(EconomyState& tables, const BattleFight& fight,
                                            const TacticalCampaign& campaign, const TacticalCampaignEnv& env,
                                            std::string* why) {
    TacticalSetup setup = tactical_setup(tables, fight, campaign, env);
    if (!setup.unsupported.empty()) {
        if (why != nullptr) {
            *why = setup.unsupported;
        }
        OPENMOO2_LOG_WARN("sim", "tactical battle at star {} cannot be set up: {}", fight.star, setup.unsupported);
        return std::nullopt;
    }
    int result = setup.result;
    if (setup.screen && result == 0) {  // the winner check before the loop may end it at once
        TacticalBattle battle(setup.state, *campaign.combat, *campaign.tactical, campaign.pictures, campaign.options);
        battle.on_colony_hits(setup.colony_hits);
        const TacticalBattle::Outcome out = battle.play(1000);
        if (!battle.unsupported().empty() || out.result == 0) {
            if (why != nullptr) {
                *why = battle.unsupported().empty() ? std::string{"the battle did not end"} : battle.unsupported();
            }
            OPENMOO2_LOG_WARN("sim", "tactical battle at star {} broken off after {} rounds: {}", fight.star,
                              out.rounds,
                              battle.unsupported().empty() ? std::string{"it did not end"} : battle.unsupported());
            return std::nullopt;
        }
        result = out.result;
    }
    OPENMOO2_LOG_DEBUG("sim", "tactical battle at star {}: result {}, fought: {}", fight.star, result, setup.screen);
    return tactical_end_of_combat(tables, setup, fight, result, campaign, env);
}

}  // namespace openmoo2::sim
