// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden count for #1382: whole games of computer players in the largest galaxies, and how full the tables of the
// colonies and ships get. Owner's PC only:
//   MOO2_LBX_DIR=<data folder> OPENMOO2_FULL_TABLES="EMPIRES SIZE DIFFICULTY TECH TACTICAL SEED TURNS FILE [OPTION...]"
//   openmoo2_tests "[.full-tables]"
// The recommended rules of the Remake and every OPTION; one with a minus before it is off, ships=N sets the ship
// records. Appends to FILE one line per turn (the header names the columns) and every 25 turns the share of each
// empire; every 100 turns the game is kept beside FILE for the measurement of a turn's time.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

using sim::TurnState;

// What the tables hold after a turn, in all and per empire.
struct Fill {
    int colonies = 0, outposts = 0, colony_free = 0;  // outposts are part of the colonies
    int bodies = 0, open_bodies = 0;                  // planets, giants and belts; those without a colony
    int flying = 0, building = 0, special = 0, ship_free = 0;
    int queued = 0;        // ships and refits in all queues
    int no_record = 0;     // living empires without a free ship record
    int no_slot = 0;       // living empires without a colony slot kept for them
    int no_slot_wish = 0;  // of these, the ones with a colony or outpost ship or a finished base
    int living = 0;
    std::array<int, sim::kMostEmpires> of_colonies{}, of_ships{};
};

Fill fill_of(const TurnState& ts) {
    constexpr int kFree = 5, kBuilding = 6, kSettler = 1, kOutpostShip = 4, kQueue = 0x115, kWords = 7;
    constexpr int kShipKind = 0x11, kBase = 0x136 + 11;
    const sim::EmpireLayout& lay = sim::layout_of(ts.players);
    Fill f;
    std::array<int, sim::kMostEmpires> records{}, slots{}, wish{};
    for (int c = 0; c < ts.colonies.count(); ++c) {
        const int owner = ts.colonies.i8(c, 0), reserved = ts.colonies.i8(c, 1);
        const bool used = c < ts.num_colonies && ts.colonies.u16(c, 2) != 0xFFFF;
        if (!used) {
            ++f.colony_free;
            if (lay.empire(reserved)) {
                ++slots[static_cast<std::size_t>(reserved)];
            }
            continue;
        }
        ++f.colonies;
        f.outposts += ts.colonies.u8(c, 6) != 0 ? 1 : 0;
        if (!lay.empire(owner)) {
            continue;
        }
        ++f.of_colonies[static_cast<std::size_t>(owner)];
        wish[static_cast<std::size_t>(owner)] += ts.colonies.u8(c, kBase) != 0 ? 1 : 0;
        for (int k = 0; k < kWords; ++k) {
            f.queued += ts.colonies.i16(c, kQueue + 2 * k) <= -100 ? 1 : 0;
        }
    }
    for (int p = 0; p < ts.num_planets; ++p) {
        ++f.bodies;
        f.open_bodies += ts.planets.u16(p, 0) == 0xFFFF ? 1 : 0;
    }
    for (int s = 0; s < ts.ships.count(); ++s) {
        const int owner = ts.ships.i8(s, 0x63), mode = ts.ships.u8(s, 0x64);
        if (s >= ts.num_ships || mode == kFree) {
            ++f.ship_free;
            if (lay.empire(owner)) {
                ++records[static_cast<std::size_t>(owner)];
            }
            continue;
        }
        if (!lay.empire(owner)) {
            ++f.special;
            continue;
        }
        ++(mode == kBuilding ? f.building : f.flying);
        ++f.of_ships[static_cast<std::size_t>(owner)];
        const int kind = ts.ships.u8(s, kShipKind);
        wish[static_cast<std::size_t>(owner)] +=
            mode != kBuilding && (kind == kSettler || kind == kOutpostShip) ? 1 : 0;
    }
    for (int e = 0; e < ts.num_players; ++e) {
        const auto at = static_cast<std::size_t>(e);
        if (f.of_colonies[at] == 0) {
            continue;
        }
        ++f.living;
        f.no_record += records[at] == 0 ? 1 : 0;
        f.no_slot += slots[at] == 0 ? 1 : 0;
        f.no_slot_wish += slots[at] == 0 && wish[at] != 0 ? 1 : 0;
    }
    return f;
}

}  // namespace

TEST_CASE("full tables: whole games of computer players in the largest galaxies (#1382)", "[.full-tables]") {
    using Clock = std::chrono::steady_clock;
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string what = content::environment_variable("OPENMOO2_FULL_TABLES");
    if (data.empty() || what.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_FULL_TABLES is not set");
    }
    int empires = 0, size = 0, difficulty = 0, tech = 0, tactical = 0, turns = 0;
    std::uint32_t seed = 0;
    std::string file;
    std::istringstream words(what);
    REQUIRE(words >> empires >> size >> difficulty >> tech >> tactical >> seed >> turns >> file);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const fs::path folder = test::unique_root("openmoo2-full-" + std::to_string(seed) + "-" + std::to_string(empires));
    fs::create_directories(folder);
    std::ofstream out(file, std::ios::app);
    REQUIRE(out);

    Game g;
    g.options.data_dir = data;
    g.options.seed = seed;
    g.session.rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    g.session.game_mode = save::SidecarMode::modern;
    g.session.program_mode = save::SidecarMode::modern;
    g.session.save_dir = folder;
    g.session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(g.session);
    g.session.new_game_rule_options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                          sim::default_preset(sim::RuleMode::remake));
    std::size_t ships = 0;  // ships=N: so many ship records in a game with more room; 0 = as the rule makes them
    for (std::string option; words >> option;) {
        if (option.starts_with("ships=")) {
            ships = std::stoul(option.substr(6));
        } else if (option[0] == '-') {
            std::erase(g.session.new_game_rule_options, option.substr(1));
        } else {
            g.session.new_game_rule_options.push_back(option);
        }
    }
    std::ranges::sort(g.session.new_game_rule_options);
    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(empires);
    s.galaxy_size = static_cast<std::uint8_t>(size);
    s.difficulty = static_cast<std::uint8_t>(difficulty);
    s.tech_level = static_cast<std::uint8_t>(tech);
    s.tactical_combat = tactical != 0;
    const auto map = app::start_new_game(g.options, g.session, s, app::NewGameChoices{0, "RULER", 0, {}});
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    save::SaveFile first = *g.session.save;
    first.players[0].raw[save::kSeatControlOffset] = 0;  // the computer plays the human's empire too
    if (ships != 0) {
        REQUIRE(first.ship_count < ships);
        REQUIRE(ships < first.ships.size());
        first.ships.resize(ships);
    }
    g.session.save = std::make_shared<const save::SaveFile>(std::move(first));

    out << "game " << what << '\n'
        << "turn ms colonies outposts colony_free bodies open_bodies flying building special ship_free queued living "
           "no_record no_slot no_slot_wish\n";
    std::string stopped;
    std::map<int, double> spent;  // step of the turn -> milliseconds
    for (int turn = 1; turn <= turns && stopped.empty(); ++turn) {
        const auto from = Clock::now();
        auto at_step = from;
        sim::TurnHooks clocks;
        clocks.before_step = [&at_step](TurnState&, int) { at_step = Clock::now(); };
        clocks.after_step = [&at_step, &spent](TurnState&, const sim::StepRun& run) {
            spent[run.step] += std::chrono::duration<double, std::milli>(Clock::now() - at_step).count();
        };
        const std::string error = app::end_turn(g.session, clocks);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from).count();
        spent[0] += ms;  // the whole turn, with what the program does around the steps
        if (!error.empty()) {
            stopped = "error " + error;
            break;
        }
        g.session.pending_reports.clear();
        g.session.pending_news.clear();
        g.session.pending_effects.clear();
        g.session.pending_invaders.reset();
        g.session.game_end.reset();
        const auto state = save::to_turn_state(*g.session.save, "count");
        REQUIRE(state.has_value());
        const Fill f = fill_of(*state);
        out << turn << ' ' << static_cast<int>(ms) << ' ' << f.colonies << ' ' << f.outposts << ' ' << f.colony_free
            << ' ' << f.bodies << ' ' << f.open_bodies << ' ' << f.flying << ' ' << f.building << ' ' << f.special
            << ' ' << f.ship_free << ' ' << f.queued << ' ' << f.living << ' ' << f.no_record << ' ' << f.no_slot << ' '
            << f.no_slot_wish << '\n';
        if (turn % 25 == 0) {
            out << "share";
            for (int e = 0; e < state->num_players; ++e) {
                const auto at = static_cast<std::size_t>(e);
                out << ' ' << f.of_colonies[at] << '/' << f.of_ships[at];
            }
            // The steps that took the longest in the last 25 turns: number and ms per turn; 0 = the whole turn.
            std::vector<std::pair<double, int>> longest;
            for (const auto& [step, sum] : spent) {
                longest.emplace_back(sum / 25, step);
            }
            std::ranges::sort(longest, std::greater<>{});
            longest.resize(std::min<std::size_t>(longest.size(), 9));
            out << "\nsteps";
            for (const auto& [each, step] : longest) {
                out << ' ' << step << ':' << static_cast<int>(each);
            }
            spent.clear();
            out << std::endl;
        }
        if (turn % 100 == 0) {
            const fs::path held = file + "-" + std::to_string(turn) + ".omsave";
            CHECK(app::write_game_save(g.session, *g.session.save, held).empty());
        }
        stopped = f.living < 2 ? "one empire left" : "";
    }
    out << "end " << (stopped.empty() ? "turns" : stopped) << std::endl;
    CHECK(stopped.find("error") == std::string::npos);
    fs::remove_all(folder);
}

// Hidden: the time of a turn of a kept game (a file of the count above), and of its longest steps, played three times
// from the same beginning. OPENMOO2_FULL_TABLES="GAME.omsave TURNS"; the last line is the check number of the game at
// the end, so that two programs can be compared.
TEST_CASE("full tables: the time of the steps in a kept game (#1382)", "[.full-tables-time]") {
    using Clock = std::chrono::steady_clock;
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    std::istringstream words(content::environment_variable("OPENMOO2_FULL_TABLES"));
    std::string file;
    int turns = 0;
    if (data.empty() || !(words >> file >> turns)) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_FULL_TABLES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    for (int round = 0; round < 3; ++round) {
        Game g;
        g.options.data_dir = data;
        g.options.load = file;
        g.session.rules = rules;
        g.session.game_mode = save::SidecarMode::modern;
        g.session.program_mode = save::SidecarMode::modern;
        const auto map = app::open_galaxy_map(g.options, g.session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        std::map<int, double> spent;
        for (int turn = 0; turn < turns; ++turn) {
            auto at_step = Clock::now();
            const auto from = at_step;
            sim::TurnHooks clocks;
            clocks.before_step = [&at_step](TurnState&, int) { at_step = Clock::now(); };
            clocks.after_step = [&at_step, &spent](TurnState&, const sim::StepRun& run) {
                spent[run.step] += std::chrono::duration<double, std::milli>(Clock::now() - at_step).count();
            };
            const std::string error = app::end_turn(g.session, clocks);
            INFO(error);
            REQUIRE(error.empty());
            spent[0] += std::chrono::duration<double, std::milli>(Clock::now() - from).count();
            g.session.pending_reports.clear();
            g.session.pending_news.clear();
            g.session.pending_effects.clear();
            g.session.pending_invaders.reset();
            g.session.game_end.reset();
        }
        std::string line = "round " + std::to_string(round) + ", ms per turn (0 = all):";
        for (const auto& [step, sum] : spent) {
            if (sum / turns >= 1) {
                line += " " + std::to_string(step) + ":" + std::to_string(static_cast<int>(sum / turns));
            }
        }
        std::cout << line << "\n" << to_hex(app::replay_digest(app::replay_image(*g.session.save))) << std::endl;
    }
}

// Hidden: where the time goes when ships of a kept game begin to explore (#2122). OPENMOO2_FULL_TABLES="GAME.omsave
// SHIPS"; the first empire's warships in orbit get their goals. The last line is the check number of the game with the
// orders and the scouts, so that two programs can be compared.
TEST_CASE("full tables: the time of exploring ships in a kept game (#2122)", "[.scouts-time]") {
    using Clock = std::chrono::steady_clock;
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    std::istringstream words(content::environment_variable("OPENMOO2_FULL_TABLES"));
    std::string file;
    std::size_t most = 0;
    if (data.empty() || !(words >> file >> most)) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_FULL_TABLES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    for (int round = 0; round < 5; ++round) {
        Game g;
        app::Session& s = g.session;
        g.options.data_dir = data;
        g.options.load = file;
        s.rules = rules;
        s.game_mode = save::SidecarMode::modern;
        s.program_mode = save::SidecarMode::modern;
        s.comforts = ComfortFeatures{};
        REQUIRE(app::open_galaxy_map(g.options, s));
        std::vector<std::uint16_t> ships;
        for (std::size_t i = 0; i < s.save->ships.size() && ships.size() < most; ++i) {
            const save::Ship& ship = s.save->ships[i];
            if (ship.used() && ship.owner == s.viewer && ship.mode == 0 && ship.raw[0x11] == 0) {
                ships.push_back(static_cast<std::uint16_t>(i));
            }
        }
        REQUIRE_FALSE(ships.empty());
        std::ostringstream line;
        const auto time = [&line](const char* what, const auto& work) {
            const auto from = Clock::now();
            work();
            line << ' ' << what << ' ' << std::chrono::duration<double, std::milli>(Clock::now() - from).count();
        };
        const auto viewer = static_cast<sim::PlayerId>(s.viewer);
        const auto play = app::play_rules(s);
        std::optional<sim::TurnState> state;
        time("state", [&] { state.emplace(*save::to_turn_state(*s.save, "time")); });
        time("nebulae", [&] { REQUIRE(app::fill_nebulae(s, *state).empty()); });
        time("texts", [&] { REQUIRE(app::fill_ship_texts(s, *state).empty()); });
        time("plan-each", [&] {
            for (int star = 0; star < state->num_stars; ++star) {
                (void)sim::plan_move(*state, *play, viewer, {ships[0]}, static_cast<std::uint8_t>(star));
            }
        });
        time("plan-together", [&] { (void)sim::plan_moves(*state, *play, viewer, {ships[0]}); });
        auto next = std::make_shared<save::SaveFile>(*s.save);
        time("copy", [&] { next = std::make_shared<save::SaveFile>(*s.save); });
        save::Bytes bytes;
        time("write", [&] { bytes = *save::serialize_save(*s.save, "time"); });
        time("read", [&] { REQUIRE(save::parse_save(bytes, "time", save::SaveLayout::of(*s.save))); });
        time("tables", [&] { REQUIRE(save::to_economy_state(*s.save, "time")); });
        time("store", [&] { REQUIRE_FALSE(save::apply_turn_state(*next, *state, "time")); });
        time("image", [&] { (void)app::replay_image(*s.save); });
        app::ScoutReport report;
        time("all", [&] { report = app::toggle_scouts(s, ships); });
        line << " started " << report.started << " sent " << report.sent << " done " << report.done;
        std::string check = to_hex(app::replay_digest(app::replay_image(*s.save)));
        for (const std::string& scout : app::scout_lines(s)) {
            check += " " + scout;
        }
        std::cout << "ms:" << line.str() << "\n" << check << std::endl;
    }
}
