// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Names and numbers of a script turned into those of the simulation (script_names.hpp).
#include "script_names.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/campaign/run.hpp"

namespace openmoo2::campaign {
namespace {

using scripting::Function;
using scripting::Value;
using sim::CampaignOrderKind;
using sim::ConditionKind;

constexpr int kLastBuilding = 48, kLastTechnology = 211, kLastLeader = 66;  // as in the file of a campaign

template <class T>
int index_of(const std::vector<T>& list, std::string_view id) noexcept {
    const auto found = std::ranges::find(list, id, &T::id);
    return found == list.end() ? -1 : static_cast<int>(found - list.begin());
}

// An argument whose kind the closed room has checked already.
const std::string& text(std::span<const Value> args, std::size_t i) {
    return std::get<std::string>(args[i]);
}
std::int64_t whole(std::span<const Value> args, std::size_t i) {
    return std::get<std::int64_t>(args[i]);
}

sim::TreatyKind treaty(std::string_view name) {
    return name == "alliance"         ? sim::TreatyKind::alliance
           : name == "non_aggression" ? sim::TreatyKind::non_aggression
           : name == "trade"          ? sim::TreatyKind::trade
           : name == "research"       ? sim::TreatyKind::research
                                      : sim::TreatyKind::none;
}

}  // namespace

Named<int> ScriptNames::empire(std::string_view id) const {
    const int found = empire_number(station.map, id);
    if (found < 0) {
        return Unexpected{BothWords{std::format("there is no empire {} on the map {}", id, station.id),
                                    std::format("auf der Karte {} gibt es kein Reich {}", station.id, id)}};
    }
    return found;
}

Named<int> ScriptNames::star(std::string_view place) const {
    const int found = place_star(station.map, place);
    if (found < 0) {
        return Unexpected{BothWords{std::format("there is no place {} on the map {}", place, station.id),
                                    std::format("auf der Karte {} gibt es keinen Ort {}", station.id, place)}};
    }
    return found;
}

Named<int> ScriptNames::goal(std::string_view id) const {
    const int found = index_of(station.map.goals, id);
    if (found < 0 && std::ranges::find(station.map.left_out_goals, id) == station.map.left_out_goals.end()) {
        return Unexpected{BothWords{std::format("there is no goal {} on the map {}", id, station.id),
                                    std::format("auf der Karte {} gibt es kein Ziel {}", station.id, id)}};
    }
    return found;
}

Named<int> ScriptNames::variable(std::string_view id, bool counter) const {
    const int found = index_of(package.campaign.variables, id);
    if (found < 0) {
        return Unexpected{BothWords{std::format("the campaign has no variable {}", id),
                                    std::format("die Kampagne hat keine Variable {}", id)}};
    }
    if (package.campaign.variables[static_cast<std::size_t>(found)].counter != counter) {
        return Unexpected{BothWords{
            std::format("the variable {} is a {}, not a {}", id, counter ? "flag" : "counter",
                        counter ? "counter" : "flag"),
            std::format("die Variable {} ist ein {}, kein {}", id, counter ? "Schalter (flag)" : "Zähler (counter)",
                        counter ? "Zähler (counter)" : "Schalter (flag)")}};
    }
    return found;
}

Named<int> ScriptNames::number(Function function, std::int64_t number) const {
    struct Row {
        std::string_view en, de;
        int first, last;
    };
    const bool building = function == Function::buildings || function == Function::give_building;
    const bool leader = function == Function::has_leader || function == Function::give_leader;
    const Row row = building ? Row{"building", "Gebäude", 1, kLastBuilding}
                    : leader ? Row{"leader", "Anführer", 0, kLastLeader}
                             : Row{"technology", "Technologie", 1, kLastTechnology};
    if (number < row.first || number > row.last) {
        return Unexpected{BothWords{
            std::format("there is no {} {}: the numbers go from {} to {}", row.en, number, row.first, row.last),
            std::format("{} {} gibt es nicht: Die Nummern gehen von {} bis {}", row.de, number, row.first, row.last)}};
    }
    if (function == Function::give_building && !sim::building_stays(static_cast<int>(number))) {
        return Unexpected{BothWords{
            std::format("building {} changes the planet and is used up, so it cannot be given", number),
            std::format("Gebäude {} verändert den Planeten und ist dann weg, es lässt sich nicht schenken", number)}};
    }
    return static_cast<int>(number);
}

Named<sim::MissionCondition> condition_of(const ScriptNames& names, Function question, std::span<const Value> args) {
    sim::MissionCondition c;
    BothWords fault;
    const auto take = [&fault](int& to, Named<int> found) {
        if (found) {
            to = *found;
        } else if (fault.en.empty()) {
            fault = std::move(found).error();
        }
    };
    const auto who = [&] { take(c.who, names.empire(text(args, 0))); };
    const auto who_whom = [&](ConditionKind kind) {
        c.kind = kind;
        who();
        take(c.whom, names.empire(text(args, 1)));
        if (text(args, 0) == text(args, 1) && fault.en.empty()) {
            fault = {std::format("both empires are {}", text(args, 0)),
                     std::format("beide Reiche sind {}", text(args, 0))};
        }
    };
    const auto who_place = [&](ConditionKind kind) {
        c.kind = kind;
        who();
        take(c.star, names.star(text(args, 1)));
    };
    const auto who_number = [&](ConditionKind kind) {
        c.kind = kind;
        who();
        take(c.number, names.number(question, whole(args, 1)));
    };
    const auto of_empire = [&](ConditionKind kind) {
        c.kind = kind;
        who();
    };
    switch (question) {
        case Function::flag:
            c.kind = ConditionKind::flag;
            take(c.index, names.variable(text(args, 0), false));
            break;
        case Function::counter:
            c.kind = ConditionKind::counter;
            take(c.index, names.variable(text(args, 0), true));
            break;
        case Function::goal_state:
            c.kind = ConditionKind::goal;
            take(c.index, names.goal(text(args, 0)));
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
        case Function::owns_star:
            who_place(ConditionKind::owns_star);
            break;
        case Function::explored:
            who_place(ConditionKind::explored);
            break;
        case Function::ships_at:
            who_place(ConditionKind::ships_at);
            break;
        case Function::buildings:
            who_number(ConditionKind::building);
            break;
        case Function::has_technology:
            who_number(ConditionKind::technology);
            break;
        case Function::has_leader:
            who_number(ConditionKind::leader);
            break;
        case Function::in_contact:
            who_whom(ConditionKind::contact);
            break;
        case Function::at_war:
            who_whom(ConditionKind::war);
            break;
        case Function::treaty:
            who_whom(ConditionKind::treaty);
            break;
        default:
            fault = {"this is no question about the game", "das ist keine Frage an das Spiel"};
            break;
    }
    return fault.en.empty() ? Named<sim::MissionCondition>{std::move(c)} : Unexpected{std::move(fault)};
}

Named<sim::CampaignOrder> order_of(const ScriptNames& names, const scripting::Command& command) {
    const std::span<const Value> args = command.args;
    sim::CampaignOrder o;
    BothWords fault;
    const auto take = [&fault](int& to, Named<int> found) {
        if (found) {
            to = *found;
        } else if (fault.en.empty()) {
            fault = std::move(found).error();
        }
    };
    const auto goal = [&](CampaignOrderKind kind) {
        o.kind = kind;
        take(o.index, names.goal(text(args, 0)));  // -1 is refused as a goal that is not there
    };
    const auto who = [&](CampaignOrderKind kind) {
        o.kind = kind;
        take(o.who, names.empire(text(args, 0)));
    };
    const auto who_whom = [&](CampaignOrderKind kind) {
        who(kind);
        take(o.whom, names.empire(text(args, 1)));
        if (text(args, 0) == text(args, 1) && fault.en.empty()) {
            fault = {std::format("both empires are {}", text(args, 0)),
                     std::format("beide Reiche sind {}", text(args, 0))};
        }
    };
    switch (command.function) {
        case Function::message: {
            o.kind = CampaignOrderKind::message;
            o.text = text(args, 0);
            o.script = true;
            const std::string& language = names.package.campaign.default_language;
            if (!names.package.texts.has(o.text, language)) {
                fault = {std::format("there is no text {} in text/{}.json", o.text, language),
                         std::format("in text/{}.json gibt es keinen Text {}", language, o.text)};
            }
            break;
        }
        case Function::show_goal:
            goal(CampaignOrderKind::show_goal);
            break;
        case Function::end_goal:
            goal(CampaignOrderKind::end_goal);
            o.state = text(args, 1) == "failed" ? sim::GoalState::failed : sim::GoalState::reached;
            break;
        case Function::set_flag:
            o.kind = CampaignOrderKind::set_flag;
            take(o.index, names.variable(text(args, 0), false));
            o.amount = std::get<bool>(args[1]) ? 1 : 0;
            break;
        case Function::add:
            o.kind = CampaignOrderKind::add;
            take(o.index, names.variable(text(args, 0), true));
            o.amount = whole(args, 1);
            break;
        case Function::end_map:
            o.kind = CampaignOrderKind::end_map;
            o.text = text(args, 0);
            // The flags at the end of the map are not known yet: only a way that hangs on none of them counts.
            if (o.text != sim::kMissionLost && std::ranges::none_of(names.station.links, [&o](const Link& l) {
                    return (l.on.empty() || l.on == o.text) && !asks_story(l.when);
                })) {
                fault = {
                    std::format("no link of the map {} says where the result {} leads", names.station.id, o.text),
                    std::format("kein Weg der Karte {} sagt, wohin das Ergebnis {} führt", names.station.id, o.text)};
            }
            break;
        case Function::give_money:
            who(CampaignOrderKind::give_money);
            o.amount = whole(args, 1);
            break;
        case Function::give_technology:
            who(CampaignOrderKind::give_technology);
            take(o.number, names.number(command.function, whole(args, 1)));
            break;
        case Function::give_leader:
            who(CampaignOrderKind::give_leader);
            take(o.number, names.number(command.function, whole(args, 1)));
            break;
        case Function::give_building:
            who(CampaignOrderKind::give_building);
            take(o.star, names.star(text(args, 1)));
            take(o.number, names.number(command.function, whole(args, 2)));
            break;
        case Function::reveal_star:
            who(CampaignOrderKind::reveal_star);
            take(o.star, names.star(text(args, 1)));
            break;
        case Function::set_treaty:
            who_whom(CampaignOrderKind::set_treaty);
            o.treaty = treaty(text(args, 2));
            break;
        case Function::lock_treaty:
            who_whom(CampaignOrderKind::lock_treaty);
            o.amount = whole(args, 2);
            break;
        case Function::declare_war:
            who_whom(CampaignOrderKind::declare_war);
            break;
        case Function::change_relation:
            who_whom(CampaignOrderKind::change_relation);
            o.amount = whole(args, 2);
            break;
        default:
            fault = {"this is no order", "das ist kein Befehl"};
            break;
    }
    return fault.en.empty() ? Named<sim::CampaignOrder>{std::move(o)} : Unexpected{std::move(fault)};
}

}  // namespace openmoo2::campaign
