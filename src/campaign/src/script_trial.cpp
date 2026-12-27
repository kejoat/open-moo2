// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A script tried without a game, for its author (try_script in script.hpp).
#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <map>
#include <optional>
#include <utility>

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
constexpr std::uint64_t kMostWork = 200'000'000;  // instructions of the whole trial, a few seconds at most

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

// The moment as a script would hear of it.
scripting::EventInfo moment(Event event, std::int64_t turn, const Map& map) {
    scripting::EventInfo out{.event = event, .turn = turn, .round = 1};
    if (!map.places.empty()) {
        out.place = map.places.front().id;
    }
    for (const Empire& e : map.empires) {
        std::string& side = e.human ? out.attacker : out.defender;
        side = is_id(e.id) ? e.id : std::string{};
    }
    if (!map.goals.empty()) {
        out.goal = map.goals.front().id;
    }
    return out;
}

// The trials of one function on one map, and what is told of them.
class Trials {
public:
    Trials(const Package& package, const std::string& text, ScriptReport& out)
        : package_(package), text_(text), out_(out), work_(out.instructions) {}

    // False when the trial has taken enough.
    bool run(Event event, const Station& station) {
        // A fault that comes with every answer is a mistake; one that needs certain answers may never happen.
        std::map<std::string, std::size_t> faults;
        std::map<std::string, std::int64_t> first_turn;
        std::size_t trials = 0;
        for (const std::int64_t turn : kTurns) {
            for (const bool large : {false, true}) {
                if (work_ > kMostWork || !room_for(out_.problems, false)) {
                    out_.cut_short = true;  // what was found until here is told all the same
                    continue;
                }
                ++trials;
                if (const std::string fault = once(event, station, turn, large); !fault.empty()) {
                    ++faults[fault];
                    first_turn.try_emplace(fault, turn);
                }
            }
        }
        for (const auto& [message, times] : faults) {
            Problem problem = script_problem(message, times < trials);
            problem.station = station.id;
            if (problem.warning) {
                problem.text_de = std::format("{} (bei {} in Spielzug {}, ohne Spiel ausprobiert)", problem.text,
                                              to_string(event), first_turn[message]);
                problem.text +=
                    std::format(" (at {} in turn {}, tried without a game)", to_string(event), first_turn[message]);
            }
            tell(std::move(problem));
        }
        return !out_.cut_short;
    }

private:
    // One event; the message of a fault that has nothing to do with a wrong name.
    std::string once(Event event, const Station& station, std::int64_t turn, bool large) {
        const Trial trial(package_, station, turn, large);
        scripting::ApiSession session(trial);
        const scripting::EngineResult result =
            engine_->run(text_, moment(event, turn, station.map), session, scripting::Limits{});
        ++out_.trials;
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
                if (station.kind == StationKind::map && (event != Event::goal_reached || !station.map.goals.empty()) &&
                    !trials.run(event, station)) {
                    return out;
                }
            }
        }
    } catch (const scripting::MachineFault& fault) {
        machine(fault);
    } catch (const std::bad_alloc& fault) {
        machine(fault);
    }
    return out;
}

}  // namespace openmoo2::campaign
