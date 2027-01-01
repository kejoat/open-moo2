// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The game state of a new game as a SaveFile (issue #182, docs/re/new-game-state.md): the record tables (colonies,
// planets, stars, leaders, players, ships), the tail (events, history, popup boxes, galaxy block) and the header, built
// from the new-game simulation (sim::new_game_start, the galaxy generator, the start fleets). The result is the same
// SaveFile a loaded save gives, so to_turn_state(), apply_turn_state() and the writer work on it unchanged.
//
// What is modelled and what is a documented approximation is listed in docs/re/new-game-state.md; the parity test
// (tests/save/new_game_state_parity_test.cpp) compares the result with saves the original wrote right after a new game.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/diplomacy_rules.hpp"
#include "openmoo2/sim/economy_rules.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/movement_rules.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/turn_small.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kLeaderRecordBytes = 59;
inline constexpr std::size_t kPoolLeaders = 67;
inline constexpr std::size_t kMonsterKinds = 6;  // the Orion guardian (owner 9) and the five space monsters (10..14)

// Everything a new game needs besides the rule tables. Texts are the player's own data (read at run time by the
// caller).
struct NewGameStateInput {
    sim::NewGameSettings settings{};
    std::uint32_t seed = 0;  // the galaxy seed; the first turn starts on it
    // A number of its own for every draw of the set-up (sim::Rng::set_draws). `seed` is a number like any other then.
    sim::DrawSource* draws = nullptr;
    sim::NewGameStart start{};
    sim::GeneratedGalaxy
        galaxy{};               // made with sim::new_game_galaxy_settings (an advanced start needs its leader offers)
    std::string human_ruler{};  // the human's ruler name (the one entered on the name screen)
    std::vector<std::string> more_rulers{};  // the names of the humans 1.. of a game of several at one computer
    // Per human the name of a custom race as typed, also an empty one; none = the name of the race (race_names).
    std::vector<std::optional<std::string>> custom_race_names{};

    // Texts and records of the player's data.
    std::vector<std::string> star_names{};       // the generator's name list (GalaxyInputs::star_names)
    std::vector<std::string> home_star_names{};  // per race (13): the name of the race's home star
    std::string guarded_star_name{};             // the name of star 0, the star with the guardian
    std::vector<std::string> ruler_names{};      // per race, names_per_race each: the computer players' ruler names
    std::vector<std::string> race_names{};       // per race (13)
    std::vector<std::string> ship_names{};       // SHIPNAME list: the AI designs are named from it
    std::vector<std::string> hull_names{};       // the names of the hull classes 0..5
    std::string colony_ship_name{};              // the sixth design of an average start
    std::string scout_name{};                    // the first design with Tactical Combat on (KENTEXT1 message 4)
    std::array<std::string, kMonsterKinds> monster_names{};                   // owner 9 (guardian), 10..14
    std::vector<std::array<std::uint8_t, kLeaderRecordBytes>> leader_pool{};  // the 67 records of the leader file

    bool post_warp_start = false;  // opt.newgame.post_warp_start: more technologies at an average start
    // opt.newgame.room_for_ships: more colony and ship slots, in a game that is too large for a save of the original
    // anyway (docs/design/large-galaxies.md, #1382).
    bool room_for_ships = false;
    // The Remake: a galaxy with more than 256 planets gets a star record more than the original's 72, so that
    // everything that names a planet holds its whole number (with_room_for_planets, #1789).
    bool room_for_planets = false;
    bool no_repair_offer = false;  // fix.research.repair_tech_offer (sim::start_technologies)

    // Rule tables (run-time copies owned by the caller).
    const sim::NewGameRules* new_game = nullptr;
    const sim::ResearchRules* research = nullptr;
    const sim::DesignRules* design = nullptr;
    const sim::EconomyRules* economy = nullptr;
    const sim::LeaderRules* leaders = nullptr;
    const sim::AiRules* ai = nullptr;
    const sim::MovementRules* movement = nullptr;
    const sim::TurnSmallRules* turn_small = nullptr;
    const sim::DiplomacyRules* diplomacy = nullptr;
};

// Builds the state. Errors name what is missing or out of range (a rule table that is not given, a pool that does not
// have 67 records, a star or planet count above the tables).
// The game starts with its generator on the galaxy seed. `setup_end` (optional) receives the state behind the last draw
// of the set-up, which the original's automatic save of a new game holds: it is written just before the reset.
[[nodiscard]] Expected<SaveFile, SaveError> build_new_game_save(const NewGameStateInput& in,
                                                                std::string_view name = "<new game>",
                                                                std::uint32_t* setup_end = nullptr);

}  // namespace openmoo2::save
