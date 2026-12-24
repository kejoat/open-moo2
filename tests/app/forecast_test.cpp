// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle forecast on real games (#303): the game, its generator and its save are the same with and without it.
// Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_SCOUT_SAVES a folder with .GAM saves (the owner's PC).
#include "openmoo2/app/forecast.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <set>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/battle_forecast.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kShipKindByte = 0x11;

// The ship tables of the economy state number the slots as the save does.
std::vector<int> warships_of(const save::SaveFile& game, int owner) {
    std::vector<int> out;
    for (std::size_t i = 0; i < game.ships.size() && out.size() < 4; ++i) {
        const save::Ship& s = game.ships[i];
        if (s.used() && s.owner == owner && s.mode == 0 && s.raw[kShipKindByte] == 0) {
            out.push_back(static_cast<int>(i));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("battle forecast: real ships, the tables and the generator stay (needs MOO2_LBX_DIR)",
          "[app][forecast][data]") {
    const std::string folder = content::environment_variable("OPENMOO2_SCOUT_SAVES");
    if (folder.empty() || content::environment_variable("MOO2_LBX_DIR").empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SCOUT_SAVES is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    std::vector<fs::path> saves;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(folder))) {
        if (entry.path().extension() == ".GAM") {
            saves.push_back(entry.path());
        }
    }
    std::ranges::sort(saves);
    int battles = 0;
    std::array<int, 3> words{};
    std::chrono::steady_clock::duration longest{};
    for (const fs::path& path : saves) {
        const auto game = save::read_save_file(path);
        if (!game) {
            continue;
        }
        const auto state = save::to_economy_state(*game, content::to_utf8(path));
        if (!state) {
            continue;
        }
        // Every pair of owners with warships, monsters and invaders among them.
        for (int a = 0; a < 8 && battles < 40; ++a) {
            for (int d = 0; d < 15 && battles < 40; ++d) {
                const std::vector<int> fa = warships_of(*game, a);
                const std::vector<int> fd = warships_of(*game, d);
                if (a == d || fa.empty() || fd.empty()) {
                    continue;
                }
                INFO(path.filename().string() << " " << a << " against " << d);
                const sim::ForecastSides sides{.star = game->ships[static_cast<std::size_t>(fd.front())].star_or_trip,
                                               .attacker = fa,
                                               .defender = fd};
                const sim::EconomyState before = *state;
                const auto start = std::chrono::steady_clock::now();
                const auto one = sim::forecast_battle(*state, sides, static_cast<int>(game->stars.size()),
                                                      rules->combat, rules->design, rules->economy);
                longest = std::max(longest, std::chrono::steady_clock::now() - start);
                REQUIRE(one.has_value());
                CHECK(state->ships.bytes() == before.ships.bytes());
                CHECK(state->players.bytes() == before.players.bytes());
                CHECK(state->leaders.bytes() == before.leaders.bytes());
                CHECK(state->colonies.bytes() == before.colonies.bytes());
                CHECK(state->rng.seed() == before.rng.seed());
                const auto again = sim::forecast_battle(*state, sides, static_cast<int>(game->stars.size()),
                                                        rules->combat, rules->design, rules->economy);
                REQUIRE(again.has_value());
                CHECK(again->wins == one->wins);
                ++words[static_cast<std::size_t>(one->chance)];
                ++battles;
            }
        }
    }
    WARN("battles " << battles << ": good " << words[0] << ", even " << words[1] << ", poor " << words[2]
                    << ", longest " << std::chrono::duration_cast<std::chrono::milliseconds>(longest).count() << " ms");
    CHECK(battles > 0);
}

// A turn with the forecast shown in its attack window leaves the same save as one without.
TEST_CASE("battle forecast: the save after the turn is the same with and without it (needs MOO2_LBX_DIR)",
          "[app][forecast][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string folder = content::environment_variable("OPENMOO2_SCOUT_SAVES");
    if (dir.empty() || folder.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SCOUT_SAVES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));

    // The first save, with a ship of another empire put where the player's first warship is, the two having met.
    auto game = save::read_save_file(content::from_utf8(folder) / "SAVE_001.GAM");
    REQUIRE(game.has_value());
    const auto galaxy = save::to_game_state(*game, "SAVE_001.GAM");
    REQUIRE(galaxy.has_value());
    const int me = galaxy->current_player;
    const int other = me == 0 ? 1 : 0;
    const std::vector<int> mine = warships_of(*game, me);
    REQUIRE_FALSE(mine.empty());
    const auto free_slot =
        std::ranges::find_if(game->ships, [](const save::Ship& s) { return s.mode == save::kShipFreeMode; });
    REQUIRE(free_slot != game->ships.end());
    *free_slot = game->ships[static_cast<std::size_t>(mine.front())];
    free_slot->owner = static_cast<std::uint8_t>(other);
    free_slot->raw[0x63] = static_cast<std::uint8_t>(other);
    const auto slot = static_cast<std::uint16_t>(free_slot - game->ships.begin());
    game->ship_count = std::max<std::uint16_t>(game->ship_count, static_cast<std::uint16_t>(slot + 1));
    game->players[static_cast<std::size_t>(me)].raw[save::kPlayerContactOffset + static_cast<std::size_t>(other)] = 1;
    game->players[static_cast<std::size_t>(other)].raw[save::kPlayerContactOffset + static_cast<std::size_t>(me)] = 1;
    const fs::path file = test::unique_root("forecast") / "BATTLE.GAM";
    fs::create_directories(file.parent_path());
    REQUIRE(save::write_original_save_file(file, *game).has_value());

    const auto after_a_turn = [&](bool shown, int& lines) {
        app::Options options;
        options.load = content::to_utf8(file);
        options.data_dir = dir;
        app::Session session;
        session.rules = rules;
        session.game_mode = save::SidecarMode::modern;
        session.comforts = ComfortFeatures{};
        session.comforts.battle_forecast = shown;
        REQUIRE(app::open_galaxy_map(options, session).has_value());
        sim::TurnHooks hooks;
        hooks.battle_target = [&](sim::TurnState&, sim::EconomyState& tables, int star, int human) {
            lines += static_cast<int>(app::target_forecast(session, *session.save, tables, star, human).size());
            return std::pair{other, -1};  // attack the other side's ships
        };
        CHECK(app::end_turn(session, hooks).empty());
        const auto bytes = save::serialize_save(*session.save);
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    int with_lines = 0;
    int without_lines = 0;
    const auto with = after_a_turn(true, with_lines);
    const auto without = after_a_turn(false, without_lines);
    CHECK(with_lines > 0);
    CHECK(without_lines == 0);
    CHECK(with == without);
}

TEST_CASE("battle forecast: monsters are not said to have their best equipment (#374)", "[app][forecast]") {
    ComfortSettings chosen;  // Classic never has it: its pictures stay the original's
    chosen.comforts.battle_forecast = true;
    CHECK(effective_comfort_settings(chosen, false).comforts.battle_forecast);
    CHECK_FALSE(effective_comfort_settings(chosen, true).comforts.battle_forecast);
    for (const Language language : {Language::english, Language::german}) {
        const std::string empire = app::forecast_assumption(sim::kLayout8, language, {1});
        for (const std::set<int>& others : {std::set<int>{8}, std::set<int>{12, 14}}) {
            const std::string line = app::forecast_assumption(sim::kLayout8, language, others);
            CHECK(line != empire);
            CHECK(line.find("best") == std::string::npos);
        }
        CHECK(app::forecast_assumption(sim::kLayout8, language, {1, 8}) != empire);
    }
}
