// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A mod's script tried without a game, for its author (try_script in script.hpp).
#include <algorithm>
#include <cstdint>
#include <exception>
#include <format>
#include <map>
#include <string>
#include <utility>

#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "script_names.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Event;
using scripting::Function;
using scripting::Value;

constexpr int kEmpires = 4;                       // of the made-up game; a person plays the first one
constexpr std::int64_t kTurns = 100;              // each is tried with small and with large answers
constexpr std::uint64_t kMostWork = 100'000'000;  // instructions of the whole trial, a second or two

// Answers without a game: everything small, or everything large. Names that the mod does not have are noted.
class Trial final : public scripting::GameAccess {
public:
    Trial(const Mod& mod, std::int64_t turn, bool large)
        : mod_(mod), turn_(turn), large_(large), dice_(static_cast<std::uint64_t>(2 * turn) + (large ? 1U : 0U)) {}
    mutable std::vector<std::string> wrong{};  // orders with a wrong name: the script goes on, the game only says no
    mutable std::string no_answer{};           // the last question that ended the script

    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        if (question == Function::turn) {
            return Value{turn_};
        }
        if (question == Function::empires) {
            return Value{std::int64_t{kEmpires}};
        }
        if (question == Function::person) {
            const auto empire = empire_of(words(), args[0]);
            if (!empire) {
                no_answer = empire.error();
                return Unexpected{no_answer};
            }
            return Value{*empire == 0};
        }
        if (question == Function::random) {
            const std::int64_t from = std::get<std::int64_t>(args[0]), to = std::get<std::int64_t>(args[1]);
            if (from > to) {
                no_answer = std::format("game.random: there is no number from {} to {}", from, to);
                return Unexpected{no_answer};
            }
            return Value{throw_dice(dice_, from, to)};
        }
        if (const auto known = condition_of(words(), question, args); !known) {
            no_answer = known.error();
            return Unexpected{no_answer};
        }
        const scripting::Param& result = scripting::info(question).result;
        if (result.kind == scripting::Kind::boolean) {
            return Value{large_};
        }
        if (result.kind == scripting::Kind::choice) {
            return Value{std::string{large_ ? result.choices.back() : result.choices.front()}};
        }
        constexpr std::int64_t kLarge = 1000;
        return Value{large_ ? kLarge : std::int64_t{0}};
    }
    std::string refusal(const scripting::Command& command) const override {
        if (command.function == Function::show) {
            const auto empire = empire_of(words(), command.args[0]);
            const auto name = shown_name(mod_, command.args[1]);
            if (!empire || !name) {
                wrong.push_back(!empire ? empire.error() : name.error());
                return wrong.back();
            }
            return *empire == 0 ? std::string{} : std::string{"no person plays this empire"};
        }
        const auto order = order_of(words(), command);
        if (!order) {
            wrong.push_back(order.error());
            return order.error();
        }
        if (order->kind == sim::CampaignOrderKind::message && order->who != 0) {
            return "no person plays this empire";  // as the game says it; no mistake of the script
        }
        return {};
    }
    std::string apply(const scripting::Command& /*command*/) override { return {}; }

private:
    [[nodiscard]] ScriptWords words() const { return {.mod = mod_, .empires = kEmpires}; }
    const Mod& mod_;
    std::int64_t turn_;
    bool large_;
    mutable std::uint64_t dice_;  // other throws in every turn, the same ones in every trial
};

// A moment of the made-up game. What happens goes through every empire, star and technology and every end of a battle.
scripting::EventInfo made_up(Event event, std::int64_t turn, bool large) {
    constexpr std::int64_t kStars = 36, kPlaces = 5, kLastTechnology = 211;
    const std::int64_t who = turn % kEmpires + 1, whom = (turn + 1) % (kEmpires + 1);  // 0: a monster
    return {.event = event,
            .turn = turn,
            .who = who,
            .star = turn % kStars + 1,
            .planet = turn % kPlaces + 1,
            .outpost = large,
            .technology = (turn * 2 + (large ? 1 : 0)) % kLastTechnology + 1,
            .attacks = large ? who : whom,
            .defends = large ? whom : who,
            .winner = turn % 3 == 0   ? 0
                      : turn % 3 == 1 ? who
                                      : whom,
            .left_out = large ? 3 : 0};
}

// A problem of the script's file; the words of Lua have no German.
package::Problem problem_of(std::string_view words, std::uint32_t line = 0, bool warning = false,
                            std::string_view file = kScriptFile) {
    return {
        .warning = warning, .file = std::string{file}, .line = line, .text = {std::string{words}, std::string{words}}};
}

// Facts for a window without a game: an empire of a newcomer, and one that has everything.
WindowFacts made_up_facts(const Mod& mod, bool large, std::vector<ShownNumber>& shown) {
    constexpr std::int32_t kLarge = 1000;
    constexpr int kColonies = 250, kKnown = 12;
    WindowFacts out{.turn = large ? kTurns : std::int64_t{1}, .own_name = "People"};
    if (!large) {
        out.colonies.push_back({.name = "Colony", .population = 1, .most_population = 1});
        return out;
    }
    const auto at = [](std::int32_t turn) {
        return sim::TurnNumbers{.turn = turn,
                                .income = -kLarge,
                                .production = kLarge,
                                .research = kLarge,
                                .food = -kLarge,
                                .population = kLarge,
                                .command_used = kLarge,
                                .command_points = kLarge};
    };
    for (std::int32_t turn = 0; turn + 1 < kTurns; ++turn) {
        out.turns.push_back(at(turn));
    }
    out.now = at(static_cast<std::int32_t>(kTurns) - 1);
    out.treasury = -kLarge;
    for (int i = 0; i < kColonies; ++i) {
        out.colonies.push_back({"Colony", kLarge, kLarge, kLarge, -kLarge, kLarge, -kLarge});
    }
    for (int i = 0; i < kKnown; ++i) {
        out.empires.push_back({"Empire", static_cast<std::uint8_t>(i % 8), kLarge, -kLarge, std::nullopt});
    }
    for (std::size_t n = 0; n < mod.shown.size(); ++n) {
        shown.push_back({.empire = 0, .name = static_cast<std::uint8_t>(n), .number = -kLarge});
    }
    return out;
}

// Fills the window of the mod with both, in each of its languages' words.
void try_window(const Mod& mod, ScriptReport& out) {
    for (const bool large : {false, true}) {
        std::vector<ShownNumber> shown;
        const WindowFacts facts = made_up_facts(mod, large, shown);
        const FilledWindow filled = fill_window(mod, shown, facts, mod.head.default_language);
        out.window_instructions = std::max(out.window_instructions, filled.instructions);
        if (filled.fault == scripting::Fault::machine) {
            throw scripting::MachineFault(filled.detail);
        }
        if (filled.fault != scripting::Fault::none) {
            const scripting::ScriptPlace place = scripting::place_of(filled.detail);
            package::Problem problem = problem_of(place.words, place.line, false, kWindowFile);
            problem.text.en += large ? " (tried with a large empire)" : " (tried with a new empire)";
            problem.text.de += large ? " (mit einem großen Reich ausprobiert)" : " (mit einem neuen Reich ausprobiert)";
            package::tell(out.problems, std::move(problem));
            return;
        }
        if (!filled.listens) {
            package::Problem problem = problem_of({}, 0, true, kWindowFile);
            problem.text = {"it has no function for the moment \"page\" and shows nothing",
                            "es hat keine Funktion für den Moment \"page\" und zeigt nichts"};
            package::tell(out.problems, std::move(problem));
            return;
        }
    }
}

// The trials of one mod.
class Trials {
public:
    Trials(const Mod& mod, ScriptReport& out) : mod_(mod), out_(out) {}

    void run() {
        const scripting::EngineResult first = engine_->load(mod_.script, scripting::kModLimits);
        if (first.fault != scripting::Fault::none) {
            const scripting::ScriptPlace place = scripting::place_of(first.message);
            tell(problem_of(place.words, place.line));
            return;
        }
        count(first);
        for (std::size_t e = 0; e < scripting::kEventCount; ++e) {
            const auto event = static_cast<Event>(e);
            if (((first.events >> e) & 1U) != 0) {
                out_.events.emplace_back(to_string(event));
                moment(event);
            }
        }
    }

private:
    struct Seen {
        std::size_t times = 0;
        std::int64_t turn = 0;  // the first one
    };

    void count(const scripting::EngineResult& result) {
        const std::uint64_t used = std::min(result.instructions, scripting::kModLimits.instructions);
        work_ += used;
        out_.instructions = std::max(out_.instructions, used);
    }

    // One function in all turns. A fault that comes with every answer is a mistake; one that needs certain answers may
    // never happen.
    void moment(Event event) {
        std::map<std::string, Seen> faults;
        std::size_t tried = 0;
        for (std::int64_t n = 0; n < 2 * kTurns; ++n) {
            if (work_ > kMostWork) {
                out_.cut_short = true;
                break;
            }
            const std::int64_t turn = n / 2 + 1;
            const std::string fault = once(event, turn, n % 2 != 0);
            ++tried;
            if (!fault.empty()) {
                Seen& seen = faults.try_emplace(fault, Seen{.turn = turn}).first->second;
                ++seen.times;
            }
        }
        for (const auto& [message, seen] : faults) {
            const scripting::ScriptPlace place = scripting::place_of(message);
            package::Problem problem = problem_of(place.words, place.line, seen.times < tried);
            if (problem.warning) {
                const std::string_view when = to_string(event);
                problem.text.en += std::format(" (at {} in turn {}, tried without a game)", when, seen.turn);
                problem.text.de += std::format(" (bei {} in Spielzug {}, ohne Spiel ausprobiert)", when, seen.turn);
            }
            tell(std::move(problem));
        }
    }

    // One event; the message of a fault that has nothing to do with a wrong name.
    std::string once(Event event, std::int64_t turn, bool large) {
        scripting::Limits limits = scripting::kModLimits;
        if (scripting::is_happening(event)) {
            limits.instructions = scripting::kHappeningInstructions;
        }
        const Trial trial(mod_, turn, large);
        scripting::ApiSession session(trial, limits.messages_per_turn, limits.commands_per_turn, limits.owner);
        const scripting::EngineResult result = engine_->run(mod_.script, made_up(event, turn, large), session, limits);
        count(result);
        for (const std::string& why : trial.wrong) {
            tell(problem_of(why));
        }
        if (result.fault != scripting::Fault::none && !trial.no_answer.empty()) {
            tell(problem_of(trial.no_answer, scripting::place_of(result.message).line));
            return {};
        }
        return result.fault == scripting::Fault::none ? std::string{} : result.message;
    }

    // Each problem once.
    void tell(package::Problem problem) {
        const auto same = [&](const package::Problem& p) { return p.line == problem.line && p.text == problem.text; };
        if (std::ranges::none_of(out_.problems, same)) {
            package::tell(out_.problems, std::move(problem));
        }
    }

    const Mod& mod_;
    ScriptReport& out_;
    std::uint64_t work_ = 0;
    std::unique_ptr<scripting::ScriptEngine> engine_ = scripting::make_lua_engine();
};

}  // namespace

ScriptReport try_script(const Mod& mod) {
    ScriptReport out;
    if (mod.script.empty()) {
        return out;
    }
    try {
        Trials(mod, out).run();
        if (!mod.window.empty()) {
            try_window(mod, out);
        }
    } catch (const scripting::MachineFault& fault) {
        package::Problem problem = problem_of({});
        problem.text = {std::format("this PC cannot run it: {}", fault.what()),
                        std::format("dieser PC kann es nicht ausführen: {}", fault.what())};
        out.problems.push_back(std::move(problem));
    }
    return out;
}

}  // namespace openmoo2::mods
