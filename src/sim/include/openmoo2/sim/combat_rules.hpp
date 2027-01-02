// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the combat rules, built from data/rules/<set>/combat.rules (docs/re/combat.md, issue #120).
// Plain data, no I/O; see economy_rules.hpp for the pattern. Weapons are addressed by id (row of the weapon table),
// the numbers of the ground fight tables by technology number; which weapon or special does what stays in the code.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/battle_rule_defaults.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/damage_fixes.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/kept16.hpp"

namespace openmoo2::sim {

// Rows of the weapon and component tables.
inline constexpr std::size_t kCombatWeaponCount = 46;
inline constexpr std::size_t kCombatComponentCount = 39;

// Columns of the weapon table.
struct CombatWeapon {
    std::int32_t kind = 0;    // 0 beam, 1 missile, 2 torpedo, 3 bomb, 4 fighter, 5 special
    std::int32_t reload = 0;  // shots a torpedo slot holds after firing
    std::int32_t flags = 0;   // combat flags (docs/re/combat.md section 10)
    std::int32_t dmin = 0;
    std::int32_t dmax = 0;
};

// Who is lost when two ships that hold each other in black holes are due in the same round (#756): as in the original
// the one of the side that is counted first, which frees the other; both; or the defender's.
enum class BlackHoleTie : std::uint8_t { as_original, all_lost, defender_lost };

// How much the distance lowers the chance of a beam to hit (#731, #1699): a part of the original's effect, the
// original's, or more, so that a strong attack can miss from far away, too (Combat::beam_threshold, least_throw).
enum class DistanceWeight : std::uint8_t { very_weak, weak, as_original, strong, very_strong };

// The weapon behaviour rows that mods can change in the Remake.
struct CombatBattleValues {
    friend bool operator==(const CombatBattleValues&, const CombatBattleValues&) = default;
    std::array<std::int32_t, 4> missile_speed = battle_rule_defaults::missile_speed.values;
    std::array<std::int32_t, 4> missile_defence = battle_rule_defaults::missile_defence.values;
    std::array<std::int32_t, 4> missile_hp = battle_rule_defaults::missile_hp.values;
    std::array<std::int32_t, 4> fighter_speed = battle_rule_defaults::fighter_speed.values;
    std::array<std::int32_t, 4> fighter_hp = battle_rule_defaults::fighter_hp.values;
    std::array<std::int32_t, 4> fighter_shots = battle_rule_defaults::fighter_shots.values;
    std::array<std::int32_t, 2> flyer_defence = battle_rule_defaults::flyer_defence.values;
    std::array<std::int32_t, 1> torpedo_hp = battle_rule_defaults::torpedo_hp.values;
    std::array<std::int32_t, 2> torpedo_loss = battle_rule_defaults::torpedo_loss.values;
    std::array<std::int32_t, 9> tractors = battle_rule_defaults::tractors.values;
    std::array<std::int32_t, 2> reach = battle_rule_defaults::reach.values;
    std::array<std::int32_t, 1> tractor_reach = battle_rule_defaults::tractor_reach.values;
    std::array<std::int32_t, 5> blast_ships = battle_rule_defaults::blast_ships.values;
    std::array<std::int32_t, 5> blast_stacks = battle_rule_defaults::blast_stacks.values;
    std::array<std::int32_t, 4> speed_bonus = battle_rule_defaults::speed_bonus.values;
    std::array<std::int32_t, 1> minimum_speed = battle_rule_defaults::minimum_speed.values;
};

// The combat values of one rule set.
struct CombatRules : CombatBattleValues {
    friend bool operator==(const CombatRules&, const CombatRules&) = default;
    std::array<std::int32_t, 9> range_to_hit{};   // by range band
    std::array<std::int32_t, 9> range_damage{};   // by range band
    RuleMatrix<5, 4> crew{};                      // by crew level: experience, attack, defence, boarding column
    RuleMatrix<kCombatWeaponCount, 5> weapons{};  // by weapon id: kind, reload, flags, minimum, maximum
    std::array<std::int32_t, 6> shield_level{};
    std::array<std::int32_t, 9>
        net_chance{};  // by hull class: percent chance that the defender's minefield hits a ship
    std::array<std::int32_t, 6> computer_attack{};
    bool stop_sums = false;  // the game has numbers of its own (mods): sums stay in 16 bits (#1984, kept16.hpp)
    std::array<std::int32_t, 7> armour_bonus{};  // hit point bonus percent by armour type
    RuleMatrix<9, 6> hull{};                     // by hull class: beams, missiles, specials, bombs, defence, hit points
    RuleMatrix<kCombatComponentCount, 2> component{};  // by ship component: kind, value
    RuleMatrix<7, 3> ground_armour{};                  // by level: technology, two stat bytes
    RuleMatrix<6, 3> ground_rifle{};
    RuleMatrix<2, 3> ground_shield{};
    // Fixes of the game's rule options, not read from files (false = the original 1.31 behaviour)
    bool fix_damage_quirks = false;        // fix.combat.damage_quirks
    bool fix_out_of_range_shot = false;    // fix.combat.out_of_range_reads
    DamageFixes fixes{};                   // faults of damage and special weapons
    bool fix_system_exact_damage = false;  // fix.combat.system_exact_damage
    bool fix_raid_last_system = false;     // fix.combat.raid_last_system
    bool fix_capture_crew = false;         // fix.combat.capture_crew
    bool fix_broken_weapon_fires = false;  // fix.combat.broken_weapon_fires
    bool fix_fled_ship_saved = false;      // fix.combat.fled_ship_saved
    bool fix_initiative_fraction = false;  // fix.combat.initiative_fraction
    bool fix_troop_numbers = false;        // fix.ui.troop_numbers: the governor in the troops' boxes
    bool fix_ship_numbers = false;         // fix.ui.ship_numbers: screens show what the battle counts with
    bool fix_bombing_loads = false;        // fix.combat.bombing_loads (#835)
    bool fix_minefield_winner = false;     // fix.combat.minefield_winner (#833)
    bool fix_lost_colony_retreat = false;  // fix.combat.lost_colony_retreat (#1629)
    bool fix_guardian_must_fall = false;   // fix.combat.guardian_must_fall (#2111)
    bool fix_captured_on_the_way = false;  // fix.leaders.captured_on_the_way (#816)
    bool fix_monster_news = false;   // fix.events.monster_news: every end, and only a real one (#825, #2113, #2115)
    bool fix_waste_for_all = false;  // fix.events.waste_for_all (#826)
    bool whole_numbers = false;  // use_whole_numbers: the biological hits stop at 32,767, the captured people at 65,535
    DistanceWeight distance = DistanceWeight::as_original;  // opt.combat.distance_counts_* (#731, #1699)
    BlackHoleTie black_hole_tie{};                          // opt.combat.black_holes_* (#756)
    bool computer_destroys_planets = false;                 // opt.combat.computer_destroys_planets (#1499)
    bool officers_help_fighters = false;                    // opt.combat.officers_help_fighters (#760)
    std::array<std::int32_t, 6> ground_no_player{};  // armour a, b, rifle a, b, shield a, b of a side that is no player

    // Damage lost per 20 pixels, for the two weapons that dissipate in flight.
    [[nodiscard]] int dissipation(int weapon) const noexcept {
        return weapon == 0x14 ? torpedo_loss[0] : weapon == 0x28 ? torpedo_loss[1] : 0;
    }

    // The old estimates used a fixed loss. Keep that estimate unless this weapon's loss was changed.
    [[nodiscard]] bool has_own_dissipation(int weapon) const noexcept { return dissipation_change(weapon) != 0; }

    [[nodiscard]] int dissipation_change(int weapon) const noexcept {
        return weapon == 0x14   ? torpedo_loss[0] - battle_rule_defaults::torpedo_loss.values[0]
               : weapon == 0x28 ? torpedo_loss[1] - battle_rule_defaults::torpedo_loss.values[1]
                                : 0;
    }

    // A weapon's row; an unknown id gives zeros.
    [[nodiscard]] CombatWeapon weapon(std::int32_t id) const noexcept {
        if (id < 0 || id >= static_cast<std::int32_t>(kCombatWeaponCount)) {
            return {};
        }
        const auto& r = weapons[static_cast<std::size_t>(id)];
        return {r[0], r[1], r[2], r[3], r[4]};
    }

    // Reads and validates every combat.* and ground.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<CombatRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
