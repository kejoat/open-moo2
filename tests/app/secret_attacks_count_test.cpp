// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden count for #985: whole games of several people at one computer with and without fix.ai.secret_attacks, and what
// the secret attacks of the computer players do to them. Owner's PC only:
//   MOO2_LBX_DIR=<data folder> OPENMOO2_SECRET_ATTACKS="PEOPLE EMPIRES SEED TURNS FILE" openmoo2_tests
//   "[.secret-attacks]"
// Every arm of a game appends its lines to FILE. The people are played by the planners of the computer players before
// each turn, with a computer player's bonus; they accept offers, refuse demands and attack only whom they are at war
// with. Nobody plays the planners' empires differently in the arms: "off" and "on" differ only in the switch, "dice" is
// "off" with one more random number from turn 2 on until its colonies or ships differ from those of "off", which tells
// how much chance alone changes. One drawn in turn 1 changes nothing: the generator falls into step again (#1782).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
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
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

using sim::TurnState;
namespace dip = sim::dip;

constexpr int kPerson = 100;  // the control byte of a human
constexpr int kPlanner = 3;   // that of a computer player
constexpr int kNoPlan = -1;
constexpr int kInvadeTask = 6;  // of a ship that flies to a planned attack

// The offers an empire makes by itself, which the people accept; everything else is a demand.
constexpr std::array<int, 7> kOffers{0x53, 0x54, 0x55, 0x61, 0x62, 0x63, 0x64};

// One arm of a game: the empires' plans and colonies from turn to turn.
struct Arm {
    int people = 0;
    int turn = 0;
    std::ostream* out = nullptr;
    std::map<int, int> plan;                           // empire -> planned planet
    std::map<int, int> sent;                           // empire -> planet its fleet has set out for
    std::map<int, std::pair<int, int>> before_battle;  // empire -> planet and its owner
    std::map<int, int> owners;                         // colony -> owner
    std::map<int, int> last_attack;                    // colony -> turn of the last secret attack on it
    std::set<int> gone;

    template <class... T>
    void line(const T&... words) {
        *out << turn;
        ((*out << ' ' << words), ...);
        *out << '\n';
    }
};

int control(const TurnState& ts, int p) {
    return ts.players.u8(p, dip::kCtl);
}
bool alive(const TurnState& ts, int p) {
    return ts.players.u8(p, dip::kElim) == 0;
}
int owner_of_planet(const TurnState& ts, int planet) {
    const int colony = planet < 0 ? -1 : ts.planets.i16(planet, 0);
    return colony < 0 ? -1 : ts.colonies.i8(colony, 0);
}

// The colonies that stand, with their owners.
std::map<int, int> colonies_of(const TurnState& ts) {
    std::map<int, int> out;
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i8(c, 0);
        if (owner >= 0 && owner < ts.num_players && ts.colonies.i16(c, 2) >= 0 && ts.colonies.u8(c, 6) == 0) {
            out[c] = owner;
        }
    }
    return out;
}

// New and dropped plans since the last look.
void look_at_plans(Arm& arm, const TurnState& ts, const char* where) {
    for (int p = 0; p < ts.num_players; ++p) {
        if (control(ts, p) == kPerson) {
            continue;
        }
        const int now = ts.players.i16(p, dip::kPlan);
        const int old = arm.plan.contains(p) ? arm.plan[p] : kNoPlan;
        if (now != kNoPlan && now != old) {
            arm.line("plan", p, "on", owner_of_planet(ts, now), "noted", ts.players.i8(p, dip::kPlanAgainst), where);
        } else if (now == kNoPlan && old != kNoPlan) {
            arm.line("dropped", p, where);
        }
        arm.plan[p] = now;
    }
}

// What the people do before the turn ends: answers to the computer players, then the planners' orders for their
// empires.
void people_play(TurnState& ts, const sim::TurnRules& rules) {
    std::vector<int> control_bytes;
    for (int p = 0; p < ts.num_players; ++p) {
        control_bytes.push_back(control(ts, p));
    }
    const int seat = ts.current_player;
    for (int h = 0; h < ts.num_players; ++h) {
        if (control_bytes[static_cast<std::size_t>(h)] != kPerson || !alive(ts, h)) {
            continue;
        }
        ts.current_player = h;
        for (int a = 0; a < ts.num_players; ++a) {
            const int message = ts.players.u8_of(a, dip::kEvPool, h);
            if (a == h || message == 0 || !alive(ts, a) || control_bytes[static_cast<std::size_t>(a)] == kPerson) {
                continue;
            }
            sim::Command c;
            c.player = static_cast<sim::PlayerId>(h);
            if (sim::is_proposal_message(message)) {
                const bool yes = std::ranges::find(kOffers, message) != kOffers.end();
                c.order = sim::AnswerEmpire{static_cast<std::uint8_t>(a), yes, 0};
            } else {
                c.order =
                    sim::ReadReport{sim::ReadReport::Kind::message, static_cast<std::uint8_t>(a), std::uint8_t{3}};
            }
            (void)sim::apply_command(ts, rules, c);
            ts.players.w8_of(a, dip::kEvPool, h, 0);
        }
    }
    ts.current_player = seat;
    // The planners take the people for computer players and leave the others alone.
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w8(p, dip::kCtl, control_bytes[static_cast<std::size_t>(p)] == kPerson ? kPlanner : kPerson);
    }
    sim::TurnHooks orders;
    for (int step = 1; step <= sim::kTurnStepCount; ++step) {
        const bool planner =
            step == sim::kStepAiComputeData || (step >= sim::kStepAiEmpireNeeds && step <= sim::kStepAiResearchPass);
        if (!planner) {
            orders.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
        }
    }
    const auto date = ts.stardate;
    const auto jobs = ts.job_memory;
    const std::size_t effects = ts.effects.size();
    const std::size_t notes = ts.notes.size();
    (void)sim::run_turn(ts, rules, orders);
    ts.stardate = date;
    ts.job_memory = jobs;
    ts.effects.resize(effects);
    ts.notes.resize(notes);
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w8(p, dip::kCtl, control_bytes[static_cast<std::size_t>(p)]);
    }
    ts.rng.set_log(&ts.draws);  // of the turn that waits
}

// The hooks of a whole turn: the people's part and the count.
sim::TurnHooks hooks_for(Arm& arm, const sim::TurnRules& rules, const std::set<int>& people) {
    sim::TurnHooks h;
    const auto with_bonus = [](int step) {  // the economy steps count the people as computer players
        return step == sim::kStepTurnColonyStep || step == sim::kStepEconColonyPass ||
               step == sim::kStepTurnPlayerEconomyStep || step == sim::kStepEconColonyPassSecond;
    };
    h.before_step = [&arm, &rules, &people, with_bonus](TurnState& ts, int step) {
        if (step == sim::kStepScreenCallbackAssign) {
            people_play(ts, rules);
            look_at_plans(arm, ts, "answer");
        }
        if (with_bonus(step)) {
            for (const int p : people) {
                ts.players.w8(p, dip::kCtl, kPlanner);
            }
        }
        if (step == sim::kStepTurnBattleSearch) {
            arm.before_battle.clear();
            for (int p = 0; p < ts.num_players; ++p) {
                const int planet = ts.players.i16(p, dip::kPlan);
                if (control(ts, p) != kPerson && planet != kNoPlan) {
                    arm.before_battle[p] = {planet, owner_of_planet(ts, planet)};
                }
            }
        }
    };
    h.after_step = [&arm, &people, with_bonus](TurnState& ts, const sim::StepRun& run) {
        if (with_bonus(run.step)) {
            for (const int p : people) {
                ts.players.w8(p, dip::kCtl, kPerson);
            }
        }
        if (run.step == sim::kStepAiFleetPass) {
            for (int s = 0; s < ts.num_ships; ++s) {
                const int p = ts.ships.i8(s, 0x63);
                if (p < 0 || p >= ts.num_players || ts.ships.u8(s, 0x64) >= 3 || ts.ships.u8(s, 0x7F) != kInvadeTask) {
                    continue;
                }
                const int planet = ts.players.i16(p, dip::kPlan);
                if (planet != kNoPlan && (!arm.sent.contains(p) || arm.sent[p] != planet)) {
                    arm.sent[p] = planet;
                    arm.line("fleet", p, "to", owner_of_planet(ts, planet));
                }
            }
        }
        if (run.step == sim::kStepTurnBattleSearch) {
            // The plan is used up: the computer player stands at the planet and chooses what to attack.
            for (const auto& [p, plan] : arm.before_battle) {
                if (ts.players.i16(p, dip::kPlan) == kNoPlan) {
                    const auto [planet, owner] = plan;
                    arm.line("arrived", p, "at", owner);
                    arm.plan[p] = kNoPlan;
                    const int colony = ts.planets.i16(planet, 0);
                    for (const auto& [c, o] : arm.owners) {
                        if (ts.colonies.i16(c, 2) == planet || c == colony) {
                            arm.last_attack[c] = arm.turn;
                        }
                    }
                }
            }
        }
        look_at_plans(arm, ts, std::to_string(run.step).c_str());
    };
    // The scene a person sees before an attack planned in secret.
    h.battle_speech = [&arm](TurnState&, sim::EconomyState&, int attacker, int defender, int) {
        arm.line("struck", attacker, "at", defender);
        return 0;
    };
    // A person attacks monsters and whom he is at war with.
    h.battle_target = [](TurnState& ts, sim::EconomyState& tables, int star, int human) {
        const auto foe = [&tables, &ts, human](int q) {
            const int treaty = q < ts.num_players ? tables.players.u8_of(human, dip::kTreaty, q) : 4;
            return treaty >= 4 && treaty <= 6;
        };
        for (int s = 0; s < ts.num_ships; ++s) {
            const int q = tables.ships.i8(s, 0x63);
            if (q >= 0 && q != human && tables.ships.u8(s, 0x64) == 0 && tables.ships.u16(s, 0x65) == star && foe(q)) {
                return std::pair{q, -1};
            }
        }
        for (int c = 0; c < ts.num_colonies; ++c) {
            const int q = tables.colonies.i8(c, 0);
            const int planet = tables.colonies.i16(c, 2);
            if (q >= 0 && q != human && q < ts.num_players && planet >= 0 && tables.planets.u8(planet, 2) == star &&
                foe(q)) {
                return std::pair{-1, c};
            }
        }
        return std::pair{-1, -1};
    };
    h.colony_choice = [](TurnState&, sim::EconomyState&, const sim::ColonyChoice& c) {
        return c.troops > 0 ? 3 : c.stage == 1 && c.bombs > 0 ? 2 : -1;
    };
    return h;
}

// Colonies that changed hands, empires that are out, and every 25 turns the size of each empire.
void look_at_empires(Arm& arm, const TurnState& ts) {
    const auto now = colonies_of(ts);
    for (const auto& [c, owner] : arm.owners) {
        const auto it = now.find(c);
        const int to = it == now.end() ? -1 : it->second;
        if (to != owner) {
            const bool secret = arm.last_attack.contains(c) && arm.turn - arm.last_attack[c] <= 5;
            arm.line("lost", owner, "to", to, secret ? "secret" : "open");
        }
    }
    arm.owners = now;
    for (int p = 0; p < ts.num_players; ++p) {
        if (!alive(ts, p) && arm.gone.insert(p).second) {
            arm.line("out", p);
        }
    }
    if (arm.turn % 25 == 0) {
        std::vector<int> size(static_cast<std::size_t>(ts.num_players), 0);
        for (const auto& [c, owner] : now) {
            size[static_cast<std::size_t>(owner)] += ts.colonies.u8(c, 0xA);
        }
        std::ostringstream all;
        for (const int people : size) {
            all << ' ' << people;
        }
        arm.line("people" + all.str());
    }
}

// The colonies and ships of a save as one text: two games that have gone different ways differ in it.
std::string board_of(const save::SaveFile& save) {
    std::string out;
    for (const save::Colony& c : save.colonies) {
        out.append(c.raw.begin(), c.raw.end());
    }
    for (const save::Ship& s : save.ships) {
        out.append(s.raw.begin(), s.raw.end());
    }
    return out;
}

}  // namespace

TEST_CASE("secret attacks: whole games of several people with and without the repair (#985)", "[.secret-attacks]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string what = content::environment_variable("OPENMOO2_SECRET_ATTACKS");
    if (data.empty() || what.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SECRET_ATTACKS is not set");
    }
    int people = 0;
    int empires = 0;
    std::uint32_t seed = 0;
    int turns = 0;
    std::string file;
    std::istringstream words(what);
    REQUIRE(words >> people >> empires >> seed >> turns >> file);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-secret-" + std::to_string(seed) + "-" + std::to_string(people));
    fs::create_directories(folder);
    std::ofstream out(file, std::ios::app);
    REQUIRE(out);

    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(empires);
    s.galaxy_size = static_cast<std::uint8_t>(1 + seed % 3);
    s.galaxy_age = static_cast<std::uint8_t>(seed % 3);
    s.difficulty = static_cast<std::uint8_t>(2 + seed / 3 % 3);  // below 2 the computer players plan none
    std::vector<app::NewGameChoices> chosen;
    for (int p = 0; p < people; ++p) {
        chosen.push_back({static_cast<std::uint8_t>((seed + static_cast<std::uint32_t>(3 * p)) % 13),
                          "RULER",
                          static_cast<std::uint8_t>(p),
                          {},
                          {}});
    }
    const auto recommended = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                 sim::default_preset(sim::RuleMode::remake));
    std::vector<std::size_t> off_boards;  // of "off", turn by turn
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
        std::erase(g.session.new_game_rule_options, "fix.ai.secret_attacks");
        if (arm_name == "on") {
            g.session.new_game_rule_options.emplace_back("fix.ai.secret_attacks");
            std::ranges::sort(g.session.new_game_rule_options);
        }
        const auto map = people == 1 ? app::start_new_game(g.options, g.session, s, chosen[0])
                                     : app::start_new_game(g.options, g.session, s, chosen);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        Arm arm;
        arm.people = people;
        arm.out = &out;
        std::set<int> humans;
        for (int p = 0; p < people; ++p) {
            humans.insert(p);
        }
        out << "game " << arm_name << ' ' << people << ' ' << empires << ' ' << seed << ' ' << int{s.difficulty} << ' '
            << int{s.galaxy_size} << '\n';
        const auto turn_rules = app::play_rules(g.session);
        REQUIRE(turn_rules->diplomacy.fix_secret_attacks == (arm_name == "on"));
        std::string stopped;
        int changed_in = 0;  // "dice": the first turn whose board differs from that of "off"
        for (int t = 1; t <= turns && stopped.empty(); ++t) {
            arm.turn = t;
            sim::TurnHooks hooks = hooks_for(arm, *turn_rules, humans);
            if (t > 1 && changed_in == 0 && arm_name == "dice") {
                hooks.before_step = [inner = hooks.before_step](TurnState& ts, int step) {
                    if (step == 1) {
                        (void)ts.rng.rnd(100);
                    }
                    inner(ts, step);
                };
            }
            const std::string error = app::end_turn(g.session, hooks);
            if (!error.empty()) {
                stopped = "error " + error;
                break;
            }
            g.session.pending_reports.clear();
            g.session.pending_news.clear();
            g.session.pending_effects.clear();
            g.session.pending_invaders.reset();
            g.session.game_end.reset();
            const std::size_t board = std::hash<std::string>{}(board_of(*g.session.save));
            const auto turn = static_cast<std::size_t>(t - 1);
            if (arm_name == "off") {
                off_boards.push_back(board);
            } else if (arm_name == "dice" && changed_in == 0 &&
                       (turn >= off_boards.size() || off_boards[turn] != board)) {
                changed_in = t;
                arm.line("changed");
            }
            const auto state = save::to_turn_state(*g.session.save, "count");
            REQUIRE(state.has_value());
            look_at_empires(arm, *state);
            int left = 0;
            int others = 0;
            for (int p = 0; p < state->num_players; ++p) {
                (humans.contains(p) ? left : others) += alive(*state, p) ? 1 : 0;
            }
            if (left == 0 || others == 0) {
                stopped = left == 0 ? "nobody" : "alone";
            }
        }
        if (arm_name == "dice") {
            INFO("the extra random numbers changed no colony and no ship: this game measures no chance");
            CHECK(changed_in != 0);
        }
        arm.line("end", stopped.empty() ? "turns" : stopped);
        out.flush();
        CHECK(stopped.find("error") == std::string::npos);
    }
    fs::remove_all(folder);
}
