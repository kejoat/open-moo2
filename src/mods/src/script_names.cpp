// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Names and numbers of a mod's script turned into those of the simulation (script_names.hpp).
#include "script_names.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <utility>

#include "openmoo2/sim/research.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Function;
using scripting::Value;
using sim::CampaignOrderKind;
using sim::ConditionKind;

constexpr int kLastBuilding = 48, kLastTechnology = 211;  // as in the file of a campaign

Expected<int, std::string> variable_of(const Mod& mod, const Value& arg, bool counter) {
    const std::string& id = std::get<std::string>(arg);
    const auto found = std::ranges::find(mod.variables, id, &ScriptVariable::id);
    if (found == mod.variables.end()) {
        return Unexpected{std::format("there is no {} in \"variables\" of mod.json", id)};
    }
    if (found->counter != counter) {
        return Unexpected{std::format("the variable {} is a {}, not a {}", id, counter ? "flag" : "counter",
                                      counter ? "counter" : "flag")};
    }
    return static_cast<int>(found - mod.variables.begin());
}

Expected<int, std::string> number_of(Function function, const Value& arg) {
    const std::int64_t number = std::get<std::int64_t>(arg);
    const bool building = function == Function::buildings;
    const int first = building ? 1 : 0;
    const int last = building ? kLastBuilding : kLastTechnology;
    if (number < first || number > last) {
        return Unexpected{std::format("there is no {} {}: the numbers go from {} to {}",
                                      building ? "building" : "technology", number, first, last)};
    }
    return static_cast<int>(number);
}

// "" = the mod has the text in its own language, which every other one falls back to.
std::string text_fault(const Mod& mod, const std::string& key) {
    const std::string& language = mod.head.default_language;
    return mod.words.has(key, language) ? std::string{}
                                        : std::format("there is no text {} in text/{}.json", key, language);
}

// The place of a planet, which scripts count from 1. Whether the game has it is the rules' answer.
void planet_of(sim::CampaignOrder& o, const Value& star, const Value& planet) {
    o.star = static_cast<int>(std::get<std::int64_t>(star)) - 1;
    o.orbit = static_cast<int>(std::get<std::int64_t>(planet)) - 1;
}

// Takes what was found, or keeps the first reason why not.
struct Taking {
    std::string fault{};
    void operator()(int& to, Expected<int, std::string> found) {
        if (found) {
            to = *found;
        } else if (fault.empty()) {
            fault = std::move(found).error();
        }
    }
    void two(int& who, int& whom, const ScriptWords& words, std::span<const Value> args) {
        (*this)(who, empire_of(words, args[0]));
        (*this)(whom, empire_of(words, args[1]));
        if (fault.empty() && who == whom) {
            fault = std::format("both empires are {}", who + 1);
        }
    }
};

}  // namespace

Expected<int, std::string> shown_name(const Mod& mod, const Value& arg) {
    const std::string& name = std::get<std::string>(arg);
    const auto found = std::ranges::find(mod.shown, name);
    if (found == mod.shown.end()) {
        return Unexpected{std::format("there is no {} in \"shown\" of mod.json", name)};
    }
    return static_cast<int>(found - mod.shown.begin());
}

Expected<int, std::string> empire_of(const ScriptWords& words, const Value& arg) {
    const std::int64_t number = std::get<std::int64_t>(arg);
    if (number < 1 || number > words.empires) {
        return Unexpected{std::format("there is no empire {}: the game has {}", number, words.empires)};
    }
    return static_cast<int>(number - 1);
}

bool game_says_no(const ScriptWords& words, const scripting::Command& command) {
    const std::span<const Value> args = command.args;
    if (command.function != Function::give_technology && command.function != Function::change_relation) {
        return false;
    }
    if (!empire_of(words, args[0])) {
        return false;
    }
    if (command.function == Function::change_relation) {
        return std::get<std::int64_t>(args[0]) == std::get<std::int64_t>(args[1]);
    }
    const std::int64_t number = std::get<std::int64_t>(args[1]);
    return number == 0 ||
           (number > 0 && number <= kLastTechnology && sim::government_technology(static_cast<int>(number)));
}

Expected<AskedQuestion, std::string> question_of(const ScriptWords& words, const scripting::Command& command) {
    const auto& answers = std::get<scripting::Answers>(command.args[2]);
    AskedQuestion out{.text = std::get<std::string>(command.args[1]), .answers = answers.keys};
    const auto empire = empire_of(words, command.args[0]);
    std::string fault = empire ? text_fault(words.mod, out.text) : empire.error();
    for (const std::string& key : out.answers) {
        fault = fault.empty() ? text_fault(words.mod, key) : std::move(fault);
    }
    if (!fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    out.empire = static_cast<std::uint8_t>(*empire);
    out.closed = static_cast<std::uint8_t>(std::ranges::find(out.answers, answers.closed) - out.answers.begin());
    return out;
}

Expected<sim::MissionCondition, std::string> condition_of(const ScriptWords& words, Function question,
                                                          std::span<const Value> args) {
    sim::MissionCondition c;
    Taking take;
    const auto of_empire = [&](ConditionKind kind) {
        c.kind = kind;
        take(c.who, empire_of(words, args[0]));
    };
    const auto of_two = [&](ConditionKind kind) {
        c.kind = kind;
        take.two(c.who, c.whom, words, args);
    };
    switch (question) {
        case Function::flag:
        case Function::counter:
            c.kind = question == Function::flag ? ConditionKind::flag : ConditionKind::counter;
            take(c.index, variable_of(words.mod, args[0], question == Function::counter));
            break;
        case Function::eliminated:
            of_empire(ConditionKind::eliminated);
            break;
        case Function::treasury:
            of_empire(ConditionKind::treasury);
            break;
        case Function::income:
            of_empire(ConditionKind::income);
            break;
        case Function::colonies:
            of_empire(ConditionKind::colonies);
            break;
        case Function::population:
            of_empire(ConditionKind::population);
            break;
        case Function::systems:
        case Function::fleet_strength:
            of_empire(ConditionKind::owns_systems);
            break;
        case Function::buildings:
        case Function::has_technology:
            of_empire(question == Function::buildings ? ConditionKind::building : ConditionKind::technology);
            take(c.number, number_of(question, args[1]));
            break;
        case Function::in_contact:
            of_two(ConditionKind::contact);
            break;
        case Function::at_war:
            of_two(ConditionKind::war);
            break;
        case Function::treaty:
            of_two(ConditionKind::treaty);
            break;
        default:
            take.fault = "this is no question for a mod";
            break;
    }
    if (!take.fault.empty()) {
        return Unexpected{std::move(take.fault)};
    }
    return c;
}

Expected<sim::CampaignOrder, std::string> order_of(const ScriptWords& words, const scripting::Command& command) {
    const std::span<const Value> args = command.args;
    sim::CampaignOrder o{.script = true};
    Taking take;
    switch (command.function) {
        case Function::tell: {
            o.kind = CampaignOrderKind::message;
            take(o.who, empire_of(words, args[0]));
            o.text = std::get<std::string>(args[1]);
            if (take.fault.empty()) {
                take.fault = text_fault(words.mod, o.text);
            }
            break;
        }
        case Function::set_flag:
            o.kind = CampaignOrderKind::set_flag;
            take(o.index, variable_of(words.mod, args[0], false));
            o.amount = std::get<bool>(args[1]) ? 1 : 0;
            break;
        case Function::add:
            o.kind = CampaignOrderKind::add;
            take(o.index, variable_of(words.mod, args[0], true));
            o.amount = std::get<std::int64_t>(args[1]);
            break;
        case Function::give_money:
            o.kind = CampaignOrderKind::give_money;
            take(o.who, empire_of(words, args[0]));
            o.amount = std::get<std::int64_t>(args[1]);
            break;
        case Function::give_technology:
            o.kind = CampaignOrderKind::give_technology;
            take(o.who, empire_of(words, args[0]));
            take(o.number, number_of(command.function, args[1]));
            if (take.fault.empty() && (o.number == 0 || sim::government_technology(o.number))) {
                take.fault = o.number == 0 ? std::string{"there is no technology 0"}
                                           : std::format(
                                                 "technology {} changes the government of an empire: a mod "
                                                 "cannot give it",
                                                 o.number);
            }
            break;
        case Function::change_relation:
            o.kind = CampaignOrderKind::change_relation;
            take.two(o.who, o.whom, words, args);
            o.amount = std::get<std::int64_t>(args[2]);
            break;
        case Function::give_research:
            o.kind = CampaignOrderKind::give_research;
            take(o.who, empire_of(words, args[0]));
            o.amount = std::get<std::int64_t>(args[1]);
            break;
        case Function::add_people:
            o.kind = CampaignOrderKind::add_people;
            take(o.who, empire_of(words, args[0]));
            planet_of(o, args[1], args[2]);
            o.amount = std::get<std::int64_t>(args[3]);
            break;
        case Function::set_special:
            static_assert(scripting::kPlanetSpecials.size() == sim::kPlanetSpecialCount);
            o.kind = CampaignOrderKind::set_special;
            planet_of(o, args[0], args[1]);
            o.number = static_cast<int>(std::ranges::find(scripting::kPlanetSpecials, std::get<std::string>(args[2])) -
                                        scripting::kPlanetSpecials.begin());
            break;
        default:
            take.fault = "this is no order for a mod";
            break;
    }
    if (!take.fault.empty()) {
        return Unexpected{std::move(take.fault)};
    }
    return o;
}

}  // namespace openmoo2::mods
