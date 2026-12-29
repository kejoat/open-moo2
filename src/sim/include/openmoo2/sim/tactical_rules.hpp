// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Rule values, options and settings of the tactical battle (docs/re/tactical-ai.md, issue #187): what the turn and the
// app hand to the battle, without the battle's state and routines (tactical.hpp, tactical_campaign.hpp).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

inline constexpr int kTacticalSides =
    kMostSides;  // places per side (EmpireLayout::side_index): empires, then the others

// Rule values of the tactical battle beyond CombatRules, from the same rule files (combat.* and leaders.* entries).
struct TacticalRules {
    // The four words after the range damage table: the computer player's estimate at range 12 reads the two range
    // tables past their end (bands 9..12 of the damage change; the to-hit change of bands 9..12 is the damage row).
    std::array<std::int32_t, 4> range_tail{};
    std::array<std::int32_t, 9> hit_radius{};     // by hull class: pixels within which a stack reaches a ship
    RuleMatrix<9, 2> hull_tactical{};             // by hull class: structure points, explosion value
    RuleMatrix<5, 25> explosion_front{};          // by explosion kind: blast front radius per frame
    std::array<std::int32_t, 6> shield_tech{};    // technology number of shield type 1..5
    std::array<std::int32_t, 7> drive_tech{};     // technology number of drive 1..6
    std::array<std::int32_t, 6> computer_tech{};  // technology number of computer 1..5
    std::array<std::int32_t, 6> officer_level{};  // experience at which officer level 0..5 starts
    std::int32_t no_famous_leader = 0;            // a leader that never counts as famous
    std::array<std::int32_t, 3> planet_shield{};  // shield points of the planetary shield buildings 28, 23, 24
    // the shield level the estimates read for those buildings (docs/re/original-bugs.md Q15)
    std::array<std::int32_t, 3> planet_shield_level{};

    [[nodiscard]] static Expected<TacticalRules, std::string> from_rule_file(const RuleFile& file);
};

// Width and frame count of the explosion pictures by kind 0..4 (the player's own graphics, read by the caller): the
// blast radius is half the width, and with the effects on the animation runs over the frames (Q8).
struct EffectPicture {
    int width = 0;
    int frames = 0;
};
// The pictures of all five explosion kinds.
using EffectPictures = std::array<EffectPicture, 5>;

// Rule options of the tactical battle (ADR 0006; off = the original 1.31 behaviour, docs/re/original-bugs.md Q8, Q9).
struct TacticalOptions {
    friend bool operator==(const TacticalOptions&, const TacticalOptions&) = default;
    // fix.combat.explosion_draws: the shaking of ships near an explosion, the small explosion's sound pick and the
    // teleport animation draw nothing from the game's random stream, and the exploding ship is gone before its blast
    // hits (as at the end of the animation), so the battle depends neither on the effects setting nor on the picture
    // frame counts.
    bool explosion_draws = false;
    // fix.combat.screen_independent_rules: the rules are those of the played game with the effects on (weapon arcs,
    // explosions, the retreat flight, stacks hit by beams) whatever the effects setting, and the view snap no longer
    // fills the move grid: the grid is filled again after every destroyed ship instead.
    bool screen_independent_rules = false;
    // fix.combat.immobile_ship_end: at the end of a battle all holding beams let go, and a ship without combat speed
    // keeps its drive points; without it a loop guard ends the original's endless loop (docs/re/original-bugs.md L10).
    bool immobile_ship_end = false;
    // opt.tech.cloak_expires_for_all_players: with the ship initiative option the update at the end of a turn (cloaks
    // that wear off or come back, used shots, point-defence range) covers the ships of every side, not only player 0's.
    bool initiative_updates_all_sides = false;
    // fix.combat.fast_ships_without_drive: a ship of an empire without a drive is no orbital base, and it moves with
    // the bonus of its race.
    bool fast_without_drive = false;
    // opt.combat.special_destroys_with_initiative: with the ship initiative option the ships held by the weapon of
    // Combat::vortex_turn count their turns and are destroyed, as without the option.
    bool initiative_vortex_counts = false;
    // fix.combat.point_defence_off: a person can switch a weapon off completely, also against missiles and fighters.
    bool defence_off = false;
    // opt.combat.auto_may_retreat: a person's side on AUTO gives a hopeless battle up by the computer players' rule.
    bool auto_may_retreat = false;
    // fix.combat.sphere_reach: a sphere weapon can be aimed at exactly the targets its blast reaches.
    bool sphere_reach = false;
    // fix.combat.planet_range: the distance to the planet is that to its nearest square, not to its upper left part.
    bool planet_range = false;
    // fix.combat.jump_reach: a jump goes 20 squares at most, whatever the ship's speed; farther away the ship flies.
    bool jump_reach = false;
    // fix.combat.jump_breaks_beam: holding beams let go after a jump out of their reach, as after a flight.
    bool jump_breaks_beam = false;
    // fix.combat.battle_signs: label, weapon colour, missile pictures and the leader's cry fit what happens (picture
    // and sound only).
    bool true_signs = false;
    // fix.combat.black_hole_retreat: a ship that cannot move at the start of its turn does not leave.
    bool black_hole_retreat = false;
    // fix.combat.captured_retreat: a ship that is taken while it turns to leave stays.
    bool captured_retreat = false;
    // fix.combat.ship_without_shots: a ship that can never fire again, or that can still board, waits for an order.
    bool stay_without_shots = false;
    // fix.invaders.home_fighters: the ships at the invaders' home carry the fighters their class has when it attacks.
    bool home_fighters = false;
    // fix.combat.turn_missile_warning: the missile warning also stops a turn on the spot.
    bool turn_warning = false;
    // fix.combat.captured_ship_rests: a ship taken in this battle cannot be chosen by an empire that cannot use it.
    bool captured_ship_rests = false;
    // fix.combat.board_once: the order to board asks, too, whether the ship has boarded in this turn.
    bool board_once = false;
    // fix.combat.last_ship_ends_turn: with ship initiative the end of a side's turn counts for its last ship, too.
    bool last_ship_ends_turn = false;
    // fix.combat.modes_hold_fire: while SCAN or BOARD is lit, no click fires at a missile or fighter stack.
    bool modes_hold_fire = false;
    // fix.combat.fighters_own_target: fighters sent after a stack follow only that stack, and none start when the
    // volley has already shot it down.
    bool fighters_own_target = false;
    // fix.combat.ships_on_the_map: when defenders would stand outside the map, they fill the room beside the planet.
    bool ships_on_the_map = false;
};
[[nodiscard]] TacticalOptions tactical_options_from(const std::vector<std::string>& enabled);

// Rule values of the set-up beyond the tables of combat.hpp and design_rules.hpp (combat.* entries).
struct TacticalSetupRules {
    RuleMatrix<9, 3> hull_internal{};  // by hull class: computer, drive and shield hit points
    // The extra star's own ships by hull class 0..4 and its fortress (row 5), docs/re/tactical-ai.md 17.
    RuleMatrix<6, 4> home_ship{};     // marines, armour, structure, base speed
    RuleMatrix<6, 8> home_special{};  // special numbers, 0 = none
    RuleMatrix<5, 5> home_jammer{};   // by difficulty 0..4: one more special, 0 = none
    RuleMatrix<25, 6> home_weapon{};  // row of home_ship, weapon, count, arc, modifications, ammunition

    [[nodiscard]] static Expected<TacticalSetupRules, std::string> from_rule_file(const RuleFile& file);
};

// The option bytes of the game settings the battle copies (0 / 1 each), with the original's defaults: only the missile
// warning is on. It counts in the rules: with it on a ship, also one moved by AUTO or the computer, stops before it is
// hit.
struct TacticalSettings {
    int speed = 0;           // the faster flight (word "super fast")
    int legal_boxes = 0;     // the move boxes on the grid (screen only)
    int impact_warning = 1;  // the missile impact test of a move
    int shields = 0;         // the shield pictures (screen only, kept in a word the rules leave alone)
    int grid = 0;            // the grid lines (screen only)
    int initiative = 0;      // the ship initiative option (docs/re/tactical-ai.md section 19)
    int half_pace = 0;       // Remake: the pace between normal and fast (screen only, #2427)
};

}  // namespace openmoo2::sim
