// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of functions for scripts of campaigns and the check of every call against it.
#include "openmoo2/scripting/campaign_api.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::scripting {

namespace {

constexpr std::int64_t kMaxNumber = 1'000'000'000;  // as the numbers of a campaign file
constexpr std::int64_t kMaxGameNumber = 999;        // numbers of technologies, leaders and buildings, as in the file

constexpr std::array<std::string_view, 3> kDifficulties{"easy", "normal", "hard"};
constexpr std::array<std::string_view, 3> kGoalStates{"open", "reached", "failed"};
constexpr std::array<std::string_view, 2> kGoalEnds{"reached", "failed"};
constexpr std::array<std::string_view, 5> kTreaties{"none", "non_aggression", "alliance", "trade", "research"};

// Short names for the rows of the table.
constexpr Param id(std::string_view name) {
    return {.name = name, .kind = Kind::id};
}
constexpr Param number(std::string_view name, std::int64_t min, std::int64_t max) {
    return {.name = name, .kind = Kind::integer, .min = min, .max = max};
}
constexpr Param one_of(std::string_view name, std::span<const std::string_view> choices) {
    return {.name = name, .kind = Kind::choice, .choices = choices};
}
constexpr Param kYesNo{.name = "", .kind = Kind::boolean};
constexpr Param kCount = number("", 0, kMaxNumber);
constexpr Param kSigned = number("", -kMaxNumber, kMaxNumber);

constexpr std::array<Param, 1> kVariable{id("variable")};
constexpr std::array<Param, 1> kGoal{id("goal")};
constexpr std::array<Param, 1> kWho{id("who")};
constexpr std::array<Param, 2> kWhoPlace{id("who"), id("place")};
constexpr std::array<Param, 2> kWhoNumber{id("who"), number("number", 0, kMaxGameNumber)};
constexpr std::array<Param, 2> kWhoWhom{id("who"), id("whom")};
constexpr std::array<Param, 1> kText{Param{.name = "text", .kind = Kind::text_key}};
constexpr std::array<Param, 2> kEndGoal{id("goal"), one_of("state", kGoalEnds)};
constexpr std::array<Param, 2> kSetFlag{id("variable"), Param{.name = "value", .kind = Kind::boolean}};
constexpr std::array<Param, 2> kAdd{id("variable"), number("amount", -1'000'000, 1'000'000)};
constexpr std::array<Param, 1> kOutcome{id("outcome")};
constexpr std::array<Param, 2> kGiveMoney{id("who"), number("amount", -1'000'000, 1'000'000)};
constexpr std::array<Param, 3> kGiveBuilding{id("who"), id("place"), number("number", 0, kMaxGameNumber)};
constexpr std::array<Param, 3> kSetTreaty{id("who"), id("whom"), one_of("treaty", kTreaties)};
constexpr std::array<Param, 3> kLockTreaty{id("who"), id("whom"), number("turns", 1, 1000)};
constexpr std::array<Param, 3> kRelation{id("who"), id("whom"), number("amount", -100, 100)};

using F = Function;
constexpr std::array<FunctionInfo, kFunctionCount> kFunctions{{
    {F::turn, "turn", false, kCount, {}, "number of the turn, from 1"},
    {F::map, "map", false, id(""), {}, "the station of the map that is played"},
    {F::difficulty, "difficulty", false, one_of("", kDifficulties), {}, "difficulty of the run"},
    {F::flag, "flag", false, kYesNo, kVariable, "a flag of the campaign"},
    {F::counter, "counter", false, kSigned, kVariable, "a counter of the campaign"},
    {F::goal_state, "goal_state", false, one_of("", kGoalStates), kGoal, "state of a goal"},
    {F::eliminated, "eliminated", false, kYesNo, kWho, "the empire is out of the game"},
    {F::treasury, "treasury", false, kSigned, kWho, "BC in store"},
    {F::income, "income", false, kSigned, kWho, "BC per turn"},
    {F::colonies, "colonies", false, kCount, kWho, "number of colonies"},
    {F::population, "population", false, kCount, kWho, "population of all colonies"},
    {F::systems, "systems", false, kCount, kWho, "systems under control"},
    {F::fleet_strength, "fleet_strength", false, kCount, kWho, "sum of the ship strengths"},
    {F::owns_star, "owns_star", false, kYesNo, kWhoPlace, "the place is under the empire's control"},
    {F::explored, "explored", false, kYesNo, kWhoPlace, "the empire has seen the place"},
    {F::ships_at, "ships_at", false, kCount, kWhoPlace, "ships in orbit of the place"},
    {F::buildings, "buildings", false, kCount, kWhoNumber, "colonies with this building"},
    {F::has_technology, "has_technology", false, kYesNo, kWhoNumber, "the technology is known"},
    {F::has_leader, "has_leader", false, kYesNo, kWhoNumber, "the leader serves the empire"},
    {F::in_contact, "in_contact", false, kYesNo, kWhoWhom, "the two empires know each other"},
    {F::at_war, "at_war", false, kYesNo, kWhoWhom, "the two empires are at war"},
    {F::treaty, "treaty", false, one_of("", kTreaties), kWhoWhom, "treaty between the two empires"},
    {F::message, "message", true, kYesNo, kText, "shows a text of the campaign"},
    {F::show_goal, "show_goal", true, kYesNo, kGoal, "reveals a hidden goal"},
    {F::end_goal, "end_goal", true, kYesNo, kEndGoal, "ends a goal"},
    {F::set_flag, "set_flag", true, kYesNo, kSetFlag, "sets a flag"},
    {F::add, "add", true, kYesNo, kAdd, "adds to a counter"},
    {F::end_map, "end_map", true, kYesNo, kOutcome, "ends the map"},
    {F::give_money, "give_money", true, kYesNo, kGiveMoney, "gives BC, or takes them"},
    {F::give_technology, "give_technology", true, kYesNo, kWhoNumber, "gives a technology"},
    {F::give_leader, "give_leader", true, kYesNo, kWhoNumber, "gives a leader"},
    {F::give_building, "give_building", true, kYesNo, kGiveBuilding, "gives a building"},
    {F::reveal_star, "reveal_star", true, kYesNo, kWhoPlace, "marks a place as explored"},
    {F::set_treaty, "set_treaty", true, kYesNo, kSetTreaty, "sets the treaty of two empires"},
    {F::lock_treaty, "lock_treaty", true, kYesNo, kLockTreaty, "nobody can end treaty or war for some turns"},
    {F::declare_war, "declare_war", true, kYesNo, kWhoWhom, "starts a war"},
    {F::change_relation, "change_relation", true, kYesNo, kRelation, "changes what the two think of each other"},
}};

// The table must stand in the order of the enumeration, because info() uses the number as the place.
constexpr bool table_in_order() {
    for (std::size_t i = 0; i < kFunctions.size(); ++i) {
        if (static_cast<std::size_t>(kFunctions[i].function) != i) {
            return false;
        }
    }
    return true;
}
static_assert(table_in_order(), "kFunctions must be in the order of Function");
static_assert(static_cast<std::size_t>(Function::change_relation) + 1 == kFunctionCount);

constexpr bool is_lower(char c) {
    return c >= 'a' && c <= 'z';
}
constexpr bool is_id_char(char c) {
    return is_lower(c) || (c >= '0' && c <= '9') || c == '_';
}

bool valid_id(std::string_view text) {
    return !text.empty() && text.size() <= kMaxIdLength && is_lower(text.front()) &&
           std::ranges::all_of(text, is_id_char);
}

// Parts of letters, digits and _, joined by single dots.
bool valid_text_key(std::string_view text) {
    if (text.empty() || text.size() > kMaxTextKeyLength || text.front() == '.' || text.back() == '.' ||
        text.find("..") != std::string_view::npos) {
        return false;
    }
    return std::ranges::all_of(text, [](char c) { return is_id_char(c) || c == '.'; });
}

std::string_view kind_of(const Value& value) {
    constexpr std::array<std::string_view, 4> kNames{"nil", "a boolean", "a number", "a text"};
    return kNames[value.index()];
}

std::string choices_text(std::span<const std::string_view> choices) {
    std::string out;
    for (const std::string_view choice : choices) {
        out += out.empty() ? "" : ", ";
        out += choice;
    }
    return out;
}

// What a parameter allows, in words.
std::string expectation(const Param& param) {
    switch (param.kind) {
        case Kind::none:
            return "nothing";
        case Kind::boolean:
            return "true or false";
        case Kind::integer:
            return std::format("a whole number from {} to {}", param.min, param.max);
        case Kind::id:
            return std::format("an id (a-z, 0-9, _, at most {} characters)", kMaxIdLength);
        case Kind::text_key:
            return std::format("a key of a text (at most {} characters)", kMaxTextKeyLength);
        case Kind::choice:
            return "one of " + choices_text(param.choices);
    }
    return "?";
}

bool matches(const Param& param, const Value& value) {
    const auto* number_value = std::get_if<std::int64_t>(&value);
    const auto* text = std::get_if<std::string>(&value);
    switch (param.kind) {
        case Kind::none:
            return std::holds_alternative<std::monostate>(value);
        case Kind::boolean:
            return std::holds_alternative<bool>(value);
        case Kind::integer:
            return number_value != nullptr && *number_value >= param.min && *number_value <= param.max;
        case Kind::id:
            return text != nullptr && valid_id(*text);
        case Kind::text_key:
            return text != nullptr && valid_text_key(*text);
        case Kind::choice:
            return text != nullptr && std::ranges::find(param.choices, *text) != param.choices.end();
    }
    return false;
}

// The value for an error message: short, and without control characters.
std::string shown(const Value& value) {
    if (const auto* flag = std::get_if<bool>(&value)) {
        return *flag ? "true" : "false";
    }
    if (const auto* number_value = std::get_if<std::int64_t>(&value)) {
        return std::format("{}", *number_value);
    }
    if (const auto* text = std::get_if<std::string>(&value)) {
        return std::format("'{}'", log::untrusted(*text, 60));
    }
    return "nil";
}

// The arguments of a call for an error message: "'rival', 5".
std::string shown(std::span<const Value> args) {
    std::string out;
    for (const Value& value : args) {
        out += (out.empty() ? "" : ", ") + shown(value);
    }
    return out;
}

std::string full_name(const FunctionInfo& row) {
    return std::format("{}.{}", row.command ? "act" : "game", row.name);
}

}  // namespace

std::string_view to_string(Event event) noexcept {
    switch (event) {
        case Event::turn_start:
            return "turn_start";
        case Event::turn_end:
            return "turn_end";
        case Event::battle_start:
            return "battle_start";
        case Event::battle_round:
            return "battle_round";
        case Event::goal_reached:
            return "goal_reached";
    }
    return "?";
}

std::span<const FunctionInfo> functions() noexcept {
    return kFunctions;
}

const FunctionInfo& info(Function function) noexcept {
    return kFunctions[static_cast<std::size_t>(function)];
}

void ApiSession::note(const FunctionInfo& row, std::string_view words) {
    if (!std::exchange(noted_, true)) {
        OPENMOO2_LOG_INFO("scripting", "{}: the game says: {}", full_name(row), log::untrusted(words, 300));
    }
}

Expected<Value, std::string> ApiSession::call(Function function, std::span<const Value> args) {
    refused_.clear();
    const FunctionInfo& row = info(function);
    if (args.size() != row.params.size()) {
        return Unexpected{
            std::format("{}: {} arguments expected, got {}", full_name(row), row.params.size(), args.size())};
    }
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Param& param = row.params[i];
        if (!matches(param, args[i])) {
            return Unexpected{std::format("{}: '{}' must be {}, got {} ({})", full_name(row), param.name,
                                          expectation(param), shown(args[i]), kind_of(args[i]))};
        }
    }

    if (!row.command) {
        Expected<Value, std::string> answer = access_.ask(function, args);
        if (!answer) {
            note(row, answer.error());
            return Unexpected{std::format("{}: the game has no answer to ({})", full_name(row), shown(args))};
        }
        if (!matches(row.result, *answer)) {
            // A mistake of the game, not of the script: never handed on as if it were true.
            note(row, shown(*answer));
            return Unexpected{std::format("{}: the game gave no valid answer", full_name(row))};
        }
        return answer;
    }

    // Before the limits: an order after the end of the map is no error, whatever came before it.
    if (map_ends_) {
        refused_ = "the map ends with this event";
        return Value{false};
    }
    if (commands_.size() >= kMaxCommands) {
        return Unexpected{std::format("{}: more than {} commands in one event", full_name(row), kMaxCommands)};
    }
    if (function == Function::message && messages_ >= kMaxMessages) {
        return Unexpected{std::format("{}: more than {} messages in one event", full_name(row), kMaxMessages)};
    }
    Command command{.function = function, .args = {args.begin(), args.end()}};
    // Not an error: a good script can meet many battles in one turn.
    if (commands_.size() >= commands_left_) {
        refused_ = "too many commands in this turn";
    } else if (function == Function::message && messages_ >= messages_left_) {
        refused_ = "too many messages in this turn";
    } else if (const std::string why = access_.refusal(command); !why.empty()) {
        note(row, why);
        refused_ = "the game refuses it now";
    }
    if (!refused_.empty()) {
        return Value{false};
    }
    messages_ += function == Function::message ? 1 : 0;
    map_ends_ = function == Function::end_map;
    commands_.push_back(std::move(command));
    return Value{true};
}

std::string functions_markdown() {
    std::string out;
    for (const bool command : {false, true}) {
        out += command ? "\n| Command | Arguments | What it does |\n|---|---|---|\n"
                       : "| Question | Arguments | Answer |\n|---|---|---|\n";
        for (const FunctionInfo& row : kFunctions) {
            if (row.command != command) {
                continue;
            }
            std::string names;
            std::string rules;
            for (const Param& param : row.params) {
                names += (names.empty() ? "" : ", ") + std::string(param.name);
                if (param.kind != Kind::id) {
                    rules += (rules.empty() ? "" : "; ") + std::format("{}: {}", param.name, expectation(param));
                }
            }
            out += std::format("| `{}({})` | {} | {}{} |\n", full_name(row), names, rules, row.help,
                               command ? "" : std::format(": {}", expectation(row.result)));
        }
    }
    return out;
}

}  // namespace openmoo2::scripting
