// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A number per new game over many seeds, to compare two programs (#585): up to 8 empires every step of the plan for 13
// must give the same games. Hidden; run it with the old and the new program and compare the two files:
//   OPENMOO2_COUNT_DATA=<install folder> OPENMOO2_DIGEST_FILE=<file> openmoo2_tests "[.new-game-digest]"
// A line per game: its settings, the random draws, the number of the whole save (or the generator's refusal).
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint32_t kGames = 4200;

// The rule options of the games, in turn: the original, the fixes of a new Remake game, and changes of the galaxy.
const std::vector<std::vector<std::string>>& option_sets() {
    static const std::vector<std::string> fixes{"fix.galaxy.home_planet_minimum", "fix.galaxy.nebula_kind_repeat",
                                                "fix.galaxy.generator_quirks", "fix.newgame.advanced_start_lists"};
    static const std::vector<std::vector<std::string>> sets = [] {
        std::vector<std::vector<std::string>> out{{}, fixes};
        for (const std::vector<std::string>& more :
             {std::vector<std::string>{"opt.galaxy.half_more_stars", "opt.galaxy.wide"},
              std::vector<std::string>{"opt.galaxy.triple_stars", "opt.galaxy.closer_homes"},
              std::vector<std::string>{"opt.galaxy.star_cluster", "opt.galaxy.farther_homes",
                                       "opt.galaxy.five_planet_homes", "opt.galaxy.more_space_monsters"}}) {
            out.push_back(fixes);
            out.back().insert(out.back().end(), more.begin(), more.end());
        }
        return out;
    }();
    return sets;
}

// FNV-1a over 64 bits.
std::uint64_t number_of(std::span<const std::uint8_t> bytes) {
    std::uint64_t h = 0xCBF29CE484222325ULL;
    for (const std::uint8_t b : bytes) {
        h = (h ^ b) * 0x100000001B3ULL;
    }
    return h;
}

// Game `i`: every size, 2 to 8 empires, all ages, start levels and difficulties, one or two humans.
std::string line_of(std::uint32_t i, const save::NewGameStateInput& texts, const sim::GalaxyInputs& inputs,
                    const std::vector<sim::PickBlock>& picks) {
    save::NewGameStateInput in = texts;
    in.seed = (i + 1) * 2654435761U;
    in.settings.galaxy_size = static_cast<std::uint8_t>(i % 4);
    in.settings.players = static_cast<std::uint8_t>(2 + i % 7);
    in.settings.galaxy_age = static_cast<std::uint8_t>(i % 3);
    in.settings.difficulty = static_cast<std::uint8_t>(i % 5);
    in.settings.tech_level = static_cast<std::uint8_t>((i / 4) % 3);
    in.settings.tactical_combat = (i / 3) % 2 == 0;
    const std::size_t options = (i / 7) % option_sets().size();
    const std::array<sim::HumanSetup, 2> humans{
        {{.race = static_cast<std::uint8_t>(i % 13), .banner = static_cast<std::uint8_t>(i % 8)},
         {.race = static_cast<std::uint8_t>((i + 5) % 13), .banner = static_cast<std::uint8_t>((i + 3) % 8)}}};
    const std::size_t seats = i % 11 == 0 ? 2 : 1;
    in.more_rulers.assign(seats - 1, "Second");
    in.start = sim::new_game_start(test::rules().new_game, in.settings, std::span{humans}.first(seats), in.seed, picks);
    sim::GalaxySettings gs = sim::new_game_galaxy_settings(in.settings, in.start, test::rules().leaders, in.seed);
    gs.options = sim::galaxy_options_from(option_sets()[options]);
    const std::string head = std::format("{} size {} empires {} start {} options {}", i, in.settings.galaxy_size,
                                         in.settings.players, in.settings.tech_level, options);
    auto galaxy = sim::generate_galaxy(test::rules().galaxy, inputs, gs);
    if (!galaxy) {
        return std::format("{}: {}", head, galaxy.error());
    }
    in.galaxy = std::move(*galaxy);
    const auto built = save::build_new_game_save(in, "digest");
    if (!built) {
        return std::format("{}: {}", head, built.error().message);
    }
    const auto bytes = save::serialize_save(*built, "digest");
    return std::format("{}: draws {} save {:016x}", head, in.galaxy.draws, bytes ? number_of(*bytes) : 0);
}

}  // namespace

TEST_CASE("new game: a number per game for the comparison of two programs", "[.new-game-digest]") {
    const std::string dir = content::environment_variable("OPENMOO2_COUNT_DATA");
    const std::string file = content::environment_variable("OPENMOO2_DIGEST_FILE");
    REQUIRE_FALSE(dir.empty());
    REQUIRE_FALSE(file.empty());
    content::DataFiles files{content::from_utf8(dir)};
    const auto inputs = content::load_galaxy_inputs(files);
    const auto data = content::load_new_game_data(files);
    const auto ships = content::load_ship_names(files);
    const auto pool = content::load_leader_pool(files, 0);
    REQUIRE(inputs.has_value());
    REQUIRE(data.has_value());
    REQUIRE(ships.has_value());
    REQUIRE(pool.has_value());
    save::NewGameStateInput texts = test::make_input(5, 1, 1, 1);
    texts.star_names = inputs->star_names;
    texts.home_star_names = data->home_star_names;
    texts.ruler_names = data->ruler_names;
    texts.ship_names = *ships;
    texts.leader_pool = *pool;
    (void)option_sets();
    std::vector<std::string> lines(kGames);
    std::atomic<std::uint32_t> next{0};
    std::vector<std::thread> workers;
    for (unsigned w = 0; w < std::max(2U, std::thread::hardware_concurrency() / 2); ++w) {
        workers.emplace_back([&] {
            for (std::uint32_t i = next++; i < kGames; i = next++) {
                lines[i] = line_of(i, texts, *inputs, data->picks);
            }
        });
    }
    for (std::thread& w : workers) {
        w.join();
    }
    std::ofstream out(content::from_utf8(file), std::ios::binary);
    std::size_t made = 0;
    for (const std::string& line : lines) {
        out << line << '\n';
        made += line.find(" save ") != std::string::npos ? 1U : 0U;
    }
    CHECK(made > kGames * 9 / 10);
    WARN(made << " of " << kGames << " games made");
}
