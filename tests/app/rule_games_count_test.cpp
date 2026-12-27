// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden count of whole games of computer players with and without one switch: when the council meets for the first
// time
// (#1430), planets that computer players destroy (#1499), and the alliances of computer players (#1568). Owner's PC
// only:
//   MOO2_LBX_DIR=<data folder> OPENMOO2_RULE_GAMES="SWITCH EMPIRES SIZE LEVEL SEED TURNS FILE [GALAXY OPTIONS]"
//   openmoo2_tests "[.rule-games]"
// SIZE 0 to 3; level 0 to 4. "off" and "on" differ only in the switch. OPENMOO2_RULE_GAMES_WEAPON=TURN gives every
// computer ship the weapon that destroys planets from that turn on, because whole games hardly ever see it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

using sim::TurnState;

constexpr int kCouncilStep = 46, kControl = 0x28, kGone = 0x24, kTreaty = 0x627, kReputation = 0x6D7, kPlanner = 3;
constexpr int kOwnerMark = 0x14, kColonyOwner = 0, kOutpost = 6, kKind = 4;
constexpr int kColonyLostMessage = 11, kByWeapon = 2;

// What one arm of a game has seen.
struct Arm {
    int turn = 0;
    int weapon_from = 0;  // 0 = the ships keep their weapons
    int first_council = 0;
    int by_weapon = 0;         // colonies lost to the weapon
    int planets_gone = 0;      // of them with the planet
    int broken = 0;            // alliances that ended while both empires lived
    std::vector<int> pairs{};  // treaty of each pair in the turn before
};

bool lives(const TurnState& ts, int empire) {
    return ts.players.u8(empire, kGone) == 0;
}

// The hooks of a whole turn: nobody is human, everything else only looks.
sim::TurnHooks hooks_for(Arm& arm) {
    sim::TurnHooks h;
    h.before_step = [&arm](TurnState& ts, int step) {
        if (arm.turn == 1 && step == 1) {
            ts.players.w8(0, kControl, kPlanner);
        }
        if (arm.weapon_from != 0 && arm.turn >= arm.weapon_from && step == sim::kStepTurnBattleSearch) {
            constexpr int kFirstWeapon = 0x1C, kLastSlot = 7, kWeapon = 0x26, kShipKind = 0x11, kOwner = 0x63;
            for (int s = 0; s < ts.num_ships; ++s) {
                if (ts.ships.u8(s, kOwner) < ts.num_players && ts.ships.u8(s, kShipKind) == 0) {
                    ts.ships.w16(s, kFirstWeapon + 8 * kLastSlot, kWeapon);
                }
            }
        }
    };
    h.after_step = [&arm](TurnState& ts, const sim::StepRun& run) {
        if (run.step != kCouncilStep) {
            return;
        }
        for (const sim::TurnEffect& e : ts.effects) {
            if (e.source == "council" && e.v.size() == 1 && e.v[0] == -1 && arm.first_council == 0) {
                arm.first_council = arm.turn;
            }
            arm.by_weapon +=
                e.source == "battles" && e.v.size() > 2 && e.v[0] == kColonyLostMessage && e.v[2] == kByWeapon ? 1 : 0;
            arm.planets_gone += e.source == sim::kPlanetDestroyed ? 1 : 0;
        }
    };
    return h;
}

// Counts the alliances that ended, and writes a line every 25 turns.
void look(Arm& arm, const TurnState& ts, std::ostream& out) {
    int alliances = 0, pacts = 0, wars = 0, living = 0, reputation = 0;
    std::vector<int> now;
    for (int a = 0; a < ts.num_players; ++a) {
        living += lives(ts, a) ? 1 : 0;
        for (int b = 0; b < ts.num_players; ++b) {
            const bool both = a != b && lives(ts, a) && lives(ts, b);
            const int treaty = both ? ts.players.u8_of(a, kTreaty, b) : -1;
            now.push_back(treaty);
            if (both && a < b) {
                alliances += treaty == 2 ? 1 : 0;
                pacts += treaty == 1 ? 1 : 0;
                wars += treaty >= 4 ? 1 : 0;
                const std::size_t at = now.size() - 1;
                arm.broken += !arm.pairs.empty() && arm.pairs[at] == 2 && treaty != 2 ? 1 : 0;
            }
            reputation += both ? ts.players.i8_of(a, kReputation, b) : 0;
        }
    }
    arm.pairs = std::move(now);
    if (arm.turn % 25 != 0) {
        return;
    }
    int settled = 0, colonies = 0, planets = 0;
    for (int s = 0; s < ts.num_stars; ++s) {
        settled += ts.stars.u8(s, kOwnerMark) != 0xFF ? 1 : 0;
    }
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i8(c, kColonyOwner);
        colonies += owner >= 0 && owner < ts.num_players && ts.colonies.u8(c, kOutpost) == 0 ? 1 : 0;
    }
    for (int p = 0; p < ts.num_planets; ++p) {
        planets += ts.planets.u8(p, kKind) == 3 ? 1 : 0;
    }
    out << arm.turn << " settled " << settled << " of " << ts.num_stars << " council " << arm.first_council
        << " colonies " << colonies << " planets " << planets << " by_weapon " << arm.by_weapon << " gone "
        << arm.planets_gone << " living " << living << " alliances " << alliances << " pacts " << pacts << " wars "
        << wars << " broken " << arm.broken << " reputation " << reputation << '\n';
}

}  // namespace

TEST_CASE("rule games: whole games of computer players with and without one switch", "[.rule-games]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string what = content::environment_variable("OPENMOO2_RULE_GAMES");
    if (data.empty() || what.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_RULE_GAMES is not set");
    }
    std::string id;
    int empires = 0, size = 0, level = 0, turns = 0;
    std::uint32_t seed = 0;
    std::string file;
    std::istringstream words(what);
    REQUIRE(words >> id >> empires >> size >> level >> seed >> turns >> file);
    REQUIRE(sim::find_rule_option(sim::rule_option_registry(), id) != nullptr);
    std::vector<std::string> options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                           sim::default_preset(sim::RuleMode::remake));
    std::erase(options, id);
    for (std::string more; words >> more;) {
        options.push_back(more);
    }
    const std::string weapon = content::environment_variable("OPENMOO2_RULE_GAMES_WEAPON");
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-rule-games-" + std::to_string(seed));
    fs::create_directories(folder);
    std::ofstream out(file, std::ios::app);
    REQUIRE(out);
    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(empires);
    s.galaxy_size = static_cast<std::uint8_t>(size);
    s.galaxy_age = static_cast<std::uint8_t>(seed % 3);
    s.difficulty = static_cast<std::uint8_t>(level);
    const app::NewGameChoices chosen{static_cast<std::uint8_t>(seed % 13), "RULER", 0, {}, {}};
    for (const bool on : {false, true}) {
        INFO(id << (on ? " on" : " off") << ", seed " << seed);
        Game g;
        g.options.data_dir = data;
        g.options.seed = seed;
        g.session.rules = rules;
        g.session.game_mode = save::SidecarMode::modern;
        g.session.program_mode = save::SidecarMode::modern;
        g.session.save_dir = folder;
        g.session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
        app::open_assets(g.session);
        g.session.new_game_rule_options = options;
        if (on) {
            g.session.new_game_rule_options.push_back(id);
        }
        std::ranges::sort(g.session.new_game_rule_options);
        const auto map = app::start_new_game(g.options, g.session, s, chosen);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        Arm arm;
        arm.weapon_from = weapon.empty() ? 0 : std::stoi(weapon);
        out << "game " << (on ? "on" : "off") << ' ' << what << '\n';
        std::string error;
        for (int t = 1; t <= turns && error.empty(); ++t) {
            arm.turn = t;
            error = app::end_turn(g.session, hooks_for(arm));
            g.session.pending_reports.clear();
            g.session.pending_news.clear();
            g.session.pending_effects.clear();
            g.session.pending_invaders.reset();
            g.session.game_end.reset();
            const auto state = save::to_turn_state(*g.session.save, "count");
            REQUIRE(state.has_value());
            look(arm, *state, out);
        }
        out << "end " << (error.empty() ? "turns" : error) << '\n';
        out.flush();
        CHECK(error.empty());
    }
    fs::remove_all(folder);
}
