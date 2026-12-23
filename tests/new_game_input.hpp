// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A new game from made-up names, star fonts and nebulae: everything save::build_new_game_save needs without the
// player's data. The rule values are the program's own tables.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::test {

// Enough made-up star names and fonts for the largest galaxy.
inline sim::GalaxyInputs synthetic_inputs() {
    sim::GalaxyInputs in;
    for (int i = 0; i < 829; ++i) {
        in.star_names.push_back("Star" + std::to_string(i));
    }
    for (auto& f : in.fonts) {
        f.spacing = 1;
        for (std::size_t c = 0; c < 256; ++c) {
            f.advance[c] = static_cast<std::uint8_t>(3 + (c % 4));
        }
    }
    in.nebula_width = 120;
    in.nebula_height = 100;
    for (auto& m : in.nebula_masks) {
        m.assign(16 + 40 * 40, 0);
        m[0] = 40;
        m[2] = 40;
        for (std::size_t k = 16; k < m.size(); ++k) {
            m[k] = (k % 3 == 0) ? 9 : 0;
        }
    }
    return in;
}

// The program's own rule tables from data/rules.
inline const content::GameRules& rules() {
    static const content::GameRules r = [] {
        auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return *loaded;
    }();
    return r;
}

// Neutral race picks for 13 races, with a little variety.
inline std::vector<sim::PickBlock> plain_picks() {
    std::vector<sim::PickBlock> picks(13);
    for (std::size_t r = 0; r < picks.size(); ++r) {
        picks[r][1] = static_cast<std::int8_t>(r % 3);  // some variety between the races
    }
    return picks;
}

// Everything build_new_game_save needs for the given settings, seed and human players.
inline save::NewGameStateInput make_input(const sim::NewGameSettings& s, std::uint32_t seed,
                                          const std::vector<sim::PickBlock>& picks,
                                          std::span<const sim::HumanSetup> humans) {
    static const sim::GalaxyInputs inputs = synthetic_inputs();
    save::NewGameStateInput in;
    in.settings = s;
    in.seed = seed;
    in.start = sim::new_game_start(rules().new_game, s, humans, seed, picks);
    const auto galaxy =
        sim::generate_galaxy(rules().galaxy, inputs, sim::new_game_galaxy_settings(s, in.start, rules().leaders, seed));
    REQUIRE(galaxy.has_value());
    in.galaxy = *galaxy;
    in.human_ruler = "Ruler";
    for (std::size_t h = 1; h < humans.size(); ++h) {
        in.more_rulers.push_back("Human" + std::to_string(h + 1));
    }
    in.star_names = inputs.star_names;
    in.guarded_star_name = "Guard";
    for (int r = 0; r < 13; ++r) {
        in.home_star_names.push_back("Home" + std::to_string(r));
        in.race_names.push_back("Race" + std::to_string(r));
        for (int k = 0; k < 8; ++k) {
            in.ruler_names.push_back("Ruler" + std::to_string(r) + "-" + std::to_string(k));
        }
    }
    for (int d = 0; d < 6; ++d) {
        in.hull_names.push_back("Hull" + std::to_string(d));
    }
    in.colony_ship_name = "Settler";
    in.scout_name = "Eye";
    for (std::size_t k = 0; k < save::kMonsterKinds; ++k) {
        in.monster_names[k] = "Monster" + std::to_string(k);
    }
    in.leader_pool.resize(save::kPoolLeaders);
    for (std::size_t i = 0; i < in.leader_pool.size(); ++i) {
        in.leader_pool[i].fill(0);
        in.leader_pool[i][0] = 'L';
        in.leader_pool[i][0x39] = 0xFF;
        in.leader_pool[i][0x3A] = 0xFF;
        in.leader_pool[i][0x35] = 0xFF;
        in.leader_pool[i][0x36] = 0xFF;
    }
    in.new_game = &rules().new_game;
    in.research = &rules().research;
    in.design = &rules().design;
    in.economy = &rules().economy;
    in.leaders = &rules().leaders;
    in.ai = &rules().ai;
    in.movement = &rules().movement;
    in.turn_small = &rules().turn_small;
    in.diplomacy = &rules().diplomacy;
    return in;
}

// The same with one human player (race 5, banner 0).
inline save::NewGameStateInput make_input(const sim::NewGameSettings& s, std::uint32_t seed,
                                          const std::vector<sim::PickBlock>& picks) {
    const sim::HumanSetup human{.race = 5, .banner = 0};
    return make_input(s, seed, picks, std::span{&human, 1});
}

// The same from number of players, galaxy size and tech level.
inline save::NewGameStateInput make_input(std::uint8_t players, std::uint8_t size, std::uint8_t tech,
                                          std::uint32_t seed) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = size;
    s.tech_level = tech;
    return make_input(s, seed, plain_picks());
}

// The rule tables of the turn, without those of the battles.
inline sim::TurnRules turn_rules() {
    sim::TurnRules r;
    r.economy = rules().economy;
    r.research = rules().research;
    r.diplomacy = rules().diplomacy;
    r.espionage = rules().espionage;
    r.leaders = rules().leaders;
    r.events = rules().events;
    r.council = rules().council;
    r.movement = rules().movement;
    r.ai = rules().ai;
    r.small = rules().turn_small;
    return r;
}

}  // namespace openmoo2::test
