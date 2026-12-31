// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden count for #985, #2583 and #2668: whole games of one or several people at one computer with and without some
// switches, and what the secret attacks of the computer players do to them. Owner's PC only:
//   MOO2_LBX_DIR=<data folder> OPENMOO2_SECRET_ATTACKS="PEOPLE EMPIRES SEED TURNS FILE [SPIES [SWITCH ...] [log]]"
//   openmoo2_tests "[.secret-attacks]"
// Arms of a game: "off" without any of the switches, each switch alone under its own name, "all" with all of them when
// there are several, and "dice": "off" with one more random number from turn 2 on until its colonies or ships differ
// from those of "off", which tells how much chance alone changes. One drawn in turn 1 changes nothing: the generator
// falls into step again (#1782). All other rules are the recommended ones; without a SWITCH they are
// fix.ai.secret_attacks, fix.ai.plan_owner and fix.ai.revenge_plan: each of the three makes a plan note its victim.
// Every arm appends its lines to FILE; with `log` the program's own log of all battles and plans goes to FILE.log.
// SPIES (0 to 63): that many of the people's spies sabotage every computer empire they know, turn after turn. Without
// them the people give nobody a reason for anger, so no plan of revenge is ever made (none in 82 games, #2583). The
// people are played by the planners of the computer players before each turn, with a computer player's bonus; they
// accept offers, refuse demands and attack only whom they are at war with. Nobody plays differently in the arms, and
// that is checked: up to the first step in which a switch may act, a game must be the same as "off" to the last byte.
// "lost A to B secret|open|otherwise by C": a colony of A; B has it now (-1: it is gone); C is whose battle it was. It
// is lost to a secret attack when C had planned it against A and its fleet had come to that star in this turn or one of
// the five before; "otherwise" is what no battle did (a rising, a star that explodes, a system that is handed over).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/audience_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

using sim::TurnState;
namespace dip = sim::dip;

constexpr int kPerson = 100;  // the control byte of a human
constexpr int kPlanner = 3;   // that of a computer player
constexpr int kNoPlan = -1;

// The offers an empire makes by itself, which the people accept; everything else is a demand.
constexpr std::array<int, 7> kOffers{0x53, 0x54, 0x55, 0x61, 0x62, 0x63, 0x64};

// One arm of a game: the empires' plans and colonies from turn to turn.
struct Arm {
    int people = 0;
    int turn = 0;
    std::ostream* out = nullptr;
    std::map<int, int> plan;                           // empire -> planned planet
    std::map<int, std::pair<int, int>> before_battle;  // empire -> planet of its plan and whom the plan is against
    std::map<int, int> owners;                         // planet with a colony -> owner, as last looked at
    struct Arrival {
        int turn = 0, star = -1, planner = -1, victim = -1;
    };
    std::vector<Arrival> arrivals;  // the fleets of secret plans that have reached their star
    struct Battle {
        int star = -1, attacker = -1;
    };
    std::optional<Battle> battle;  // the last one that began; what it did to the colonies is not booked yet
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

// The planets with a colony that stands, and its owner. By planet: a free colony record is soon used again.
std::map<int, int> colonies_of(const TurnState& ts) {
    std::map<int, int> out;
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i8(c, 0);
        if (owner >= 0 && owner < ts.num_players && ts.colonies.i16(c, 2) >= 0 && ts.colonies.u8(c, 6) == 0) {
            out[ts.colonies.i16(c, 2)] = owner;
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

// Books every colony that has another owner than at the last look: to the battle that began last, if there is one.
void book_losses(Arm& arm, const TurnState& ts) {
    constexpr int kSiege = 5;  // turns after the fleet's arrival in which its attack still counts as the secret one
    const auto now = colonies_of(ts);
    for (const auto& [planet, owner] : arm.owners) {
        const auto it = now.find(planet);
        const int to = it == now.end() ? -1 : it->second;
        if (to == owner) {
            continue;
        }
        if (!arm.battle || arm.battle->star != ts.planets.u8(planet, 2)) {
            arm.line("lost", owner, "to", to, "otherwise by -1");
            continue;
        }
        const auto [star, attacker] = *arm.battle;
        const bool secret =
            std::ranges::any_of(arm.arrivals, [&, at = star, by = attacker, victim = owner](const Arm::Arrival& a) {
                return a.star == at && a.planner == by && a.victim == victim && arm.turn - a.turn <= kSiege;
            });
        arm.line("lost", owner, "to", to, secret ? "secret by" : "open by", attacker);
    }
    arm.owners = now;
    arm.battle.reset();
}

// The plans that were used up since the battles began: the fleet stands at its star and chooses what to attack.
void look_at_arrivals(Arm& arm, const TurnState& ts) {
    std::erase_if(arm.before_battle, [&arm, &ts](const auto& entry) {
        const auto& [p, plan] = entry;
        if (ts.players.i16(p, dip::kPlan) != kNoPlan) {
            return false;
        }
        const auto [planet, victim] = plan;
        if (ts.players.i8(p, dip::kPlanAgainst) != -1) {  // using a plan clears this; fix.ai.plan_owner only drops it
            arm.line("dropped", p, "at", victim, "star");
            arm.plan[p] = kNoPlan;
            return true;
        }
        arm.line("arrived", p, "at", victim);
        arm.plan[p] = kNoPlan;
        arm.arrivals.push_back({arm.turn, ts.planets.u8(planet, 2), p, victim});
        return true;
    });
}

// What the people do before the turn ends: answers to the computer players, then the planners' orders for their
// empires.
void people_play(TurnState& ts, const sim::TurnRules& rules, ui::Assets& assets) {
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
                c.order = sim::ReadReport{sim::ReadReport::Kind::message, static_cast<std::uint8_t>(a),
                                          ui::audience_wordings(assets, static_cast<std::size_t>(message))};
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
    // The turn around this one has set these two for itself, and the end of this one clears them (#2069).
    const auto jobs_of_turn = ts.economy_shell.job_memory;
    const bool pays_back = ts.economy_shell.completion_pays_back;
    const std::size_t effects = ts.effects.size();
    const std::size_t notes = ts.notes.size();
    (void)sim::run_turn(ts, rules, orders);
    ts.stardate = date;
    ts.job_memory = jobs;
    ts.economy_shell.job_memory = jobs_of_turn;
    ts.economy_shell.completion_pays_back = pays_back;
    ts.effects.resize(effects);
    ts.notes.resize(notes);
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w8(p, dip::kCtl, control_bytes[static_cast<std::size_t>(p)]);
    }
    ts.rng.set_log(&ts.draws);  // of the turn that waits
}

// Every person has `spies` spies at every computer empire he knows, who sabotage it.
void people_spy(TurnState& ts, int spies) {
    constexpr int kSpyByte = 0xE57, kSabotage = 0x40;
    for (int h = 0; h < ts.num_players; ++h) {
        for (int a = 0; a < ts.num_players; ++a) {
            if (a != h && control(ts, h) == kPerson && control(ts, a) != kPerson && alive(ts, h) && alive(ts, a) &&
                ts.players.u8_of(h, dip::kContact, a) == 1) {
                ts.players.w8_of(h, kSpyByte, a, kSabotage | spies);
            }
        }
    }
}

// The hooks of a whole turn: the people's part and the count.
sim::TurnHooks hooks_for(Arm& arm, const sim::TurnRules& rules, const std::set<int>& people, int spies,
                         ui::Assets& assets) {
    sim::TurnHooks h;
    const auto with_bonus = [](int step) {  // the economy steps count the people as computer players
        return step == sim::kStepTurnColonyStep || step == sim::kStepEconColonyPass ||
               step == sim::kStepTurnPlayerEconomyStep || step == sim::kStepEconColonyPassSecond;
    };
    h.before_step = [&arm, &rules, &people, &assets, with_bonus, spies](TurnState& ts, int step) {
        if (step == sim::kStepScreenCallbackAssign) {
            people_play(ts, rules, assets);
            if (spies > 0) {
                people_spy(ts, spies);
            }
            look_at_plans(arm, ts, "answer");
        }
        if (with_bonus(step)) {
            for (const int p : people) {
                ts.players.w8(p, dip::kCtl, kPlanner);
            }
        }
        book_losses(arm, ts);  // of the step before, so that a colony that comes and goes in one turn is seen
        if (step == sim::kStepTurnBattleSearch) {
            arm.before_battle.clear();
            for (int p = 0; p < ts.num_players; ++p) {
                const int planet = ts.players.i16(p, dip::kPlan);
                if (control(ts, p) != kPerson && planet != kNoPlan) {
                    arm.before_battle[p] = {planet, ts.players.i8(p, dip::kPlanAgainst)};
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
        if (run.step == sim::kStepTurnBattleSearch) {
            look_at_arrivals(arm, ts);
            book_losses(arm, ts);
        }
        look_at_plans(arm, ts, std::to_string(run.step).c_str());
    };
    h.battle_begins = [&arm](const TurnState& ts, const sim::BattleFight& f) {
        book_losses(arm, ts);  // of the battle before this one
        look_at_arrivals(arm, ts);
        arm.battle = Arm::Battle{f.star, f.attacker};
    };
    // The scene a person sees before an attack planned in secret: it draws one of its wordings, as in the game.
    h.battle_speech = [&arm, &assets](TurnState&, sim::EconomyState&, int attacker, int defender, int message) {
        arm.line("struck", attacker, "at", defender);
        return int{ui::audience_wordings(assets, static_cast<std::size_t>(message))};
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
    // Nobody votes for the person, but the council meets and the others draw for their votes.
    h.council_vote = [](const sim::CouncilState&, const sim::CouncilRules&) { return sim::kCouncilNobody; };
    h.colony_choice = [](TurnState&, sim::EconomyState&, const sim::ColonyChoice& c) {
        return c.troops > 0 ? 3 : c.stage == 1 && c.bombs > 0 ? 2 : -1;
    };
    return h;
}

// Colonies that changed hands, empires that are out, and every 25 turns the size of each empire.
void look_at_empires(Arm& arm, const TurnState& ts) {
    book_losses(arm, ts);  // of the steps behind the battles
    for (int p = 0; p < ts.num_players; ++p) {
        if (!alive(ts, p) && arm.gone.insert(p).second) {
            arm.line("out", p);
        }
    }
    if (arm.turn % 25 == 0) {
        std::vector<int> size(static_cast<std::size_t>(ts.num_players), 0);
        for (const auto& [planet, owner] : arm.owners) {
            size[static_cast<std::size_t>(owner)] += ts.colonies.u8(ts.planets.i16(planet, 0), 0xA);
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

// The players' tables and the random generator after one step of a turn.
struct StepMark {
    int turn = 0, step = 0;
    std::size_t state = 0;
    bool operator==(const StepMark&) const = default;
};
StepMark mark_of(const TurnState& ts, int turn, int step) {
    const auto& bytes = ts.players.bytes();
    std::string all(bytes.begin(), bytes.end());
    all += std::to_string(ts.rng.seed());
    return {turn, step, std::hash<std::string>{}(all)};
}

// Whether a plan notes whom it is against: with any of the three repairs (DiplomacyRules::plans_note_victim, #2778).
constexpr std::array<std::string_view, 3> kNoteVictim{"fix.ai.secret_attacks", "fix.ai.plan_owner",
                                                      "fix.ai.revenge_plan"};
bool notes_victim(const std::vector<std::string>& options) {
    return std::ranges::any_of(kNoteVictim,
                               [&](std::string_view id) { return std::ranges::find(options, id) != options.end(); });
}
// The steps that write it down, and the one that asks for it.
const std::set<int> kNotingSteps{sim::kStepScreenCallbackAssign, sim::kStepDiplomacyAiPlannerPass,
                                 sim::kStepDiplomacyAiMessages, sim::kStepAiFleetPass};

// The steps in which a switch may make the first difference between two games, beside kNotingSteps; none: nothing is
// known about it.
std::set<int> first_steps_of(const std::string& id) {
    if (id == "fix.ai.revenge_plan") {
        return {sim::kStepDiplomacyAiMessages};
    }
    if (id == "fix.ai.plan_owner") {
        return {sim::kStepAiFleetPass, sim::kStepTurnBattleSearch};
    }
    if (id == "fix.ai.secret_attacks") {
        return {sim::kStepAiFleetPass};
    }
    return {};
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
    int spies = 0;
    words >> spies;
    REQUIRE((spies >= 0 && spies <= 63));  // more would reach into the bits of their mission
    words.clear();
    std::vector<std::string> measured;
    bool with_log = false;
    for (std::string word; words >> word;) {
        INFO("word " << word);
        if (word == "log") {
            with_log = true;
        } else {
            REQUIRE(sim::find_rule_option(sim::rule_option_registry(), word) != nullptr);
            measured.push_back(word);
        }
    }
    if (measured.empty()) {
        // All three: with one of the others on, "off" would note the victim, too.
        measured.assign(kNoteVictim.begin(), kNoteVictim.end());
    }
    if (with_log) {
        log::Config config;
        config.levels = "info,sim=debug";
        config.read_env = false;
        config.file = file + ".log";
        config.max_file_bytes = std::size_t{256} * 1024 * 1024;
        REQUIRE(log::init(config));
    }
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
    // The rules of an arm: the recommended ones, of the measured switches only `with`.
    const auto options_with = [&](const std::vector<std::string>& with) {
        std::vector<std::string> ids = recommended;
        std::erase_if(ids, [&](const std::string& id) { return std::ranges::find(measured, id) != measured.end(); });
        std::ranges::copy(with, std::back_inserter(ids));
        std::ranges::sort(ids);
        return ids;
    };
    std::vector<std::size_t> off_boards;                 // of "off", turn by turn
    std::map<std::string, std::vector<StepMark>> marks;  // of each arm but "dice", step by step
    std::vector<std::pair<std::string, std::vector<std::string>>> arms{{"off", {}}};  // name, switches
    for (const std::string& id : measured) {
        arms.push_back({id, {id}});
    }
    if (measured.size() > 1) {
        arms.push_back({"all", measured});
    }
    arms.push_back({"dice", {}});
    for (const auto& [arm_name, switches] : arms) {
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
        g.session.new_game_rule_options = options_with(switches);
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
            << int{s.galaxy_size} << ' ' << spies << ' ';
        for (std::size_t k = 0; k < switches.size(); ++k) {
            out << (k == 0 ? "" : ",") << switches[k];
        }
        out << (switches.empty() ? "-\n" : "\n");
        OPENMOO2_LOG_INFO("sim", "count: arm {}", arm_name);
        const auto turn_rules = app::play_rules(g.session);
        for (const std::string& id : measured) {
            INFO("switch " << id);
            const bool wanted = std::ranges::find(switches, id) != switches.end();
            REQUIRE((std::ranges::find(turn_rules->options, id) != turn_rules->options.end()) == wanted);
        }
        // The arms before this one, with the steps in which the switches only one of the two has may act.
        struct Other {
            const std::vector<StepMark>* marks;
            std::set<int> may_differ;
            bool known = true, same = true;
        };
        std::map<std::string, Other> others_of;
        for (const auto& [name, with] : arms) {
            if (arm_name == "dice" || !marks.contains(name)) {
                continue;
            }
            Other& other = others_of.emplace(name, Other{&marks.at(name), {}}).first->second;
            if (notes_victim(options_with(with)) != notes_victim(options_with(switches))) {
                other.may_differ = kNotingSteps;
            }
            for (const std::string& id : measured) {
                if ((std::ranges::find(with, id) == with.end()) !=
                    (std::ranges::find(switches, id) == switches.end())) {
                    const std::set<int> steps = first_steps_of(id);
                    other.known = other.known && !steps.empty();
                    other.may_differ.insert(steps.begin(), steps.end());
                }
            }
        }
        std::vector<StepMark>& own = marks[arm_name];
        std::string stopped;
        int changed_in = 0;  // "dice": the first turn whose board differs from that of "off"
        for (int t = 1; t <= turns && stopped.empty(); ++t) {
            arm.turn = t;
            sim::TurnHooks hooks = hooks_for(arm, *turn_rules, humans, spies, *g.session.assets);
            OPENMOO2_LOG_INFO("sim", "count: turn {}", t);
            hooks.after_step = [&, inner = hooks.after_step](TurnState& ts, const sim::StepRun& run) {
                own.push_back(mark_of(ts, t, run.step));
                const std::size_t at = own.size() - 1;
                for (auto& [name, other] : others_of) {
                    if (!other.same || at >= other.marks->size() || own[at] == (*other.marks)[at]) {
                        continue;
                    }
                    other.same = false;
                    if (name == "off") {
                        arm.line("differs", run.step);
                    }
                    INFO("turn " << t << ", step " << run.step << ", against " << name);
                    CHECK((!other.known || other.may_differ.contains(run.step)));
                }
                inner(ts, run);
            };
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
            } else if (arm_name != "dice") {
                INFO("turn " << t << ": other colonies or ships although no step has differed");
                CHECK((!others_of.at("off").same || (turn < off_boards.size() && off_boards[turn] == board)));
            } else if (changed_in == 0 && turn < off_boards.size() && off_boards[turn] != board) {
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
