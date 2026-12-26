// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden count for #1284: whole games of computer players with and without opt.events.come_again, and what the random
// events do to the empires. Owner's PC only:
//   MOO2_LBX_DIR=<data folder> OPENMOO2_EVENTS_AGAIN="EMPIRES LEVEL LUCKY SEED TURNS FILE" openmoo2_tests
//   "[.events-again]"
// LUCKY 1: the first empire has the gift of luck, 0: nobody has it. Every arm of a game appends its lines to FILE:
// "off" and "on" differ only in the switch, "dice" is "off" with one more random number at the start, which tells how
// much chance alone changes. In three of four games that number changes nothing at all: look only at those that differ.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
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
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

using sim::TurnState;

constexpr int kStepCreate = 26, kStepEffects = 28;
constexpr int kControl = 0x28, kGone = 0x24, kTreasury = 0x32, kLuck = 0x8B9, kPlanner = 3;
constexpr int kFirstMonster = 19, kLastMonster = 23, kDesignWanders = 0x14;

// What an empire has.
struct Wealth {
    int people = 0, colonies = 0, ships = 0;
    std::int64_t money = 0;
};

bool lives(const TurnState& ts, int colony) {
    return ts.colonies.i8(colony, 0) >= 0 && ts.colonies.i8(colony, 0) < ts.num_players &&
           ts.colonies.i16(colony, 2) >= 0 && ts.colonies.u8(colony, 6) == 0;
}

std::vector<Wealth> wealth_of(const TurnState& ts) {
    std::vector<Wealth> out(static_cast<std::size_t>(ts.num_players));
    for (int c = 0; c < ts.num_colonies; ++c) {
        if (lives(ts, c)) {
            Wealth& w = out[static_cast<std::size_t>(ts.colonies.i8(c, 0))];
            w.people += ts.colonies.u8(c, 0xA);
            ++w.colonies;
        }
    }
    for (int s = 0; s < ts.num_ships; ++s) {
        const int owner = ts.ships.i8(s, 0x63);
        if (owner >= 0 && owner < ts.num_players && ts.ships.u8(s, 0x64) < 3) {
            ++out[static_cast<std::size_t>(owner)].ships;
        }
    }
    for (int p = 0; p < ts.num_players; ++p) {
        out[static_cast<std::size_t>(p)].money = static_cast<std::int32_t>(ts.players.u32(p, kTreasury));
    }
    return out;
}

bool running(const TurnState& ts, int kind) {
    const int state = ts.events.u8(kind, 1);
    return state == sim::ev_running || state == sim::ev_run_news || state == sim::ev_new_news;
}

// One arm of a game.
struct Arm {
    int turn = 0;
    std::ostream* out = nullptr;
    std::array<int, sim::kEventKinds> before{};  // the slots' states before the draw
    std::vector<Wealth> wealth{};                // before the effects of the events
    std::set<int> under_monster{};               // colonies at a star with a wandering monster, before the battles
    std::set<int> gone{};

    template <class... T>
    void line(const T&... words) {
        *out << turn;
        ((*out << ' ' << words), ...);
        *out << '\n';
    }
};

// Colonies at stars where a wandering monster stands.
std::set<int> beside_monsters(const TurnState& ts) {
    std::set<int> stars;
    const int first = sim::layout_of(ts.players).code(sim::SpecialOwner::monster_1);
    for (int s = 0; s < ts.num_ships; ++s) {
        const int owner = ts.ships.u8(s, 0x63);
        if (owner >= first && owner <= first + kLastMonster - kFirstMonster && ts.ships.u8(s, kDesignWanders) == 1 &&
            ts.ships.u8(s, 0x64) == 0) {
            stars.insert(ts.ships.u16(s, 0x65));
        }
    }
    std::set<int> out;
    for (int c = 0; c < ts.num_colonies; ++c) {
        if (lives(ts, c) && stars.contains(ts.planets.u8(ts.colonies.i16(c, 2), 2))) {
            out.insert(c);
        }
    }
    return out;
}

// The hooks of a whole turn, which only look (but for the start: nobody is human, and who is lucky).
sim::TurnHooks hooks_for(Arm& arm, bool lucky, bool more_dice) {
    sim::TurnHooks h;
    h.before_step = [&arm, lucky, more_dice](TurnState& ts, int step) {
        if (arm.turn == 1 && step == 1) {
            ts.players.w8(0, kControl, kPlanner);
            for (int p = 0; p < ts.num_players; ++p) {
                ts.players.w8(p, kLuck, lucky && p == 0 ? 1 : 0);
            }
            if (more_dice) {
                (void)ts.rng.rnd(100);
            }
        }
        if (step == sim::kStepTurnBattleSearch) {
            arm.under_monster = beside_monsters(ts);
        }
        if (step == kStepCreate) {
            for (int k = 0; k < sim::kEventKinds; ++k) {
                arm.before[static_cast<std::size_t>(k)] = ts.events.u8(k, 1);
            }
        }
        if (step == kStepEffects) {
            arm.wealth = wealth_of(ts);
        }
    };
    h.after_step = [&arm](TurnState& ts, const sim::StepRun& run) {
        if (run.step == sim::kStepTurnBattleSearch) {
            for (const int c : arm.under_monster) {
                if (!lives(ts, c)) {
                    arm.line("monster_took");
                }
            }
        }
        if (run.step == kStepCreate) {
            for (int k = 0; k < 29; ++k) {
                const int state = ts.events.u8(k, 1);
                if (state != arm.before[static_cast<std::size_t>(k)]) {
                    arm.line("event", k, ts.events.i8(k, 0));
                }
            }
        }
        if (run.step == kStepEffects) {
            const auto now = wealth_of(ts);
            for (int p = 0; p < ts.num_players; ++p) {
                const Wealth& a = arm.wealth[static_cast<std::size_t>(p)];
                const Wealth& b = now[static_cast<std::size_t>(p)];
                if (a.people != b.people || a.colonies != b.colonies || a.ships != b.ships || a.money != b.money) {
                    arm.line("change", p, b.people - a.people, b.money - a.money, b.ships - a.ships,
                             b.colonies - a.colonies);
                }
            }
            for (const int k : {9, 14, 16, 25}) {
                if (running(ts, k)) {
                    arm.line("runs", k);
                }
            }
        }
    };
    return h;
}

// Empires that are out, and every 50 turns what each one has.
void look_at_empires(Arm& arm, const TurnState& ts) {
    for (int p = 0; p < ts.num_players; ++p) {
        if (ts.players.u8(p, kGone) != 0 && arm.gone.insert(p).second) {
            arm.line("out", p);
        }
    }
    if (arm.turn % 50 == 0) {
        const auto now = wealth_of(ts);
        for (int p = 0; p < ts.num_players; ++p) {
            const Wealth& w = now[static_cast<std::size_t>(p)];
            arm.line("has", p, w.people, w.money, w.ships, w.colonies);
        }
    }
}

}  // namespace

TEST_CASE("random events: whole games in which a kind can come again and in which it cannot (#1284)",
          "[.events-again]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string what = content::environment_variable("OPENMOO2_EVENTS_AGAIN");
    if (data.empty() || what.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_EVENTS_AGAIN is not set");
    }
    int empires = 0;
    int level = 0;
    int lucky = 0;
    std::uint32_t seed = 0;
    int turns = 0;
    std::string file;
    std::istringstream words(what);
    REQUIRE(words >> empires >> level >> lucky >> seed >> turns >> file);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-again-" + std::to_string(seed));
    fs::create_directories(folder);
    std::ofstream out(file, std::ios::app);
    REQUIRE(out);

    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(empires);
    s.galaxy_size = static_cast<std::uint8_t>(empires > 8 ? 3 : 1 + seed % 3);
    s.galaxy_age = static_cast<std::uint8_t>(seed % 3);
    s.difficulty = static_cast<std::uint8_t>(level);
    const app::NewGameChoices chosen{static_cast<std::uint8_t>(seed % 13), "RULER", 0, {}, {}};
    constexpr const char* kSwitch = "opt.events.come_again";
    auto recommended = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                           sim::default_preset(sim::RuleMode::remake));
    std::erase(recommended, kSwitch);
    for (const std::string arm_name : {"off", "on", "dice"}) {
        INFO("arm " << arm_name << ", seed " << seed);
        Game g;
        g.options.data_dir = data;
        g.options.seed = seed;
        g.session.rules = rules;
        g.session.game_mode = save::SidecarMode::modern;
        g.session.program_mode = save::SidecarMode::modern;
        g.session.save_dir = folder;
        g.session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
        app::open_assets(g.session);
        g.session.new_game_rule_options = recommended;
        if (arm_name == "on") {
            g.session.new_game_rule_options.emplace_back(kSwitch);
            std::ranges::sort(g.session.new_game_rule_options);
        }
        const auto map = app::start_new_game(g.options, g.session, s, chosen);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        REQUIRE(app::play_rules(g.session)->events.come_again == (arm_name == "on"));
        Arm arm;
        arm.out = &out;
        out << "game " << arm_name << ' ' << empires << ' ' << level << ' ' << lucky << ' ' << seed << '\n';
        std::string stopped;
        const auto begin = std::chrono::steady_clock::now();
        for (int t = 1; t <= turns && stopped.empty(); ++t) {
            arm.turn = t;
            const std::string error =
                app::end_turn(g.session, hooks_for(arm, lucky == 1, t == 1 && arm_name == "dice"));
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
            look_at_empires(arm, *state);
            if (empires - static_cast<int>(arm.gone.size()) <= 1) {
                stopped = "alone";
            }
        }
        const auto spent = std::chrono::steady_clock::now() - begin;
        arm.line("end", std::chrono::duration_cast<std::chrono::milliseconds>(spent).count(),
                 stopped.empty() ? "turns" : stopped);
        out.flush();
        CHECK(stopped.find("error") == std::string::npos);
    }
    fs::remove_all(folder);
}
