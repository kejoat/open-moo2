// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the diplomacy code asks the galaxy tables (DiplomacyHooks): the officers' bonuses, the systems an empire may
// offer, where fleets stand at foreign colonies, how far two empires overlap. Shared by the turn loop and the player's
// commands. `players` is always the table with the data (the turn state's, or the one the diplomacy port borrowed).
#include <array>
#include <vector>

#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// The bonuses of the best officer of every empire: the diplomacy value added to the AI's answer score (callee of the
// answer routine, docs/re/leaders.md skills 4 and 5) and the treaty factor (skills 50 and 51, 0x101BA4). They only
// depend on the leader table, which no diplomacy command changes.
struct OfficerBonuses {
    PerEmpire<int> diplomacy{};
    PerEmpire<int> treaty{};
};

[[nodiscard]] OfficerBonuses officer_bonuses(TurnState& ts, RecordTable& players, const TurnRules& rules);

// 0xFF666: the star is within the supply of the empire (or of an ally), range = the empire's ship range.
[[nodiscard]] bool star_in_range(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int player);

// 0xE5CD4 and the sort of 0xE5BE3: the stars `giver` may offer to `taker` in a counter-offer, the giver's population
// there ascending (the byte sum wraps; the C library's sort decides equal ones). The stars are those the giver
// colonised, within the supply of the taker or its allies (0xFF5F8), without a colony of the giver that has the
// colony flag +0x13F; a giver with one colonised star only offers nothing.
[[nodiscard]] std::vector<int> offer_star_candidates(TurnState& ts, RecordTable& players, const TurnRules& rules,
                                                     int giver, int taker);

// 0xE4A09: the empire `giver` may hand the star over to `taker`: it is not the giver's home system, nothing is marked
// between the two yet, the star is in the taker's range and the giver keeps a colony somewhere else.
[[nodiscard]] bool may_hand_over(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int giver,
                                 int taker);
// 0xE4AB3: marks the star as handed over from `giver` to `taker` (the turn change moves the colonies).
void hand_over(TurnState& ts, int star, int giver, int taker);
// The end of the AI data pass (0xD3D34, turn step 5): what a computer empire offered in a battle of the last turn (mark
// 8 + empire) becomes a hand-over when both still live and the star may be given; step 23 then moves its colonies.
void give_up_beaten_stars(TurnState& ts, const TurnRules& rules);

// 0xDBDB8: the number of systems with a colony of `b` at which a warship of `a` stands or to which one is on its way.
[[nodiscard]] int systems_with_fleet(const TurnState& ts, int a, int b);

// 0xE5B17: the sum of the largest populations (for the empire's own race) of the empire's colonies, outposts excluded.
[[nodiscard]] int colony_capacity(TurnState& ts, RecordTable& players, const TurnRules& rules, int empire);

// 0xDCB47: over the systems with a colony of `b`: 5 for each where `a` has one too, else 1 if it is in `a`'s range.
[[nodiscard]] int star_overlap(TurnState& ts, RecordTable& players, const TurnRules& rules, int a, int b);

// Sets the lookups above in `hooks` that are not set yet (all but near_colony, which needs the AI's fleet tables).
// They read the player table the diplomacy port borrowed, so they are valid only while it holds it.
void set_galaxy_lookups(DiplomacyHooks& hooks, TurnState& ts, const TurnRules& rules);

}  // namespace openmoo2::sim
