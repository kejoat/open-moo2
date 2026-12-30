// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden measurement of the difficulty (#2069, docs/tools/balance.md): plays whole games by itself, the same game under
// several sets of rules, and writes how strong the computer empires get and what they do to a person. Owner's PC only,
// started by original/tools/balance.py:
//   MOO2_LBX_DIR=<data folder> OPENMOO2_BALANCE="JOBS OUT" openmoo2_tests "[.balance]"
// JOBS has one game a line: ID EMPIRES SIZE LEVEL SEED TURNS FLAGS ARM [ARM ...]
//   FLAGS  "-" or a list with commas: tactical, person (seat 0 is a person), plain (the person gets no bonus of a
//          computer empire), classic (the game is one of Classic), idle (no person, but the turn in the turn that a
//          person's plan needs, without a step: the game must stay the same to the last number, or that turn leaves
//          something behind), and options every arm has (opt.galaxy...)
//   ARM    NAME=none|rec[,+ID][,-ID][,dice][,spies]: the original's rules or the recommended ones of the Remake, with
//   switches
//          more or less; dice draws a few random numbers more, which tells how much chance alone changes; with
//          spies the person has eight of them sabotage every empire he knows, turn after turn, and so gives reasons for
//          anger (#2583). Only there the scene before a secret attack draws its random numbers as in the game: without
//          it the games of the batches stay comparable with each other.
// The person's plan is the same in every arm: colonies, research and fleets as the planners of the original order them,
// yes to every offer, no to every demand, attacks on whom he is at war with.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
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

constexpr int kPerson = 100, kPlanner = 3;  // the control byte of a human and of a computer player
constexpr int kLookEvery = 25;              // turns between two looks at the empires
constexpr int kDiceFrom = 2, kDiceTo = 12;  // the turns in which "dice" draws one number more

// The offers an empire makes by itself, which the person accepts; everything else is a demand.
constexpr std::array<int, 7> kOffers{0x53, 0x54, 0x55, 0x61, 0x62, 0x63, 0x64};

// One set of rules a game is played with.
struct ArmRules {
    std::string name;
    std::vector<std::string> options{};
    bool dice = false, spies = false;
};

// One line of the list.
struct Job {
    std::string id;
    int empires = 0, size = 0, level = 0, turns = 0;
    std::uint32_t seed = 0;
    bool tactical = false, person = false, plain = false, classic = false, idle = false;
    std::vector<ArmRules> arms{};
};

// What happened in one game under one set of rules.
struct Arm {
    int turn = 0;
    int first_attack = 0;      // turn in which an empire first attacked the person
    int attacks = 0;           // battles an empire began against him
    int taken = 0, razed = 0;  // colonies he lost to an empire, and those that are gone
    int battles = 0;           // of empires among each other, the person's too
    int changed_hands = 0;     // colonies of all empires that got another owner
    std::vector<int> owners{};
    // Each empire's money since the start: what a turn booked, what finished projects paid back, and the industry of
    // the colonies that were on trade goods when a turn booked.
    std::vector<std::int64_t> purse{}, booked{}, paid_back{}, trading{};
};

bool alive(const TurnState& ts, int p) {
    return ts.players.u8(p, dip::kElim) == 0;
}

std::vector<std::string> split(const std::string& text, char at) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string part; std::getline(in, part, at);) {
        out.push_back(part);
    }
    return out;
}

// NAME=none|rec[,+ID][,-ID][,dice][,spies] with the options every arm has.
ArmRules read_arm(const std::string& text, const std::vector<std::string>& every_arm) {
    const std::size_t is = text.find('=');
    INFO("arm " << text);
    REQUIRE(is != std::string::npos);
    ArmRules arm{.name = text.substr(0, is)};
    const std::vector<std::string> parts = split(text.substr(is + 1), ',');
    REQUIRE((!parts.empty() && (parts[0] == "none" || parts[0] == "rec")));
    if (parts[0] == "rec") {
        arm.options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                          sim::default_preset(sim::RuleMode::remake));
    }
    std::ranges::copy(every_arm, std::back_inserter(arm.options));
    for (std::size_t i = 1; i < parts.size(); ++i) {
        if (parts[i] == "dice") {
            arm.dice = true;
            continue;
        }
        if (parts[i] == "spies") {
            arm.spies = true;
            continue;
        }
        const std::string id = parts[i].substr(1);
        INFO("switch " << id);
        REQUIRE(sim::find_rule_option(sim::rule_option_registry(), id) != nullptr);
        std::erase(arm.options, id);
        if (parts[i][0] == '+') {
            arm.options.push_back(id);
        }
    }
    std::ranges::sort(arm.options);
    return arm;
}

Job read_job(const std::string& line) {
    Job job;
    std::string flags;
    std::istringstream words(line);
    INFO("job " << line);
    REQUIRE(words >> job.id >> job.empires >> job.size >> job.level >> job.seed >> job.turns >> flags);
    std::vector<std::string> every_arm;
    for (const std::string& flag : split(flags, ',')) {
        job.tactical = job.tactical || flag == "tactical";
        job.person = job.person || flag == "person";
        job.plain = job.plain || flag == "plain";
        job.classic = job.classic || flag == "classic";
        job.idle = job.idle || flag == "idle";
        if (flag.starts_with("opt.") || flag.starts_with("fix.")) {
            REQUIRE(sim::find_rule_option(sim::rule_option_registry(), flag) != nullptr);
            every_arm.push_back(flag);
        }
    }
    for (std::string arm; words >> arm;) {
        job.arms.push_back(read_arm(arm, every_arm));
    }
    REQUIRE_FALSE(job.arms.empty());
    return job;
}

// Runs only the steps of `wanted` on `ts` and puts back what a turn leaves behind besides the tables.
template <class Wanted>
void run_steps(TurnState& ts, const sim::TurnRules& rules, const Wanted& wanted) {
    sim::TurnHooks hooks;
    for (int step = 1; step <= sim::kTurnStepCount; ++step) {
        if (!wanted(step)) {
            hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
        }
    }
    const auto date = ts.stardate;
    const auto jobs = ts.job_memory;
    // The turn around this one has set these two for itself, and the end of this one clears them.
    const auto jobs_of_turn = ts.economy_shell.job_memory;
    const bool pays_back = ts.economy_shell.completion_pays_back;
    const std::size_t effects = ts.effects.size(), notes = ts.notes.size();
    (void)sim::run_turn(ts, rules, hooks);
    ts.stardate = date;
    ts.job_memory = jobs;
    ts.economy_shell.job_memory = jobs_of_turn;
    ts.economy_shell.completion_pays_back = pays_back;
    ts.effects.resize(effects);
    ts.notes.resize(notes);
}

// A turn in the turn without any step, with the control bytes a person's plan sets: nothing may change.
void idle_turn(TurnState& ts, const sim::TurnRules& plan) {
    std::vector<int> control;
    for (int p = 0; p < ts.num_players; ++p) {
        control.push_back(ts.players.u8(p, dip::kCtl));
        ts.players.w8(p, dip::kCtl, p == 0 ? kPlanner : kPerson);
    }
    run_steps(ts, plan, [](int) { return false; });
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w8(p, dip::kCtl, control[static_cast<std::size_t>(p)]);
    }
    ts.rng.set_log(&ts.draws);  // of the turn that waits
}

// Eight spies of the person sabotage every empire he knows (the arm's word "spies").
void person_spies(TurnState& ts) {
    constexpr int kSpyByte = 0xE57, kSabotage = 0x40, kSpies = 8;
    for (int a = 1; alive(ts, 0) && a < ts.num_players; ++a) {
        if (alive(ts, a) && ts.players.u8_of(0, dip::kContact, a) == 1) {
            ts.players.w8_of(0, kSpyByte, a, kSabotage | kSpies);
        }
    }
}

// The person's orders before a turn ends (see the head of the file). The planners take the other empires for people and
// leave them alone.
void person_plays(TurnState& ts, const sim::TurnRules& rules, const sim::TurnRules& plan) {
    if (!alive(ts, 0)) {
        return;
    }
    for (int a = 1; a < ts.num_players; ++a) {
        const int message = ts.players.u8_of(a, dip::kEvPool, 0);
        if (message == 0 || !alive(ts, a)) {
            continue;
        }
        sim::Command c;
        c.player = sim::PlayerId{0};
        if (sim::is_proposal_message(message)) {
            const bool yes = std::ranges::find(kOffers, message) != kOffers.end();
            c.order = sim::AnswerEmpire{static_cast<std::uint8_t>(a), yes, 0};
        } else {
            c.order = sim::ReadReport{sim::ReadReport::Kind::message, static_cast<std::uint8_t>(a), std::uint8_t{3}};
        }
        (void)sim::apply_command(ts, rules, c);
        ts.players.w8_of(a, dip::kEvPool, 0, 0);
    }
    std::vector<int> control;
    for (int p = 0; p < ts.num_players; ++p) {
        control.push_back(ts.players.u8(p, dip::kCtl));
        ts.players.w8(p, dip::kCtl, p == 0 ? kPlanner : kPerson);
    }
    run_steps(ts, plan, [](int step) {
        return step == sim::kStepAiComputeData || (step >= sim::kStepAiEmpireNeeds && step <= sim::kStepAiResearchPass);
    });
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w8(p, dip::kCtl, control[static_cast<std::size_t>(p)]);
    }
    ts.rng.set_log(&ts.draws);  // of the turn that waits
}

// Counts the colonies that changed hands since the turn before.
void count_lost_colonies(Arm& arm, const TurnState& ts) {
    std::vector<int> owners;
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i16(c, 2) >= 0 ? ts.colonies.i8(c, 0) : -1;
        const auto at = static_cast<std::size_t>(c);
        const int before = at < arm.owners.size() ? arm.owners[at] : -1;
        owners.push_back(owner);
        if (before < 0 || before == owner || before >= ts.num_players) {
            continue;
        }
        const bool other = owner >= 0 && owner < ts.num_players;
        arm.changed_hands += other ? 1 : 0;
        arm.taken += other && before == 0 ? 1 : 0;
        arm.razed += !other && before == 0 ? 1 : 0;
    }
    arm.owners = std::move(owners);
}

// One line for each empire. The strength of the fleets is always worked out by the original's rules, so that a switch
// that changes the computer players' own idea of it does not change the measure.
void look_at_empires(const Arm& arm, const TurnState& ts, const sim::TurnRules& plain, const std::string& head,
                     std::ostream& out) {
    constexpr int kPeople = 0xA6, kFood = 0xA8, kIndustry = 0xAA, kResearch = 0xAC, kGross = 0xAE, kNet = 0xB2;
    constexpr int kTechnologies = 0x117, kKnownCost = 0x224, kPower = 0x5EC, kTreasury = 0x32;
    TurnState rated = ts;
    run_steps(rated, plain, [](int step) { return step == sim::kStepAiComputeData; });
    for (int p = 0; p < ts.num_players; ++p) {
        const sim::RecordTable& t = ts.players;
        int colonies = 0, outposts = 0, known = 0, warships = 0, hulls = 0, wars = 0, foes = 0;
        std::int64_t power = 0;
        for (int c = 0; c < ts.num_colonies; ++c) {
            const bool own = ts.colonies.i8(c, 0) == p && ts.colonies.i16(c, 2) >= 0;
            colonies += own && ts.colonies.u8(c, 6) == 0 ? 1 : 0;
            outposts += own && ts.colonies.u8(c, 6) != 0 ? 1 : 0;
        }
        for (int s = 0; s < ts.num_ships; ++s) {
            if (ts.ships.i8(s, 0x63) == p && ts.ships.u8(s, 0x64) < 5 && ts.ships.u8(s, 0x11) == 0) {
                ++warships;
                hulls += 1 << std::min<int>(ts.ships.u8(s, 0x10), 8);
            }
        }
        for (int k = 0; k < sim::kResearchApps; ++k) {
            known += t.u8(p, kTechnologies + k) == 3 ? 1 : 0;
        }
        for (int q = 0; q < ts.num_players; ++q) {
            if (q != p && alive(ts, q)) {
                ++foes;
                wars += t.u8_of(p, dip::kTreaty, q) >= 4 ? 1 : 0;
                power += rated.players.u32_of(p, kPower, q);
            }
        }
        out << head << ' ' << p << ' ' << (alive(ts, p) ? 1 : 0) << ' ' << t.i16(p, kPeople) << ' ' << colonies << ' '
            << outposts << ' ' << t.u16(p, kFood) << ' ' << t.u16(p, kIndustry) << ' ' << t.u16(p, kResearch) << ' '
            << t.u16(p, kGross) << ' ' << t.i16(p, kNet) << ' ' << known << ' ' << t.u32(p, kKnownCost) << ' '
            << warships << ' ' << hulls << ' ' << (foes > 0 ? power / foes : 0) << ' '
            << static_cast<std::int32_t>(t.u32(p, kTreasury)) << ' ' << wars;
        const auto at = static_cast<std::size_t>(p);
        out << ' ' << arm.booked[at] << ' ' << arm.paid_back[at] << ' ' << arm.trading[at] << '\n';
    }
}

// Before (`after` false) and after the two steps that move money by themselves: the colony step and the booking.
void look_at_money(Arm& arm, const TurnState& ts, int step, bool after) {
    if (step != sim::kStepTurnColonyStep && step != sim::kStepTurnPlayerEconomyStep) {
        return;
    }
    constexpr int kTreasury = 0x32, kIndustry = 0xE9, kQueue = 0x115, kTradeGoods = 0xFFFE;
    const auto n = static_cast<std::size_t>(ts.num_players);
    for (auto* list : {&arm.purse, &arm.booked, &arm.paid_back, &arm.trading}) {
        list->resize(n, 0);
    }
    for (std::size_t p = 0; p < n; ++p) {
        const std::int64_t now = static_cast<std::int32_t>(ts.players.u32(static_cast<int>(p), kTreasury));
        if (after) {
            (step == sim::kStepTurnColonyStep ? arm.paid_back : arm.booked)[p] += now - arm.purse[p];
        }
        arm.purse[p] = now;
    }
    for (int c = 0; !after && step == sim::kStepTurnPlayerEconomyStep && c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i8(c, 0);
        if (owner >= 0 && owner < ts.num_players && ts.colonies.i16(c, 2) >= 0 &&
            ts.colonies.u16(c, kQueue) == kTradeGoods) {
            arm.trading[static_cast<std::size_t>(owner)] += ts.colonies.u16(c, kIndustry);
        }
    }
}

// Whom a person attacks at a star: monsters and empires he is at war with, first the ships, then a colony.
std::pair<int, int> target_of_person(const TurnState& ts, const sim::EconomyState& tables, int star, int human) {
    const auto foe = [&](int q) { return q >= ts.num_players || tables.players.u8_of(human, dip::kTreaty, q) >= 4; };
    for (int s = 0; s < ts.num_ships; ++s) {
        const int q = tables.ships.i8(s, 0x63);
        if (q >= 0 && q != human && tables.ships.u8(s, 0x64) == 0 && tables.ships.u16(s, 0x65) == star && foe(q)) {
            return {q, -1};
        }
    }
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int q = tables.colonies.i8(c, 0), planet = tables.colonies.i16(c, 2);
        if (q >= 0 && q != human && q < ts.num_players && planet >= 0 && tables.planets.u8(planet, 2) == star &&
            foe(q)) {
            return {-1, c};
        }
    }
    return {-1, -1};
}

// The hooks of a whole turn: the person's part, the additional random numbers and the counts.
sim::TurnHooks hooks_for(const Job& job, const ArmRules& set, Arm& arm, const sim::TurnRules& rules,
                         const sim::TurnRules& plain, std::ostream& out, ui::Assets& assets) {
    sim::TurnHooks h;
    const auto with_bonus = [&job](int step) {  // the economy steps count the person as a computer player
        return job.person && !job.plain &&
               (step == sim::kStepTurnColonyStep || step == sim::kStepEconColonyPass ||
                step == sim::kStepTurnPlayerEconomyStep || step == sim::kStepEconColonyPassSecond);
    };
    h.before_step = [&job, &set, &arm, &rules, &plain, with_bonus](TurnState& ts, int step) {
        if (step == sim::kStepScreenCallbackAssign) {
            if (job.person) {
                person_plays(ts, rules, plain);
                if (set.spies) {
                    person_spies(ts);
                }
            } else if (arm.turn == 1) {
                ts.players.w8(0, dip::kCtl, kPlanner);
            }
            if (job.idle && !job.person) {
                idle_turn(ts, plain);
            }
        }
        if (set.dice && step == sim::kStepAiComputeData && arm.turn >= kDiceFrom && arm.turn <= kDiceTo) {
            (void)ts.rng.rnd(100);
        }
        if (with_bonus(step)) {
            ts.players.w8(0, dip::kCtl, kPlanner);
        }
        look_at_money(arm, ts, step, false);
    };
    h.after_step = [&job, &set, &arm, &plain, &out, with_bonus](TurnState& ts, const sim::StepRun& run) {
        look_at_money(arm, ts, run.step, true);
        if (with_bonus(run.step)) {
            ts.players.w8(0, dip::kCtl, kPerson);
        }
        if (run.step == sim::kStepHistoryRecord) {
            count_lost_colonies(arm, ts);
            if (arm.turn % kLookEvery == 0) {
                const std::string head = job.id + ' ' + set.name + ' ' + std::to_string(arm.turn);
                look_at_empires(arm, ts, plain, "at " + head, out);
                out << "so-far " << head << ' ' << arm.first_attack << ' ' << arm.attacks << ' ' << arm.taken << ' '
                    << arm.razed << ' ' << arm.battles << ' ' << arm.changed_hands << '\n';
            }
        }
    };
    h.battle_begins = [&job, &arm](const TurnState& ts, const sim::BattleFight& fight) {
        if (fight.attacker >= ts.num_players || fight.defender >= ts.num_players) {
            return;
        }
        ++arm.battles;
        if (job.person && fight.defender == 0) {
            ++arm.attacks;
            arm.first_attack = arm.first_attack == 0 ? arm.turn : arm.first_attack;
        }
    };
    if (set.spies) {  // the scene before a secret attack draws one of its wordings, as in the game
        h.battle_speech = [&assets](TurnState&, sim::EconomyState&, int, int, int message) {
            return int{ui::audience_wordings(assets, static_cast<std::size_t>(message))};
        };
    }
    if (job.person) {
        h.battle_target = [](TurnState& ts, sim::EconomyState& tables, int star, int human) {
            return target_of_person(ts, tables, star, human);
        };
        h.colony_choice = [](TurnState&, sim::EconomyState&, const sim::ColonyChoice& c) {
            return c.troops > 0 ? 3 : c.stage == 1 && c.bombs > 0 ? 2 : -1;
        };
        h.council_vote = [](const sim::CouncilState&, const sim::CouncilRules&) { return sim::kCouncilNobody; };
    }
    return h;
}

// Plays one game with one set of rules to its last turn; false when it does not get there. It goes on also when a
// person's game would be over: the numbers of a turn are then of all games, not only of those that last long.
bool play(const Job& job, const ArmRules& set, const std::string& data,
          const std::shared_ptr<const content::GameRules>& tables, const fs::path& folder, std::ostream& out) {
    Game g;
    g.options.data_dir = data;
    g.options.seed = job.seed;
    g.options.empires = job.empires > sim::kMaxPlayersChoice ? job.empires : 0;
    g.session.rules = tables;
    const save::SidecarMode mode = job.classic ? save::SidecarMode::classic : save::SidecarMode::modern;
    g.session.game_mode = mode;
    g.session.program_mode = mode;
    g.session.save_dir = folder;
    g.session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(g.session);
    g.session.new_game_rule_options = set.options;
    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(job.empires);
    s.galaxy_size = static_cast<std::uint8_t>(job.size);
    s.galaxy_age = static_cast<std::uint8_t>(job.seed % 3);
    s.difficulty = static_cast<std::uint8_t>(job.level);
    s.tactical_combat = job.tactical;
    const app::NewGameChoices chosen{static_cast<std::uint8_t>(job.seed % 13), "RULER", 0, {}, {}};
    const auto map = app::start_new_game(g.options, g.session, s, chosen);
    const std::string head = job.id + ' ' + set.name;
    if (!map) {
        out << "nogame " << head << ' ' << map.error() << '\n';
        INFO(map.error());
        CHECK(map);
        return false;
    }
    // The switches this program really plays with: balance.py keeps them with the numbers.
    out << "rules " << head << ' ';
    for (const std::string_view id : app::active_rule_options(g.session)) {
        out << id << ',';
    }
    out << '\n';
    const auto rules = app::play_rules(g.session);
    const auto plain = app::rules_of_file(g.session, {}, app::active_rule_changes(g.session), !job.classic);
    Arm arm;
    std::string why = "turns", reason = "-";
    int over = 0;  // the turn in which a person's game would have ended
    const auto start = std::chrono::steady_clock::now();
    for (int t = 1; t <= job.turns; ++t) {
        arm.turn = t;
        const std::string error =
            app::end_turn(g.session, hooks_for(job, set, arm, *rules, *plain, out, *g.session.assets));
        if (!error.empty()) {
            why = "error " + error;
            break;
        }
        g.session.pending_reports.clear();
        g.session.pending_news.clear();
        g.session.pending_effects.clear();
        g.session.pending_invaders.reset();
        if (job.person && over == 0 && g.session.game_end) {
            over = t;
            reason = g.session.game_end->reason;
        }
        g.session.game_end.reset();
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    out << "end " << head << ' ' << arm.turn << ' ' << arm.first_attack << ' ' << arm.attacks << ' ' << arm.taken << ' '
        << arm.razed << ' ' << arm.battles << ' ' << arm.changed_hands << ' ' << static_cast<int>(seconds * 1000) << ' '
        << over << ' ' << why << " | " << reason << '\n';
    out.flush();
    INFO(why);
    CHECK(why == "turns");
    return why == "turns";
}

}  // namespace

TEST_CASE("balance: whole games under several sets of rules (#2069)", "[.balance]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string what = content::environment_variable("OPENMOO2_BALANCE");
    if (data.empty() || what.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BALANCE is not set");
    }
    std::string list, file;
    std::istringstream words(what);
    REQUIRE(words >> list >> file);
    std::ifstream in(content::from_utf8(list));
    REQUIRE(in);
    std::ofstream out(content::from_utf8(file), std::ios::app);
    REQUIRE(out);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto tables = std::make_shared<const content::GameRules>(std::move(*loaded));
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const Job job = read_job(line);
        INFO("job " << job.id);
        const fs::path folder = test::unique_root("openmoo2-balance-" + job.id);
        fs::create_directories(folder);
        bool whole = true;
        for (const ArmRules& set : job.arms) {
            INFO("arm " << set.name);
            whole = play(job, set, data, tables, folder, out) && whole;
        }
        out << (whole ? "done " : "broken ") << job.id << '\n';  // only a whole game counts
        out.flush();
        fs::remove_all(folder);
    }
}
