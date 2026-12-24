// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A new game with changed rule tables (#937): whatever numbers the reader of the tables allows, the start of a game
// ends with a game or with an error, and never keeps the program busy. Made-up names, no game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/rule_set.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A rule set as one file.
void write_rules(const RuleFile& set, const fs::path& file) {
    std::ofstream out(file);
    out << "openmoo2-rules 1\nruleset classic-1.31\n";
    for (const auto& [name, table] : set.tables) {
        out << "table " << name << ' ' << table.rows << ' ' << table.cols << '\n';
        for (std::uint32_t r = 0; r < table.rows; ++r) {
            for (std::uint32_t c = 0; c < table.cols; ++c) {
                out << (c == 0 ? "" : " ") << table.at(r, c);
            }
            out << '\n';
        }
    }
}

// The start of a game as the program does it, with the given rules; "" = a game, else why not.
std::string start_game(const content::GameRules& rules, const sim::NewGameSettings& settings, std::uint32_t seed) {
    if (const std::string error = sim::player_count_error(rules.new_game, settings.players); !error.empty()) {
        return error;
    }
    save::NewGameStateInput in = test::make_input(settings, 7, test::plain_picks());  // names and pools
    const sim::HumanSetup human{.race = 5, .banner = 0};
    in.seed = seed;
    in.start = sim::new_game_start(rules.new_game, settings, std::span{&human, 1}, seed, test::plain_picks());
    static const sim::GalaxyInputs inputs = test::synthetic_inputs();
    const auto galaxy = sim::generate_galaxy(rules.galaxy, inputs,
                                             sim::new_game_galaxy_settings(settings, in.start, rules.leaders, seed));
    if (!galaxy) {
        return galaxy.error();
    }
    in.galaxy = *galaxy;
    in.new_game = &rules.new_game;
    in.research = &rules.research;
    in.design = &rules.design;
    in.economy = &rules.economy;
    in.leaders = &rules.leaders;
    in.ai = &rules.ai;
    in.movement = &rules.movement;
    in.turn_small = &rules.turn_small;
    in.diplomacy = &rules.diplomacy;
    const auto game = save::build_new_game_save(in, "changed tables");
    return game ? std::string{} : game.error().message;
}

}  // namespace

TEST_CASE("new game: any allowed numbers in the rule tables give a game or an error (#937)", "[newgame][rules]") {
    const auto shipped =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(shipped.has_value());
    // What the start of a game reads.
    std::vector<std::string> tables;
    for (const auto& [name, table] : shipped->tables) {
        for (const char* area : {"newgame.", "research.", "economy.", "design.", "leaders.", "movement.", "ai.",
                                 "turn.", "diplomacy.", "galaxy.advanced_"}) {
            if (name.starts_with(area)) {
                tables.push_back(name);
            }
        }
    }
    const fs::path root = test::unique_root("openmoo2-changed-tables");
    fs::create_directories(root / "classic-1.31");
    std::mt19937 rng(937);
    int games = 0, refused = 0;
    std::string log;
    for (int round = 0; round < 120; ++round) {
        RuleFile set = *shipped;
        log.clear();
        for (std::size_t n = 1 + rng() % 4; n > 0; --n) {
            const std::string& name = tables[rng() % tables.size()];
            auto& v = set.tables.at(name).values;
            const std::size_t at = rng() % v.size();
            const std::int32_t old = v[at];
            v[at] = rng() % 3 == 0 ? static_cast<std::int32_t>(rng() % 3)
                                   : static_cast<std::int32_t>(std::int64_t{old} * static_cast<int>(rng() % 9) / 2);
            log += name + "[" + std::to_string(at) + "] " + std::to_string(old) + " -> " + std::to_string(v[at]) + "; ";
        }
        INFO(log);
        write_rules(set, root / "classic-1.31" / "all.rules");
        const auto rules = content::load_game_rules(root);
        if (!rules) {
            continue;  // the reader says no, with the name of the table
        }
        sim::NewGameSettings s;
        s.players = static_cast<std::uint8_t>(2 + rng() % 7);
        s.galaxy_size = static_cast<std::uint8_t>(rng() % 4);
        s.tech_level = static_cast<std::uint8_t>(rng() % 3);
        s.difficulty = static_cast<std::uint8_t>(rng() % 5);
        (start_game(*rules, s, static_cast<std::uint32_t>(rng())).empty() ? games : refused) += 1;
    }
    INFO(games << " games, " << refused << " refused");
    CHECK(games > 20);
    fs::remove_all(root);
}
