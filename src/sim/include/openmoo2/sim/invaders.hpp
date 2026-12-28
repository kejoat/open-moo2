// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The invaders (race 13) of turn step 3: income of their two resource pools, buying ships, the attack test and the
// wave they send to a star of a chosen victim (docs/re/rule-tables.md 2.1i, issue #192). Pure integer code; the numbers
// are in turn.rules, the ship designs stay in the code (layouts, as for the monsters).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

struct TurnState;
struct DesignRules;

inline constexpr int kInvaderSizes = 9;    // slots of the counters; only the first five have a design
inline constexpr int kInvaderDesigns = 5;  // hull class 0..4

// Numbers of the invaders (turn.invader_*).
struct InvaderRules {
    std::array<std::int32_t, kInvaderSizes> cost{};  // resource points per ship size (0 = never built)
    std::array<std::int32_t, kInvaderSizes> max_offense{};
    std::array<std::int32_t, kInvaderSizes> max_defense{};
    std::array<std::int32_t, 3> delay{};      // turns before the first income, by civilization level
    std::int32_t period = 1;                  // turns between two incomes
    std::array<std::int32_t, 5> bonus_pct{};  // income percent by difficulty
    // Turns after the delay up to which the sizes 0 and 1 are still built, by difficulty.
    std::array<std::int32_t, 5> last_turn_size0{};
    std::array<std::int32_t, 5> last_turn_size1{};
    std::int32_t cost_cut_pct = 100;  // every cost after the first ship of size 4 at `cost_cut_difficulty` or above
    std::int32_t cost_cut_difficulty = 5;
    std::int32_t attack_roll = 1;                    // sides of the attack roll
    std::int32_t wave_ships = 0;                     // most ships of one attack
    std::int32_t crew_level = 0;                     // crew level of their ships
    std::array<std::int32_t, 5> human_weight_pct{};  // victim pick: percent of a human's population, by difficulty
    std::int32_t lucky_divisor = 1;                  // victim pick: divisor of an empire with the event luck pick
    bool fix_large_empires = false;                  // fix.events.large_empires (set per game, #1793)
    bool fix_counts_less = false;                    // fix.invaders.counts_less (likewise, #1797)
    bool fix_waves_go_on = false;                    // fix.invaders.waves_go_on (likewise, #2116)

    // Reads them from turn.rules.
    [[nodiscard]] static Expected<InvaderRules, std::string> from_rule_file(const RuleFile& file);
};

// The cost and maximum tables as the running program holds them. The original changes them in place and does not save
// them: they last until the program ends, also over loading a game (original bug, docs/re/original-bugs.md).
struct InvaderPrices {
    std::array<int, kInvaderSizes> cost{};
    std::array<int, kInvaderSizes> max_offense{};
    bool cut = false;  // the cost cut of the first large ship happened in this game
    friend bool operator==(const InvaderPrices&, const InvaderPrices&) = default;
};

// The state block of a save (0x32850, 0x42 bytes).
struct InvaderState {
    std::int16_t pressure = 0;  // rises while built ships wait
    std::int16_t offense_points = 0;
    std::int16_t defense_points = 0;
    std::array<std::int16_t, kInvaderSizes> defense{};   // ships at their home, by size
    std::array<std::int16_t, kInvaderSizes> built{};     // ships built for attacks
    std::array<std::int16_t, kInvaderSizes> deployed{};  // of these, on their way or at a star
    std::uint8_t stopped = 0;                            // not 0: they do nothing any more
    std::uint32_t last_attack = 0;                       // stardate x 10
    std::optional<InvaderPrices> prices{};               // not in a save; empty = the rule values
    friend bool operator==(const InvaderState&, const InvaderState&) = default;
};

// Income, then buying for the attack and for the home defence. `turn` = stardate x 10 - 35000.
void invader_economy(InvaderState& state, const InvaderRules& rules, int turn, int civilization, int difficulty);
// The attack test: true when a wave leaves this turn (one draw while the counter is above 0).
[[nodiscard]] bool invader_attack_due(InvaderState& state, const InvaderRules& rules, Rng& rng);
// The empire the wave goes for (one draw when the weights are not all 0).
[[nodiscard]] int invader_victim(TurnState& state, const InvaderRules& rules);
// The star of the victim the wave flies to: a shuffle of its stars, then one draw per star. -1 when it has none.
[[nodiscard]] int invader_target_star(TurnState& state, int victim);

// Creates one ship of a size at a place (`leader` -1: the first ship, else the slot of the first) and sends it to the
// star; returns its ship slot or -1.
using InvaderPlace = std::function<int(int size, int leader, int star)>;
// The whole step. `place` runs while no table is lent. Returns true when a wave left.
bool invader_turn(TurnState& state, const InvaderRules& rules, const InvaderPlace& place);

// The ship record head (0x63 bytes) of an invader ship. The extra device depends on the difficulty.
// `bombs_all_round`: fix.invaders.bomb_arc, the bombs of the two largest sizes fall in every direction, too.
[[nodiscard]] std::array<std::uint8_t, 0x63> invader_design(const EmpireLayout& layout, int size, int difficulty,
                                                            const std::string& name, const DesignRules* design,
                                                            bool bombs_all_round = false);

// Losses in battles: a ship of the home defence (0x646F9: an attack ship takes its place) or of a wave (0x6474B), and a
// ship that went home after an attack (0x6485F: it can leave again).
void invader_ship_lost(InvaderState& state, int size, bool at_home);
void invader_ship_home(InvaderState& state, int size);

}  // namespace openmoo2::sim
