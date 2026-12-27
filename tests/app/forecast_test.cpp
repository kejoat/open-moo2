// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle forecast on real games (#303): the game, its generator and its save are the same with and without it.
// Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_SCOUT_SAVES a folder with .GAM saves (the owner's PC).
#include "openmoo2/app/forecast.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <memory>
#include <set>
#include <string>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/battle_forecast.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/empire_fields.hpp"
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
            lines += static_cast<int>(app::target_forecast(session, *session.save, tables, star, human).lines.size());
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

namespace {

// A made-up game: empire 0 has six ships at star 0 or on their own at star 1, empire 1 a colony with two ships at star
// 0; the two are at war.
constexpr std::size_t kMe = 0, kFoe = 1, kHere = 0, kAway = 1, kColony = 4;

save::SaveFile made_up_game(bool present, bool explored) {
    auto game = save::parse_save(test::loadable_galaxy_save_bytes());
    REQUIRE(game.has_value());
    const auto ship = [&](std::size_t slot, std::size_t owner, std::uint8_t hull, std::size_t star) {
        save::Ship& s = game->ships[slot];
        std::ranges::fill(s.raw, std::uint8_t{0});
        s.owner = s.raw[0x63] = static_cast<std::uint8_t>(owner);
        s.mode = s.raw[0x64] = 0;
        s.star_or_trip = static_cast<std::uint16_t>(star);
        s.raw[0x65] = static_cast<std::uint8_t>(star);
        s.raw[0x10] = hull;
        s.raw[0x74] = s.raw[0x75] = 0xFF;
        s.x = game->stars[star].x;
        s.y = game->stars[star].y;
        s.raw[0x67] = static_cast<std::uint8_t>(s.x & 0xFF);
        s.raw[0x68] = static_cast<std::uint8_t>(s.x >> 8);
        s.raw[0x69] = static_cast<std::uint8_t>(s.y & 0xFF);
        s.raw[0x6A] = static_cast<std::uint8_t>(s.y >> 8);
    };
    for (std::size_t i = 0; i < 6; ++i) {
        ship(i, kMe, 2, present ? kHere : kAway);
    }
    ship(6, kFoe, 0, kHere);
    ship(7, kFoe, 0, kHere);
    save::Colony& colony = game->colonies[kColony];
    std::ranges::fill(colony.raw, std::uint8_t{0});
    colony.owner = colony.raw[0] = static_cast<std::uint8_t>(kFoe);
    colony.planet = 0;
    colony.population = colony.raw[0x0A] = 8;
    game->header.colony_slot_high_water = kColony + 1;
    game->header.raw[save::kDifficultyOffset] = 0;
    game->planets[0].colony = kColony;
    game->planets[0].star = kHere;
    game->planets[0].raw[0] = static_cast<std::uint8_t>(kColony);
    game->planets[0].raw[1] = 0;
    game->stars[kHere].orbit[0] = 0;
    for (std::size_t s = 0; s < game->stars.size(); ++s) {
        sim::set_empire_mask(game->stars[s].raw, save::kStarExploredOffset, explored || s != kHere ? 1 : 0);
        sim::set_empire_mask(game->stars[s].raw, save::kStarGateFirstOffset, 0);
    }
    for (std::size_t p = 0; p < game->players.size(); ++p) {
        auto& raw = game->players[p].raw;
        raw[save::kPlayerAllSeeingOffset] = raw[save::kPlayerGalacticLoreOffset] = 0;
    }
    game->players[kMe].raw[save::kPlayerContactOffset + kFoe] = 1;
    game->players[kMe].raw[save::kPlayerTreatyOffset + kFoe] = 4;  // war
    return *game;
}

struct Asked {
    std::vector<std::string> panel;
    app::ForecastWords window;
};

// What the fleet panel and the attack window say about star 0.
Asked ask_forecast(const save::SaveFile& game, Language language, const std::vector<std::string>& options = {}) {
    static const auto rules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    app::Session session;
    session.rules = rules;
    session.game_mode = save::SidecarMode::modern;
    session.comforts.battle_forecast = true;
    session.language = language;
    session.save = std::make_shared<const save::SaveFile>(game);
    session.viewer = kMe;
    session.sidecar.emplace().options = options;
    const auto tables = save::to_economy_state(game);
    REQUIRE(tables.has_value());
    return {app::panel_forecast(session, {0, 1, 2, 3, 4, 5}, kHere),
            app::target_forecast(session, game, *tables, static_cast<int>(kHere), static_cast<int>(kMe))};
}

bool says(const std::vector<std::string>& lines, std::string_view words) {
    return std::ranges::any_of(lines, [&](const std::string& l) { return l.find(words) != std::string::npos; });
}

// Gives the colony every defence and the empire a minefield there.
void arm(save::SaveFile& game, bool minefield) {
    for (const std::uint8_t building : sim::kSpecialBuildingOrder) {
        game.colonies[kColony].raw[save::kColonyBuildingFlagsOffset + building] = 1;
    }
    if (minefield) {
        sim::set_empire_mask(game.stars[kHere].raw, save::kStarGateFirstOffset, 1 << kFoe);
    }
}

}  // namespace

// From afar the player reads the same words whatever the colony has, and is told that he does not know it.
TEST_CASE("battle forecast: defences the player does not see are not betrayed (#888)", "[app][forecast]") {
    for (const Language language : {Language::english, Language::german}) {
        const bool de = language == Language::german;
        save::SaveFile game = made_up_game(false, true);
        const std::vector<std::string> before = ask_forecast(game, language).panel;
        CHECK(says(before, de ? "Abwehr unbekannt" : "defences unknown"));
        arm(game, false);
        CHECK(ask_forecast(game, language).panel == before);
    }
}

// The minefield and the colony of a star he has not explored.
TEST_CASE("battle forecast: an unexplored system betrays neither colony nor mines (#888)", "[app][forecast]") {
    save::SaveFile game = made_up_game(false, false);
    const std::vector<std::string> before = ask_forecast(game, Language::english).panel;
    CHECK_FALSE(says(before, "defences"));
    arm(game, true);
    CHECK(ask_forecast(game, Language::english).panel == before);
}

// Ships the map hides by the option for cloaked ships were counted here all the same.
TEST_CASE("battle forecast: ships the map hides are not betrayed (#888)", "[app][forecast]") {
    save::SaveFile game = made_up_game(false, true);
    game.players[kMe].raw[save::kPlayerScannerStateOffsets[2]] = 3;  // sees the star from afar
    game.players[kFoe].raw[save::kPlayerRacialStealthOffset] = 0;
    for (const std::size_t ship : {6U, 7U}) {
        game.ships[ship].raw[0x17] = 1U << 6;  // a cloak
    }
    CHECK(says(ask_forecast(game, Language::english).panel, "defences unknown"));
    CHECK(says(ask_forecast(game, Language::english).panel, "chances, defences") !=
          says(ask_forecast(game, Language::english).panel, "fight, defences"));
    const std::vector<std::string> hidden =
        ask_forecast(game, Language::english, {"opt.view.cloaked_ships_stay_hidden"}).panel;
    CHECK(says(hidden, ": defences unknown"));
    CHECK_FALSE(says(hidden, "chances"));
    CHECK_FALSE(says(hidden, "fight"));
}

// The turn fights with the switches of the game, so the forecast must, too.
TEST_CASE("battle forecast: the repair switches of the game count (#888)", "[app][forecast]") {
    save::SaveFile game = made_up_game(true, true);
    // The same technologies and no race bonus on both sides, nine ships against a colony with a large base,
    // missiles and beams: neither far too weak nor far too strong.
    constexpr std::size_t kTechState = 0x117, kTechs = 204;
    auto& mine = game.players[kMe].raw;
    std::ranges::fill(mine, std::uint8_t{0});
    for (std::size_t tech = 0; tech < kTechs; tech += 3) {
        mine[kTechState + tech] = 3;
    }
    game.players[kFoe].raw = mine;
    game.players[kMe].raw[save::kPlayerContactOffset + kFoe] = 1;
    game.players[kMe].raw[save::kPlayerTreatyOffset + kFoe] = 4;
    for (const std::size_t building : {41U, 26U, 27U}) {
        game.colonies[kColony].raw[save::kColonyBuildingFlagsOffset + building] = 1;
    }
    game.ships[6].raw[0x11] = game.ships[7].raw[0x11] = 2;  // transports: they are there, but do not fight
    for (std::size_t i = 8; i < 11; ++i) {
        game.ships[i] = game.ships[0];
    }
    for (const std::size_t i : {0U, 1U, 2U, 3U, 4U, 5U, 8U, 9U, 10U}) {
        game.ships[i].raw[0x10] = 2;
    }
    const Asked without = ask_forecast(game, Language::english);
    const Asked with = ask_forecast(game, Language::english, {"fix.combat.damage_quirks"});
    CHECK(says(without.window.lines, ": an even fight"));
    CHECK(says(with.window.lines, ": poor chances"));
    CHECK(with.window.parts.starts_with("0 ships; "));  // the two transports are not counted
}

TEST_CASE("battle forecast: the strip leaves the window's CLOSE free (#888)", "[app][forecast]") {
    const app::Session session;
    const app::ForecastWords words{.lines = {"estimate", "a", "b", "assumption"}, .parts = "parts"};
    CHECK(app::fit_rows(session, words, 4).lines == words.lines);
    const app::ForecastWords three = app::fit_rows(session, words, 3);
    CHECK(three.lines == std::vector<std::string>{"estimate", "a", "b"});
    CHECK(three.parts == "parts\nassumption");
    CHECK(app::fit_rows(session, words, 2).lines == std::vector<std::string>{"a", "b"});
    // Lines that wrap take two rows each: fewer of them stay below the window (#1843).
    const auto doubled = [](const std::vector<std::string>& lines) { return 2 * lines.size(); };
    CHECK(app::fit_rows(session, words, 4, doubled).lines == std::vector<std::string>{"a", "b"});
    CHECK(app::fit_rows(session, words, 1, doubled).lines.empty());
}

TEST_CASE("battle forecast: at the star the defences and the mines count (#888)", "[app][forecast]") {
    save::SaveFile game = made_up_game(true, true);
    const Asked open = ask_forecast(game, Language::english);
    CHECK_FALSE(says(open.panel, "unknown"));
    CHECK_FALSE(says(open.panel, "Mines"));
    CHECK(open.window.parts.find("no defences to be seen") != std::string::npos);
    arm(game, true);
    const Asked armed = ask_forecast(game, Language::english);
    CHECK(says(armed.panel, "Mines: "));
    CHECK(says(armed.window.lines, "Mines: "));
    CHECK(armed.window.parts.find("large base in orbit") != std::string::npos);
    CHECK(armed.window.parts.find("shield") != std::string::npos);
    // The shield itself is not betrayed by the numbers.
    save::SaveFile shielded = game;
    shielded.colonies[kColony].raw[save::kColonyBuildingFlagsOffset + 28] = 1;
    const Asked same = ask_forecast(shielded, Language::english);
    CHECK(same.window.lines == armed.window.lines);
    CHECK(same.window.parts == armed.window.parts);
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
