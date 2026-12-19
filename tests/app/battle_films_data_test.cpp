// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test of the films in the battle step (issue #260, docs/re/videos.md "Event clips"). Owner's PC only (the
// player's own data and saves). Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_BATTLE_FILM_CASES a local
// text file with one turn per line:
//
//   <name> <start.GAM> <after.GAM> <film>,... [<colony to attack> <choice>]     (paths absolute or relative to the
//   file)
//
// The turn is ended from `start`; <film> is the clip's name or "none". `after` is the save the original wrote on the
// map after that turn: the seed, the date and every record must be equal.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include "../../src/app/src/event_films.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"

using namespace openmoo2;

namespace {

// The first differing bytes as "record+0xNN ours/original".
std::string differences(const sim::RecordTable& ours, const sim::RecordTable& theirs, int count) {
    std::string out;
    int found = 0;
    for (int i = 0; i < count; ++i) {
        const auto a = ours.record(i);
        const auto b = theirs.record(i);
        for (std::size_t o = 0; o < a.size() && o < b.size(); ++o) {
            if (a[o] != b[o] && ++found <= 12) {
                out += std::format(" {}+0x{:X} {:02X}/{:02X}", i, o, a[o], b[o]);
            }
        }
    }
    return found == 0 ? out : std::format("{} bytes:{}", found, out);
}

}  // namespace

TEST_CASE("the films of the battle step and the game after them are the original's", "[app][battles][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_BATTLE_FILM_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_FILM_CASES is not set");
    }
    const std::filesystem::path cases_path = content::from_utf8(cases_file);
    std::ifstream cases(cases_path);
    REQUIRE(cases);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared_rules = std::make_shared<const content::GameRules>(std::move(*rules));
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::istringstream words(line);
        std::string name, start, after, films;
        words >> name >> start >> after >> films;
        if (name.empty() || name[0] == '#') {
            continue;
        }
        int target = -1, choice = -1;
        words >> target >> choice;
        INFO("turn " << name);
        app::Options options;
        options.load = (cases_path.parent_path() / start).string();
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        session.turn_save_dir.clear();
        std::string shown;
        sim::TurnHooks hooks;
        hooks.battle_target = [&target](sim::TurnState&, sim::EconomyState& tables, int, int) {
            const int colony = std::exchange(target, -1);  // the question comes again after the battle
            return colony < 0 ? std::pair{-1, -1} : std::pair{static_cast<int>(tables.colonies.i8(colony, 0)), colony};
        };
        hooks.colony_choice = [choice](sim::TurnState&, sim::EconomyState&, const sim::ColonyChoice&) {
            return choice;
        };
        hooks.battle_film = [&shown](sim::TurnState&, sim::EconomyState& tables, const sim::BattleFilm& film) {
            CHECK(tables.players.u8(film.empire, 0x28) == 100);
            shown += (shown.empty() ? "" : ",") + std::string{app::battle_film_clip(film.kind)};
        };
        REQUIRE(app::end_turn(session, hooks).empty());
        CHECK((shown.empty() ? "none" : shown) == films);
        const auto want_save = save::read_save_file(cases_path.parent_path() / after);
        REQUIRE(want_save.has_value());
        CHECK(std::format("{:08x}", session.save->header.rng_seed) ==
              std::format("{:08x}", want_save->header.rng_seed));
        const auto ours = save::to_turn_state(*session.save, name);
        const auto want = save::to_turn_state(*want_save, after);
        REQUIRE(ours.has_value());
        REQUIRE(want.has_value());
        CHECK(ours->stardate == want->stardate);
        CHECK(differences(ours->players, want->players, ours->num_players) == "");
        CHECK(differences(ours->colonies, want->colonies, ours->num_colonies) == "");
        CHECK(differences(ours->planets, want->planets, ours->num_planets) == "");
        CHECK(differences(ours->stars, want->stars, ours->num_stars) == "");
        CHECK(differences(ours->ships, want->ships, ours->num_ships) == "");
        CHECK(differences(ours->leaders, want->leaders, ours->leaders.count()) == "");
        ++checked;
    }
    CHECK(checked > 0);
}
