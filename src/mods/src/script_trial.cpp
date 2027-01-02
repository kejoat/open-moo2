// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A mod's script tried without a game, for its author (try_script in script.hpp).
#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <format>
#include <map>
#include <string>
#include <utility>

#include "openmoo2/core/json.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "script_names.hpp"
#include "script_sights.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Event;
using scripting::Function;
using scripting::Value;

constexpr int kEmpires = 4;                       // of the made-up game; a person plays the first one
constexpr std::int64_t kTurns = 100;              // each is tried with small and with large answers
constexpr std::uint64_t kMostWork = 100'000'000;  // instructions of the whole trial, a second or two
constexpr std::size_t kLeastTries = 10;           // of each moment, whatever those before it have taken

// Answers without a game: everything small, or everything large. Names that the mod does not have are noted.
class Trial final : public scripting::GameAccess {
public:
    Trial(const Mod& mod, std::int64_t turn, bool large, TextRooms& rooms)
        : mod_(mod),
          turn_(turn),
          large_(large),
          rooms_(rooms),
          dice_(static_cast<std::uint64_t>(2 * turn) + (large ? 1U : 0U)) {}
    struct Wrong {
        std::string why{};
        std::uint32_t line = 0;  // of the order in the script
        std::string file{};      // as scripting::ScriptPlace has it
    };
    mutable std::vector<Wrong> wrong{};  // orders with a wrong name: the script goes on, the game only says no
    const scripting::ApiSession* calls = nullptr;  // knows where the script stands
    mutable std::string no_answer{};               // the last question that ended the script
    mutable std::vector<AskedQuestion> asked{};    // what it would ask the person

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
        if (scripting::is_sight(question)) {
            auto answer = made_up_sight(question, args, large_, kEmpires);
            if (!answer) {
                no_answer = answer.error();
            }
            return answer;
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
                return told_wrong(!empire ? empire.error() : name.error());
            }
            return *empire == 0 ? std::string{} : std::string{"no person plays this empire"};
        }
        if (command.function == Function::ask) {
            const auto question = question_of(words(), command);
            if (!question) {
                return told_wrong(question.error());
            }
            note_room(rooms_, question->text, kLongestQuestion);
            for (const std::string& answer : question->answers) {
                note_room(rooms_, answer, kLongestAnswer);
            }
            if (question->empire != 0) {
                return "no person plays this empire";
            }
            asked.push_back(*question);
            return {};
        }
        const auto order = order_of(words(), command);
        if (!order) {  // what names only what the game has is no mistake when the game merely says no (#3021)
            return game_says_no(words(), command) ? order.error() : told_wrong(order.error());
        }
        if (order->kind == sim::CampaignOrderKind::message) {
            note_room(rooms_, order->text, kLongestMessage);
        }
        if (order->kind == sim::CampaignOrderKind::message && order->who != 0) {
            return "no person plays this empire";  // as the game says it; no mistake of the script
        }
        return {};
    }
    std::string apply(const scripting::Command& /*command*/) override { return {}; }

private:
    [[nodiscard]] ScriptWords words() const { return {.mod = mod_, .empires = kEmpires}; }
    // Notes a wrong name with the line of the order (#3022).
    std::string told_wrong(const std::string& why) const {
        wrong.push_back({.why = why,
                         .line = calls == nullptr ? 0U : calls->line(),
                         .file = calls == nullptr ? std::string{} : calls->file()});
        return why;
    }
    const Mod& mod_;
    std::int64_t turn_;
    bool large_;
    TextRooms& rooms_;            // of the texts that it shows
    mutable std::uint64_t dice_;  // other throws in every turn, the same ones in every trial
};

struct BothWords {
    std::string_view en{}, de{};
};

// A moment of the made-up game. What happens goes through every empire, star and technology and every end of a battle.
scripting::EventInfo made_up(Event event, std::int64_t turn, bool large) {
    constexpr std::int64_t kStars = 36, kPlaces = 5, kLastTechnology = 211;
    const std::int64_t who = turn % kEmpires + 1, other = (turn + 1) % (kEmpires + 1);  // 0: a monster
    const std::int64_t whom = other == who ? who % kEmpires + 1 : other;  // a battle has two sides (#3021)
    // The planet of the moment belongs to `who` (trial_sights.cpp); whoever has lost it is another empire.
    return {.event = event,
            .turn = turn,
            .who = event == Event::colony_lost ? who % kEmpires + 1 : who,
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

// Where a mistake is: the script that ran, or the file in script/lib that it has used.
std::string file_of(std::string_view place, std::string_view ran) {
    return place.starts_with("lib/") ? std::format("script/{}", place) : std::string{ran};
}
package::Problem problem_at(const scripting::ScriptPlace& place, bool warning = false,
                            std::string_view ran = kScriptFile) {
    return problem_of(place.words, place.line, warning, file_of(place.file, ran));
}

// What the orders of a mod can name, for the same two: as many colonies as the facts have.
OrderFacts made_up_orders(const WindowFacts& facts, bool large) {
    constexpr std::int64_t kLarge = 1000, kGoods = 202;
    constexpr int kStars = 200, kFleets = 30, kLeaders = 8, kChoices = 12;
    OrderFacts out{.tax = large ? 50 : 0, .items = {{1, "Building"}, {kGoods, "Goods"}}};
    for (std::size_t i = 0; i < facts.colonies.size(); ++i) {
        out.colonies.push_back({.list = large ? std::vector<std::int64_t>{1, kGoods} : std::vector<std::int64_t>{},
                                .can_build = {1, kGoods},
                                .buildings = {1},
                                .price = large ? std::optional{kLarge} : std::nullopt,
                                .people = {1, large ? kLarge : 0, 0}});
    }
    for (int i = 0; i < (large ? kChoices : 1); ++i) {
        out.choices.push_back({.name = "Technology", .technology = i + 1, .cost = kLarge, .chosen = i == 0});
    }
    for (int i = 0; i < (large ? kStars : 1); ++i) {
        out.stars.push_back({.name = "Star", .colonies = i == 0 ? 1 : 0, .explored = true, .open = i % 2 == 0});
    }
    for (int i = 0; large && i < kFleets; ++i) {
        out.fleets.push_back({.star = i + 1, .ships = kLarge, .armed = 1, .settlers = 1, .transports = 1});
    }
    for (int i = 0; large && i < kLeaders; ++i) {
        out.leaders.push_back({.name = "Leader", .level = 1, .governs = i % 2 == 0, .colony = i % 2 == 0 ? 1 : 0});
    }
    return out;
}

// Facts for a window without a game: an empire of a newcomer, and one that has everything.
WindowFacts made_up_facts(const Mod& mod, bool large, std::vector<ShownNumber>& shown) {
    constexpr std::int32_t kLarge = 1000;
    constexpr int kColonies = 250, kKnown = 12;
    WindowFacts out{.turn = large ? kTurns : std::int64_t{1}, .own_name = "People"};
    if (!large) {
        out.colonies.push_back({.name = "Colony", .population = 1, .most_population = 1});
        if (mod.wants_orders()) {
            out.orders = made_up_orders(out, false);
        }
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
    if (mod.wants_orders()) {
        out.orders = made_up_orders(out, true);
    }
    return out;
}

// Whether this stands in the report already: both scripts come to the same mistake of a file in script/lib.
bool is_told(const ScriptReport& out, const package::Problem& problem) {
    return std::ranges::any_of(out.problems, [&problem](const package::Problem& p) {
        return p.file == problem.file && p.line == problem.line && p.text == problem.text;
    });
}

// A mistake in window.lua, with what was tried.
void tell_window_fault(ScriptReport& out, std::string_view detail, std::string_view en, std::string_view de) {
    package::Problem problem = problem_at(scripting::place_of(detail), false, kWindowFile);
    if (is_told(out, problem)) {
        return;
    }
    problem.text.en += en;
    problem.text.de += de;
    package::tell(out.problems, std::move(problem));
}
// What use() did in a run of window.lua. False = it was wrong, whether the script has caught that or not.
bool heard_use(ScriptReport& out, std::uint32_t used, const std::string& wrong_use) {
    out.used |= used;
    if (package::Problem problem = problem_at(scripting::place_of(wrong_use), false, kWindowFile);
        !wrong_use.empty() && !is_told(out, problem)) {
        package::tell(out.problems, std::move(problem));
    }
    return wrong_use.empty();
}

// What the windows were found to have.
struct Found {
    TextRooms& texts;  // that its parts name
    bool page = false, panel = false;
    std::vector<WindowPress> buttons{};  // each once
};

// Runs the function for orders with both facts: for a button, or for the start of a turn. False = a mistake was found.
bool try_orders(const Mod& mod, const WindowPress& press, ScriptReport& out, bool& listens) {
    const std::string what =
        press.button.empty() ? std::string{"my_turn"} : std::format("press, button \"{}\"", press.button);
    for (const bool large : {false, true}) {
        std::vector<ShownNumber> shown;
        const WindowFacts facts = made_up_facts(mod, large, shown);
        const WindowOrders asked = ask_orders(mod, shown, facts, press);
        out.window_instructions = std::max(out.window_instructions, asked.instructions);
        if (asked.fault == scripting::Fault::machine) {
            throw scripting::MachineFault(asked.detail);
        }
        if (!heard_use(out, asked.used, asked.wrong_use)) {
            return false;
        }
        if (asked.fault != scripting::Fault::none) {
            tell_window_fault(out, asked.detail,
                              std::format(" (tried with a {} empire, {})", large ? "large" : "new", what),
                              std::format(" (mit einem {} Reich ausprobiert, {})", large ? "großen" : "neuen", what));
            return false;
        }
        listens = asked.listens;
    }
    return true;
}

// Fills one window of the mod with both: its page, or its panel beside a screen. False = a mistake was found.
// `his`: the colony beside a panel is one of his own.
bool try_window(const Mod& mod, std::string_view panel, bool his, ScriptReport& out, Found& found) {
    const std::string where = panel.empty() ? std::string{} : std::format(", panel \"{}\"", panel);
    const bool stranger = panel == "colony" && !his;
    for (const bool large : {false, true}) {
        std::vector<ShownNumber> shown;
        WindowFacts facts = made_up_facts(mod, large, shown);
        facts.colony_on_screen = panel == "colony" && his ? 1 : 0;
        const FilledWindow filled = fill_window(mod, shown, facts, mod.head.default_language, panel);
        if (panel.empty()) {
            out.window_instructions = std::max(out.window_instructions, filled.instructions);
        } else if (std::ranges::find(mod.panels, true) != mod.panels.end()) {  // else only a try whether it has one
            out.panel_instructions = std::max(out.panel_instructions, filled.instructions);
        }
        if (filled.fault == scripting::Fault::machine) {
            throw scripting::MachineFault(filled.detail);
        }
        if (!heard_use(out, filled.used, filled.wrong_use)) {
            return false;
        }
        if (filled.fault != scripting::Fault::none) {
            tell_window_fault(
                out, filled.detail,
                std::format(" (tried with a {} empire{}){}", large ? "large" : "new", where,
                            stranger ? " It is the colony of another empire: event.colony is nil." : ""),
                std::format(" (mit einem {} Reich ausprobiert{}){}", large ? "großen" : "neuen", where,
                            stranger ? " Es ist die Kolonie eines anderen Reichs: event.colony ist nil." : ""));
            return false;
        }
        (panel.empty() ? found.page : found.panel) = filled.listens;
        for (const auto& [name, most] : filled.texts) {
            note_room(found.texts, name, most);
        }
        for (const WindowPart& part : filled.parts) {
            const auto same = [&part](const WindowPress& b) {
                return b.button == part.button && b.number == part.number;
            };
            if (part.kind == WindowPart::Kind::button && std::ranges::none_of(found.buttons, same)) {
                found.buttons.push_back({.button = part.button, .number = part.number});
            }
        }
    }
    return true;
}

// All windows of the mod; a moment without its function, and a function that is never asked, are told.
void try_windows(const Mod& mod, ScriptReport& out, TextRooms& texts) {
    Found found{.texts = texts};
    if (!try_window(mod, {}, true, out, found)) {
        return;
    }
    const auto tell = [&out](BothWords words) {
        package::Problem problem = problem_of({}, 0, true, kWindowFile);
        problem.text = {std::string{words.en}, std::string{words.de}};
        package::tell(out.problems, std::move(problem));
    };
    const bool named = std::ranges::find(mod.panels, true) != mod.panels.end();
    for (std::size_t s = 0; s < kPanelScreens.size(); ++s) {
        // Without a name in mod.json one try finds out whether there is a function for it.
        if ((mod.panels[s] || (!named && s == 0)) && !try_window(mod, kPanelScreens[s], true, out, found)) {
            return;
        }
        if (mod.panels[s] && kPanelScreens[s] == "colony" && !try_window(mod, kPanelScreens[s], false, out, found)) {
            return;
        }
    }
    if (named && !found.panel) {
        tell({"it has no function for the moment \"panel\", and mod.json names \"panels\"",
              "es hat keine Funktion für den Moment \"panel\", und mod.json nennt \"panels\""});
    } else if (!named && found.panel) {
        tell({"mod.json names no \"panels\", so its function for the moment \"panel\" is never asked",
              "mod.json nennt keine \"panels\", also wird seine Funktion für den Moment \"panel\" nie gefragt"});
    } else if (!found.page && !found.panel && !mod.orders[1]) {
        tell({"it has no function for the moment \"page\" and shows nothing",
              "es hat keine Funktion für den Moment \"page\" und zeigt nichts"});
    }
    // The orders: every button that was seen, and the start of a turn.
    bool press = false, turn = false;
    for (const WindowPress& button : found.buttons) {
        if (mod.orders[0] && !try_orders(mod, button, out, press)) {
            return;
        }
    }
    if (mod.orders[1] && !try_orders(mod, {}, out, turn)) {
        return;
    }
    if (!found.buttons.empty() && !mod.orders[0]) {
        tell({"it has buttons, and mod.json does not name \"press\" in \"orders\": a press of them does nothing",
              "es hat Knöpfe, und mod.json nennt \"press\" nicht in \"orders\": Ein Druck darauf tut nichts"});
    } else if (mod.orders[0] && !press) {
        tell({"mod.json names \"press\" in \"orders\", and there is no button, or no function for the moment \"press\"",
              "mod.json nennt \"press\" in \"orders\", und es gibt keinen Knopf oder keine Funktion für den Moment "
              "\"press\""});
    }
    if (mod.orders[1] && !turn) {
        tell({"mod.json names \"my_turn\" in \"orders\", and it has no function for this moment",
              "mod.json nennt \"my_turn\" in \"orders\", und es hat keine Funktion für diesen Moment"});
    }
}

// The trials of one mod.
class Trials {
public:
    Trials(const Mod& mod, ScriptReport& out, TextRooms& texts) : mod_(mod), out_(out), texts_(texts) {}

    void run() {
        const scripting::EngineResult first = engine_->load(mod_.rule_script(), scripting::kModLimits);
        heard_use(first);
        if (first.fault != scripting::Fault::none) {
            tell(problem_at(scripting::place_of(first.message)));
            return;
        }
        count(first);
        for (std::size_t e = 0; e < scripting::kEventCount; ++e) {
            const auto event = static_cast<Event>(e);
            if (((first.events >> e) & 1U) != 0 && event != Event::answered) {  // that one hangs on the questions
                out_.events.emplace_back(to_string(event));
                moment(event);
            }
        }
        answers(((first.events >> static_cast<unsigned>(Event::answered)) & 1U) != 0);
        look_at_a_turn(first.events);
    }

private:
    struct Seen {
        std::size_t times = 0;
        std::int64_t turn = 0;  // the first one
    };
    using Faults = std::map<std::string, Seen>;

    void heard_use(const scripting::EngineResult& result) {
        out_.used |= result.used;
        if (!result.wrong_use.empty()) {
            tell(problem_at(scripting::place_of(result.wrong_use)));
        }
    }
    void count(const scripting::EngineResult& result) {
        const std::uint64_t used = std::min(result.instructions, scripting::kModLimits.instructions);
        work_ += used + scripting::kEventCost;  // the room that is made for it, as in a game
        ++out_.runs;
        out_.instructions = std::max(out_.instructions, used);
    }

    // What may come together in one turn: start, end and an answer. Each was tried alone with all its work, a game
    // counts them together. A warning and no mistake: the turns in which they work most need not be the same one.
    void look_at_a_turn(std::uint32_t events) {
        bool listens = false;  // to what happens, which has a part of the work of its own (ScriptHost::start)
        for (std::size_t e = 0; e < scripting::kEventCount; ++e) {
            listens = listens || (((events >> e) & 1U) != 0 && scripting::is_happening(static_cast<Event>(e)));
        }
        const std::uint64_t room = scripting::kModLimits.instructions_per_turn -
                                   (listens ? scripting::kHappeningsInstructions : std::uint64_t{0});
        const std::uint64_t all = most_together_[0] + most_together_[1] + most_together_[2];
        if (all <= room) {
            return;
        }
        package::Problem problem = problem_of({}, 0, true);
        problem.text = {
            std::format(
                "its moments turn_start, turn_end and answered need up to {} instructions in one turn together. "
                "The game allows {}{} and stops a script that needs more",
                all, room, listens ? ", because it also listens to what happens," : ""),
            std::format("seine Momente turn_start, turn_end und answered brauchen in einem Spielzug zusammen bis zu {} "
                        "Anweisungen. Das Spiel erlaubt {}{} und hält ein Skript an, das mehr braucht",
                        all, room, listens ? ", weil es auch hört, was geschieht," : "")};
        tell(std::move(problem));
    }

    // One function in all turns. A fault that comes with every answer is a mistake; one that needs certain answers may
    // never happen.
    void moment(Event event) {
        Faults faults;
        std::size_t tried = 0;
        for (std::int64_t n = 0; n < 2 * kTurns; ++n) {
            if (work_ > kMostWork && tried >= kLeastTries) {
                out_.cut_short = true;
                break;
            }
            const std::int64_t turn = n / 2 + 1;
            note(faults, once(made_up(event, turn, n % 2 != 0), n % 2 != 0), turn);
            ++tried;
        }
        tell(faults, event, tried);
    }

    // Every answer to every question that the script has asked in the trials, also to those it asks about an answer.
    void answers(bool listens) {
        if (!listens) {
            if (!asked_.empty()) {
                package::Problem problem = problem_of({}, 0, true);
                problem.text = {"it asks with act.ask, but has no function for the moment \"answered\"",
                                "es fragt mit act.ask, hat aber keine Funktion für den Moment \"answered\""};
                tell(std::move(problem));
            }
            return;
        }
        out_.events.emplace_back(to_string(Event::answered));
        Faults faults;
        std::size_t tried = 0;
        for (std::size_t i = 0; i < asked_.size(); ++i) {  // it grows on the way
            const AskedQuestion q = asked_[i];
            for (std::size_t n = 0; n < 2 * q.answers.size(); ++n) {
                if (work_ > kMostWork && tried >= kLeastTries) {
                    out_.cut_short = true;
                    break;
                }
                const std::int64_t turn = n % 2 != 0 ? kTurns : std::int64_t{1};
                note(faults,
                     once({.event = Event::answered,
                           .turn = turn,
                           .who = std::int64_t{q.empire} + 1,
                           .question = q.text,
                           .answer = q.answers[n / 2]},
                          n % 2 != 0),
                     turn);
                ++tried;
            }
        }
        tell(faults, Event::answered, tried);
    }

    static void note(Faults& faults, const std::string& fault, std::int64_t turn) {
        if (!fault.empty()) {
            ++faults.try_emplace(fault, Seen{.turn = turn}).first->second.times;
        }
    }
    void tell(const Faults& faults, Event event, std::size_t tried) {
        for (const auto& [message, seen] : faults) {
            package::Problem problem = problem_at(scripting::place_of(message), seen.times < tried);
            if (problem.warning) {
                const std::string_view when = to_string(event);
                problem.text.en += std::format(" (at {} in turn {}, tried without a game)", when, seen.turn);
                problem.text.de += std::format(" (bei {} in Spielzug {}, ohne Spiel ausprobiert)", when, seen.turn);
            }
            tell(std::move(problem));
        }
    }

    // One event; the message of a fault that has nothing to do with a wrong name.
    std::string once(const scripting::EventInfo& event, bool large) {
        scripting::Limits limits = scripting::kModLimits;
        if (scripting::is_happening(event.event)) {
            limits.instructions = scripting::kHappeningInstructions;
        }
        Trial trial(mod_, event.turn, large, texts_);
        scripting::ApiSession session(trial, limits.messages_per_turn, limits.commands_per_turn, limits.owner);
        trial.calls = &session;
        const scripting::EngineResult result = engine_->run(mod_.rule_script(), event, session, limits);
        count(result);
        heard_use(result);
        constexpr std::array<Event, 3> kTogether{Event::turn_start, Event::turn_end, Event::answered};
        if (const auto at = std::ranges::find(kTogether, event.event); at != kTogether.end()) {
            std::uint64_t& most = most_together_.at(static_cast<std::size_t>(at - kTogether.begin()));
            most = std::max(most, std::min(result.instructions, limits.instructions) + scripting::kEventCost);
        }
        for (const AskedQuestion& q : trial.asked) {
            if (std::ranges::find(asked_, q) == asked_.end()) {
                asked_.push_back(q);
            }
        }
        for (const Trial::Wrong& w : trial.wrong) {
            tell(problem_of(w.why, w.line, false, file_of(w.file, kScriptFile)));
        }
        if (result.fault != scripting::Fault::none && !trial.no_answer.empty()) {
            const scripting::ScriptPlace place = scripting::place_of(result.message);
            tell(problem_of(trial.no_answer, place.line, false, file_of(place.file, kScriptFile)));
            return {};
        }
        return result.fault == scripting::Fault::none || result.message == result.wrong_use ? std::string{}
                                                                                            : result.message;
    }

    // Each problem once.
    void tell(package::Problem problem) {
        if (!is_told(out_, problem)) {
            package::tell(out_.problems, std::move(problem));
        }
    }

    const Mod& mod_;
    ScriptReport& out_;
    TextRooms& texts_;  // that its messages and questions show
    std::uint64_t work_ = 0;
    std::array<std::uint64_t, 3> most_together_{};  // the most that each moment of look_at_a_turn() took, room included
    std::vector<AskedQuestion> asked_{};
    std::unique_ptr<scripting::ScriptEngine> engine_ = scripting::make_lua_engine();
};

// A text that is longer than a place that shows it, in any language of the mod: the game cuts it (#3023).
void tell_long_texts(const Mod& mod, const TextRooms& rooms, ScriptReport& out) {
    for (const std::string& language : mod.head.languages) {
        for (const auto& [name, most] : rooms) {
            if (!mod.words.has(name, language)) {
                continue;  // it takes the one of the default language, which is looked at there
            }
            const std::string text = mod.words.find(name, language, mod.head.default_language);
            const std::size_t letters = utf8_length(with_units(text, Units{}));
            if (letters <= most) {
                continue;
            }
            package::Problem problem = problem_of({}, 0, true);
            problem.file = std::format("text/{}.json", language);
            problem.text = {
                std::format("the text \"{}\" has {} letters, and where the script shows it there is room for {}: "
                            "the game cuts it in its middle",
                            name, letters, most),
                std::format("der Text \"{}\" hat {} Buchstaben, und wo das Skript ihn zeigt, ist Platz für {}: Das "
                            "Spiel schneidet ihn in der Mitte ab",
                            name, letters, most)};
            package::tell(out.problems, std::move(problem));
        }
    }
}

// The files in script/lib that nothing has asked for: one too many, or one that the trial did not get to.
void tell_unused_files(const Mod& mod, ScriptReport& out) {
    for (std::size_t i = 0; i < mod.lib.size(); ++i) {
        if (((out.used >> i) & 1U) == 0) {
            const std::string& name = mod.lib[i].name;
            package::Problem problem = problem_of({}, 0, true, std::format("{}{}.lua", kLibFolder, name));
            problem.text = {std::format("the trial came to no use(\"{}\"), so nothing in this file was tried", name),
                            std::format("die Probe kam zu keinem use(\"{}\"), also wurde nichts in dieser Datei "
                                        "ausprobiert",
                                        name)};
            package::tell(out.problems, std::move(problem));
        }
    }
}

}  // namespace

ScriptReport try_script(const Mod& mod) {
    ScriptReport out;
    if (mod.script.empty()) {
        return out;
    }
    TextRooms texts;
    try {
        Trials(mod, out, texts).run();
        if (!mod.window.empty()) {
            try_windows(mod, out, texts);
        }
        tell_long_texts(mod, texts, out);
        if (!package::has_mistake(out.problems)) {  // one ends the trial early
            tell_unused_files(mod, out);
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
