// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The small turn steps (docs/re/turn-sequence.md section 8, issue #141 part 4b): crew training (step 27), the star
// controller pass with the colony slot reservation (step 40) and the one-shot star discoveries (end of step 25). Pure
// integer code on the TurnState tables; the amounts are in turn.rules.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

struct TurnState;
struct LeaderRules;
class Movement;
struct MovementState;

struct TurnSmallRules {
    // Crew experience needed for crew level 0..4 (level k >= 1 is reached at column k), and the cap of the daily gain.
    std::array<std::int32_t, 5> crew_level_start{};
    std::int32_t crew_xp_cap = 0;
    // Building id whose flag at a colony below the ship adds one more point per turn.
    std::int32_t crew_training_building = 0;
    // The two skill numbers of the colony leaders that raise the crew training (plain, improved).
    std::array<std::int32_t, 2> crew_training_skills{};
    // Cash of the star specials 2 and 3 (BC).
    std::array<std::int32_t, 2> discovery_cash{};
    // Marker base of a claimed special: specials 2, 3, 7, 8 and 10 become base + empire.
    std::array<std::int32_t, 5> discovery_marker{};
    // fix.specials.claimed_system_keeps_planets (set per game, not read from files): the reset of a claimed marker
    // leaves the planet specials of the star alone.
    bool fix_claimed_system_keeps_planets = false;

    [[nodiscard]] static Expected<TurnSmallRules, std::string> from_rule_file(const RuleFile& file);
};

// Who has a ship in orbit where, as the end of step 25's search saw it (it is built before the battles and read after
// them): per star and empire a presence flag, per star the monster bits (ships of owners 8..15).
struct StarPresence {
    std::vector<std::array<std::uint8_t, 8>> ship{};  // [star][empire]
    std::vector<std::uint8_t> monsters{};             // [star]
};

// Presence of the ships in orbit (mode 0) of every star.
[[nodiscard]] StarPresence star_presence(const TurnState& state);

// Step 25, after the battles: for every star, last first, a claimed marker of the last turn is cleared (with the
// planet specials), then the one-shot special of a star with ships of an empire (and no monster) goes to one of the
// empires drawn by weight (one draw per star): cash finds are paid, the marker becomes base + empire. Specials 7 and
// 10 (a joining colony, ancient artifacts) are only marked (a note says so).
void star_discoveries(TurnState& state, const TurnSmallRules& rules, const StarPresence& presence);

// Step 27: the best crew-training skill of the colony leaders of each empire raises the crew experience of every ship
// of the empire by one plus that value per turn (and a point more for a colony building below it), capped, and the
// crew level follows.
void crew_training(TurnState& state, const TurnSmallRules& rules, const LeaderRules& leaders);

// Step 40: the controller byte of every star (the empire that holds it alone for settling) and the contested marks
// (colony bases refunded), the reservation of the free colony slots for the empires by their free planets, in
// turn order of `state.stardate` modulo the number of empires. `base_refund` = half the cost of building 11.
void star_controller_pass(TurnState& state, int base_refund);

// Step 41, first half: the contact table of every empire (+0x584) and its range marks (+0x595) are rebuilt from the
// colonies: two empires are in contact when a colony of one lies within 1.5 times the supply range of the other, a
// range mark when it lies within the plain range. A new contact sets the empire's new-contact bit (+0x58C) and counter
// (+0x58D + k) and every changed row flags the empire in `state.moved` (the "interesting" flags). `mv` works on
// `state`.
void contact_recalc(MovementState& state, const Movement& mv);

}  // namespace openmoo2::sim
