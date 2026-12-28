// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A script tried without a game, for its author (try_script in script.hpp).
#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "checks.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "script_names.hpp"

namespace openmoo2::campaign {
namespace {

using scripting::Event;
using scripting::Function;
using scripting::Value;

constexpr std::array<std::int64_t, 3> kTurns{1, 20, 100};
constexpr std::size_t kMostTurns = 16;            // tried, with those that the script names
constexpr std::uint64_t kMostWork = 200'000'000;  // instructions of the whole trial, a few seconds at most

struct Turns {
    std::vector<std::int64_t> turns{};
    bool left_out = false;  // the script has more numbers than are tried
};

// The turns to try. For "event.turn == 5" runs in no other turn, the numbers of the script are tried with the one after
// each ("event.turn > 5"): first those on a line that speaks of a turn. Comments and words in quotes do not count.
Turns turns_for(std::string_view script) {
    constexpr std::int64_t kLast = 9999, kTen = 10;
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto name = [&](char c) { return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    const std::string code = lua_code(script);
    Turns out;
    if (code.find(".turn") == std::string::npos) {  // neither "event.turn" nor "game.turn()"
        out.turns.assign(kTurns.begin(), kTurns.end());
        return out;
    }
    std::vector<std::int64_t> first, other;  // on a line with "turn", and elsewhere
    for (std::size_t from = 0; from < code.size();) {
        const std::size_t end = std::min(code.find('\n', from), code.size());
        const std::string_view line = std::string_view{code}.substr(from, end - from);
        std::vector<std::int64_t>& list = line.find("turn") != std::string_view::npos ? first : other;
        for (std::size_t i = 0; i < line.size();) {
            const bool whole = digit(line[i]) && (i == 0 || !name(line[i - 1]));
            std::int64_t n = 0;
            const std::size_t start = i;
            for (; i < line.size() && name(line[i]); ++i) {
                n = digit(line[i]) ? std::min(n * kTen + (line[i] - '0'), kLast + 1) : n;
            }
            if (whole && n >= 1 && n <= kLast) {
                list.push_back(n);
            }
            i += i == start ? std::size_t{1} : std::size_t{0};
        }
        from = end + 1;
    }
    const auto add = [&out](std::int64_t turn) {
        if (std::ranges::find(out.turns, turn) != out.turns.end()) {
            return true;
        }
        const bool room = out.turns.size() < kMostTurns;
        if (room) {
            out.turns.push_back(turn);
        }
        return room;
    };
    add(kTurns[0]);
    // The named turns come before the usual later ones: a trial that ends early has tried them.
    const std::size_t named = kMostTurns - (kTurns.size() - 1);
    for (const std::vector<std::int64_t>* list : {&first, &other}) {
        for (const std::int64_t n : *list) {
            if (out.turns.size() < named || std::ranges::find(out.turns, n) != out.turns.end()) {
                add(n);
            } else {
                out.left_out = true;
            }
        }
        for (const std::int64_t n : *list) {
            if (out.turns.size() < named && n < kLast) {
                add(n + 1);
            }
        }
    }
    for (const std::int64_t turn : kTurns) {
        add(turn);
    }
    return out;
}

// The first line of the script in which the word stands as a text of Lua, 0 = in none.
std::uint32_t line_of(std::string_view script, std::string_view word) {
    for (const char quote : {'"', '\''}) {
        const std::string text = quote + std::string{word} + quote;
        if (const std::size_t at = script.find(text); at != std::string_view::npos) {
            return static_cast<std::uint32_t>(1 + std::ranges::count(script.substr(0, at), '\n'));
        }
    }
    return 0;
}

// A wrong name in an order: the script goes on, for the game only says no.
struct WrongName {
    std::string word{};
    BothWords why{};
};

// Answers without a game: everything small, or everything large. Names that the campaign does not have are noted.
class Trial final : public scripting::CampaignAccess {
public:
    Trial(const Package& package, const Station& station, std::int64_t turn, bool large)
        : names_{package, station}, turn_(turn), large_(large) {}
    mutable std::vector<WrongName> wrong{};
    mutable std::optional<BothWords> no_answer{};  // the last question that ended the script
    mutable bool ends = false;                     // the map was ordered to end, and not as lost

    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        const scripting::Param& result = scripting::info(question).result;
        if (question == Function::turn) {
            return Value{turn_};
        }
        if (question == Function::map) {
            return Value{names_.station.id};
        }
        if (!args.empty()) {
            if (const auto known = condition_of(names_, question, args); !known) {
                no_answer = known.error();
                return Unexpected{known.error().en};
            }
        }
        switch (result.kind) {
            case scripting::Kind::boolean:
                return Value{large_};
            case scripting::Kind::choice:
                return Value{std::string{large_ ? result.choices.back() : result.choices.front()}};
            default:
                return Value{std::int64_t{large_ ? 1000 : 0}};
        }
    }
    std::string refusal(const scripting::Command& command) const override {
        if (command.function == Function::end_map) {
            const auto* outcome = command.args.empty() ? nullptr : std::get_if<std::string>(command.args.data());
            ends = ends || (outcome != nullptr && *outcome != sim::kMissionLost);
        }
        const auto order = order_of(names_, command);
        if (order) {
            return {};
        }
        // The word that is wrong is one of the texts of the call; the sentence names it.
        std::string word;
        for (const Value& arg : command.args) {
            const auto* text = std::get_if<std::string>(&arg);
            if (word.empty() && text != nullptr && order.error().en.find(" " + *text) != std::string::npos) {
                word = *text;
            }
        }
        wrong.push_back({word, order.error()});
        return order.error().en;
    }
    std::string apply(const scripting::Command& /*command*/) override { return {}; }

private:
    ScriptNames names_;
    std::int64_t turn_;
    bool large_;
};

// The moments as a script would hear of them. A battle is told without what the campaign has no name for (a star that
// is no place, monsters, an empire the author did not name), and each goal can be the one reached.
std::vector<scripting::EventInfo> moments(Event event, const Map& map) {
    scripting::EventInfo full{.event = event, .turn = 1, .round = 1};
    if (!map.places.empty()) {
        full.place = map.places.front().id;
    }
    for (const Empire& e : map.empires) {
        std::string& side = e.human ? full.attacker : full.defender;
        side = is_id(e.id) ? e.id : std::string{};
    }
    std::vector<scripting::EventInfo> out{full};
    if (event == Event::battle_start || event == Event::battle_round) {
        scripting::EventInfo bare = full, open_space = full, monsters = full;
        bare.place.clear();
        bare.attacker.clear();
        bare.defender.clear();
        open_space.place.clear();
        monsters.defender.clear();
        out.insert(out.end(), {bare, open_space, monsters});
    } else if (event == Event::goal_reached) {
        out.clear();
        for (const Goal& g : map.goals) {
            full.goal = g.id;
            out.push_back(full);
        }
    }
    return out;
}

// The trials of every function on every map, and what is told of them.
class Trials {
public:
    Trials(const Package& package, const std::string& text, ScriptReport& out)
        : package_(package), text_(text), out_(out), work_(out.instructions) {
        out_.turns_left_out = turns_.left_out;
    }

    void add(Event event, const Station& station) {
        std::vector<scripting::EventInfo> list = moments(event, station.map);
        if (!list.empty()) {
            jobs_.push_back({.event = event, .station = &station, .moments = std::move(list)});
        }
    }

    // One call of each function on each map in turn, so that a trial that ends early has seen all of them alike.
    void run() {
        for (bool more = true; more && !out_.cut_short;) {
            more = false;
            for (Job& job : jobs_) {
                const std::size_t each = job.moments.size() * 2;  // small and large answers
                if (job.next >= turns_.turns.size() * each) {
                    continue;
                }
                if (work_ > kMostWork || !room_for(out_.problems, false)) {
                    out_.cut_short = true;  // what was found until here is told all the same
                    break;
                }
                const std::int64_t turn = turns_.turns[job.next / each];
                scripting::EventInfo moment = job.moments[(job.next % each) / 2];
                const bool large = job.next % 2 != 0;
                ++job.next;
                more = true;
                constexpr std::int64_t kMostRounds = 30;
                moment.turn = turn;
                moment.round = job.event == Event::battle_round ? std::min(turn, kMostRounds) : 1;
                if (const std::string fault = once(moment, *job.station, large); !fault.empty()) {
                    ++job.faults[fault];
                    job.first_turn.try_emplace(fault, turn);
                }
            }
        }
        for (const Job& job : jobs_) {
            tell_faults(job);
        }
    }

    // A map that only a script can end, on which the trial never saw it do so while it did on another: its "end_map"
    // hangs on the map. A trial proves nothing, so the sentence says what was seen.
    void tell_endless() {
        if (ended_.empty() || out_.cut_short) {
            return;
        }
        for (const Station& s : package_.campaign.stations) {
            const bool only_script = s.kind == StationKind::map && !s.map.usual_victory_wins &&
                                     std::ranges::none_of(s.map.goals, &Goal::required) && !ends_by_itself(s.map);
            if (only_script && !ended_.contains(s.id)) {
                tell({.warning = true,
                      .file = std::string{kScriptFile},
                      .station = s.id,
                      .text = std::format("the map {} has no required goal, and in the trial the script never ended it",
                                          s.id),
                      .text_de = std::format("die Karte {} hat kein Ziel, das sein muss, und beim Ausprobieren hat das "
                                             "Skript sie nie beendet",
                                             s.id)});
            }
        }
    }

private:
    struct Job {
        Event event{};
        const Station* station = nullptr;
        std::vector<scripting::EventInfo> moments{};
        std::size_t next = 0;
        // A fault that comes with every answer is a mistake; one that needs certain answers may never happen.
        std::map<std::string, std::size_t> faults{};
        std::map<std::string, std::int64_t> first_turn{};
    };

    static bool ends_by_itself(const Map& m) {
        const auto ends = [](const std::vector<Effect>& list) {
            return std::ranges::any_of(list, [](const Effect& e) {
                return e.kind == sim::CampaignOrderKind::end_map && e.text != sim::kMissionLost;
            });
        };
        return ends(m.at_start) || std::ranges::any_of(m.goals, [&](const Goal& g) { return ends(g.then); }) ||
               std::ranges::any_of(m.triggers, [&](const Trigger& t) { return ends(t.then); });
    }

    void tell_faults(const Job& job) {
        for (const auto& [message, times] : job.faults) {
            Problem problem = script_problem(message, times < job.next);
            problem.station = job.station->id;
            if (problem.warning) {
                const std::int64_t turn = job.first_turn.at(message);
                problem.text_de = std::format("{} (bei {} in Spielzug {}, ohne Spiel ausprobiert)", problem.text,
                                              to_string(job.event), turn);
                problem.text += std::format(" (at {} in turn {}, tried without a game)", to_string(job.event), turn);
            }
            tell(std::move(problem));
        }
    }

    // One event; the message of a fault that has nothing to do with a wrong name.
    std::string once(const scripting::EventInfo& moment, const Station& station, bool large) {
        const Trial trial(package_, station, moment.turn, large);
        scripting::ApiSession session(trial);
        const scripting::EngineResult result = engine_->run(text_, moment, session, scripting::Limits{});
        ++out_.trials;
        if (trial.ends) {
            ended_.insert(station.id);
        }
        // The engine counts a large piece of work whole; the game counts the limit of a call, and so does this.
        const std::uint64_t used = std::min(result.instructions, scripting::Limits{}.instructions);
        work_ += used;
        out_.instructions = std::max(out_.instructions, used);
        for (const WrongName& wrong : trial.wrong) {
            tell({.file = std::string{kScriptFile},
                  .line = line_of(text_, wrong.word),
                  .station = station.id,
                  .text = wrong.why.en,
                  .text_de = wrong.why.de});
        }
        if (result.fault != scripting::Fault::none && trial.no_answer) {
            Problem problem = script_problem(result.message);
            problem.station = station.id;
            problem.text = trial.no_answer->en;
            problem.text_de = trial.no_answer->de;
            tell(std::move(problem));
            return {};
        }
        return result.fault == scripting::Fault::none ? std::string{} : result.message;
    }
    // Each problem once.
    void tell(Problem problem) {
        if (std::ranges::none_of(out_.problems,
                                 [&](const Problem& p) { return p.line == problem.line && p.text == problem.text; })) {
            out_.problems.push_back(std::move(problem));
        }
    }

    const Package& package_;
    const std::string& text_;
    ScriptReport& out_;
    std::uint64_t work_;
    Turns turns_ = turns_for(text_);
    std::vector<Job> jobs_{};
    std::set<std::string> ended_{};  // the maps that the script has ended
    std::unique_ptr<scripting::ScriptEngine> engine_ = scripting::make_lua_engine();
};

}  // namespace

Problem script_problem(std::string_view message, bool warning) {
    Problem out{.warning = warning, .file = std::string{kScriptFile}};
    // "main.lua:3: words" of Lua, "line 3: words" of the check of the characters.
    for (const std::string_view head : {std::string_view{"main.lua:"}, std::string_view{"line "}}) {
        if (!message.starts_with(head)) {
            continue;
        }
        const std::string_view rest = message.substr(head.size());
        std::uint32_t line = 0;
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), line);
        const auto used = static_cast<std::size_t>(end - rest.data());
        if (error == std::errc{} && rest.substr(used).starts_with(": ")) {
            out.line = line;
            message = rest.substr(used + 2);
            break;
        }
    }
    out.text = message;
    out.text_de = message;  // the words of Lua: there is no German for them, but the line gets its German name
    return out;
}

ScriptReport try_script(const Package& package) {
    ScriptReport out;
    const std::string* text = script_of(package);
    if (text == nullptr) {
        return out;
    }
    const auto machine = [&out](const std::exception& fault) {
        out.problems.push_back({.file = std::string{kScriptFile},
                                .text = std::format("this PC cannot run it: {}", fault.what()),
                                .text_de = std::format("dieser PC kann es nicht ausführen: {}", fault.what())});
    };
    try {
        const scripting::EngineResult first = scripting::make_lua_engine()->load(*text, scripting::Limits{});
        if (first.fault != scripting::Fault::none) {
            out.problems.push_back(script_problem(first.message));
            return out;
        }
        out.instructions = std::min(first.instructions, scripting::Limits{}.instructions);
        Trials trials(package, *text, out);
        for (std::size_t e = 0; e < scripting::kEventCount; ++e) {
            const auto event = static_cast<Event>(e);
            if (((first.events >> e) & 1U) == 0) {
                continue;
            }
            out.events.emplace_back(to_string(event));
            for (const Station& station : package.campaign.stations) {
                if (station.kind == StationKind::map) {
                    trials.add(event, station);
                }
            }
        }
        trials.run();
        trials.tell_endless();
    } catch (const scripting::MachineFault& fault) {
        machine(fault);
    } catch (const std::bad_alloc& fault) {
        machine(fault);
    }
    return out;
}

}  // namespace openmoo2::campaign
