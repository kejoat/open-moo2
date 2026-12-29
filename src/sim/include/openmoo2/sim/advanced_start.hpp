// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The set-up of an advanced start (docs/re/advanced-start.md, issue #283): the technologies of an empire, the pops and
// buildings of every colony, the first jobs, what the empires have explored, the freighters and the leader offers, each
// in the original's order and with its draws. The state builder (save::build_new_game_save) runs them one after the
// other. Pure integer code on the original's record layout, no I/O and no clock (ADR 0005).
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/economy_rules.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/new_game_rules.hpp"
#include "openmoo2/sim/research.hpp"

namespace openmoo2::sim {

// The states of all research fields and apps of a new empire and its first `fields` completed fields: the six start
// fields with all their apps, then fields chosen like a computer player does (also for the human). Draws: one or more
// per field without a selectable app, then one per chosen field. False = no choice was possible.
// `no_repair_offer` = fix.research.repair_tech_offer: a race whose ships repair themselves is not offered the app that
// does the same (#781).
[[nodiscard]] bool start_technologies(ResearchState& state, const ResearchRules& rules, const NewGameRules& new_game,
                                      int player, int fields, bool no_repair_offer = false);

// Pops, buildings and garrison of a new colony; `start_level` 0 pre-warp, 1 average, 2 advanced. The record holds
// owner, planet and empty queue, the planet points to the colony. No draws.
void set_up_start_colony(EconomyState& state, const EconomyRules& economy, const AiRules& ai,
                         const NewGameRules& new_game, int colony, bool home, int start_level);

// The first jobs of one colony: all pops become scientists, then from the first pop on as many workers as the colony's
// own upkeep needs, farmers until it feeds itself, workers until industry reaches research. The star gets the empire's
// guard mark. The original runs it for every colony, highest slot first. No draws.
void set_first_jobs(EconomyState& state, const EconomyRules& economy, int colony);

// What one empire has explored: every star in its supply range except those with special 7 or 8; the star specials 2
// and 3 vanish there unless a monster guards the star.
void explore_start_range(MovementState& state, const Movement& movement, int player);

// The freighter capacity of an empire: the rule base plus what is missing in capacity and food, rounded up to whole
// freighters.
void set_start_freighters(RecordTable& players, const NewGameRules& new_game, int player);

// The leaders every empire of an advanced start may hire: (leader, empire), drawn between the wormholes and the
// stranded leaders (GalaxySettings::leader_offers). `kinds`: the kind of every record of the leader file, by which a
// mod's many offers stay within the places of each kind (#2117); empty = all of one kind.
using LeaderOfferDraws = std::function<std::vector<std::pair<std::int32_t, std::int32_t>>(Rng&)>;
[[nodiscard]] LeaderOfferDraws start_leader_offers(const LeaderRules& leaders, const std::vector<PlayerSetup>& players,
                                                   const std::vector<std::uint8_t>& kinds = {});

// make_galaxy_settings with everything the set-up of the empires adds: the home world traits and, for an advanced
// start, the leader offers.
[[nodiscard]] GalaxySettings new_game_galaxy_settings(const NewGameSettings& settings, const NewGameStart& start,
                                                      const LeaderRules& leaders, std::uint32_t seed,
                                                      const std::vector<std::uint8_t>& leader_kinds = {});

}  // namespace openmoo2::sim
