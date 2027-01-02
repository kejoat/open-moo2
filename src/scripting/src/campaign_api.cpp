// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of functions for scripts of campaigns and mods and the check of every call against it.
#include "openmoo2/scripting/campaign_api.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/scripting/page.hpp"

namespace openmoo2::scripting {

namespace {

constexpr std::int64_t kMaxNumber = 1'000'000'000;  // as the numbers of a campaign file
constexpr std::int64_t kMaxGameNumber = 999;        // numbers of technologies, leaders and buildings, as in the file

constexpr std::array<std::string_view, 3> kDifficulties{"easy", "normal", "hard"};
constexpr std::array<std::string_view, 3> kGoalStates{"open", "reached", "failed"};
constexpr std::array<std::string_view, 2> kGoalEnds{"reached", "failed"};
constexpr std::array<std::string_view, 5> kTreaties{"none", "non_aggression", "alliance", "trade", "research"};
// What a window may ask about the player's own empire; the record of his turns has all but the last two.
constexpr std::array<std::string_view, 9> kOwnNumbers{
    "income", "production", "research", "food", "population", "command_used", "command_points", "treasury", "colonies"};
constexpr std::span<const std::string_view> kOwnNumbersAt = std::span{kOwnNumbers}.first(7);
constexpr std::array<std::string_view, 6> kColonyNumbers{"population", "most_population", "production",
                                                         "food",       "research",        "income"};
constexpr std::array<std::string_view, 8> kRelations{"none", "non_aggression", "alliance", "peace", "limited_war",
                                                     "war",  "total_war",      "gone"};
constexpr std::array<std::string_view, 3> kDealings{"trade", "research", "spies"};
// What a window may ask of the things that its orders name (#2847).
constexpr std::array<std::string_view, 3> kJobs{"farmers", "workers", "scientists"};
constexpr std::array<std::string_view, 3> kChoiceNumbers{"technology", "cost", "chosen"};
constexpr std::array<std::string_view, 5> kFleetNumbers{"star", "ships", "armed", "settlers", "transports"};
constexpr std::array<std::string_view, 4> kStarNumbers{"colonies", "armed", "explored", "open"};
constexpr std::array<std::string_view, 3> kLeaderNumbers{"level", "governs", "colony"};
// What the rule script of a mod may ask of single things (#2951). A word that a window has, too, means the same there,
// but for colonies and armed of a star: a window counts those of its player, outposts included.
constexpr std::array<std::string_view, 10> kAnyStarNumbers{"colonies", "armed", "owner",    "colour", "size",
                                                           "x",        "y",     "wormhole", "nebula", "guarded"};
constexpr std::array<std::string_view, 7> kPlanetNumbers{"kind",    "climate", "minerals", "size",
                                                         "gravity", "owner",   "outpost"};
constexpr std::array<std::string_view, 7> kAnyColonyNumbers{"population", "most_population", "production", "food",
                                                            "research",   "income",          "morale"};
constexpr std::array<std::string_view, 7> kAnyFleetNumbers{"star",       "ships", "armed", "settlers",
                                                           "transports", "to",    "turns"};
constexpr std::array<std::string_view, 12> kShipNumbers{"star", "to",    "turns",  "fleet",  "kind",     "design",
                                                        "size", "armed", "armour", "shield", "computer", "cost"};
constexpr std::array<std::string_view, 6> kDesignNumbers{"size", "armed", "armour", "shield", "computer", "cost"};
constexpr std::array<std::string_view, 5> kAnyLeaderNumbers{"level", "governs", "star", "ship", "turns"};
constexpr std::array<std::string_view, 4> kTravellerNumbers{"star", "planet", "people", "turns"};

// Short names for the rows of the table.
constexpr Param id(std::string_view name) {
    return {.name = name, .kind = Kind::id};
}
constexpr Param empire(std::string_view name) {
    return {.name = name, .kind = Kind::empire, .min = 1, .max = kMostEmpireNumber};
}
constexpr Param number(std::string_view name, std::int64_t min, std::int64_t max) {
    return {.name = name, .kind = Kind::integer, .min = min, .max = max};
}
constexpr Param one_of(std::string_view name, std::span<const std::string_view> choices) {
    return {.name = name, .kind = Kind::choice, .choices = choices};
}
constexpr Param or_nil(Param param) {
    param.or_nil = true;
    return param;
}
constexpr Param kYesNo{.name = "", .kind = Kind::boolean};
constexpr Param kCount = number("", 0, kMaxNumber);
constexpr Param kSigned = number("", -kMaxNumber, kMaxNumber);

constexpr Param kMaybe = or_nil(kSigned);
constexpr Param kStar = number("star", 0, kMaxGameNumber);      // 0 is no star, but a moment can say it
constexpr Param kPlanet = number("planet", 1, 5);               // its place at the star, from the inside
constexpr Param kListed = number("number", 1, kMaxGameNumber);  // a place in a list of what the player knows
constexpr std::array<Param, 1> kName{id("name")};
constexpr std::array<Param, 1> kOwn{one_of("what", kOwnNumbers)};
constexpr std::array<Param, 2> kOwnAt{one_of("what", kOwnNumbersAt), number("turn", 1, kMaxNumber)};
constexpr std::array<Param, 2> kColony{kListed, one_of("what", kColonyNumbers)};
constexpr std::array<Param, 1> kInList{kListed};
constexpr std::array<Param, 2> kDealing{kListed, one_of("what", kDealings)};
constexpr std::array<Param, 3> kShow{empire("who"), id("name"), number("number", -kMaxNumber, kMaxNumber)};
constexpr std::array<Param, 1> kShownNumber{or_nil(number("number", -kMaxNumber, kMaxNumber))};
constexpr std::array<Param, 1> kOwnOrMet{number("number", 0, kMaxGameNumber)};
constexpr std::array<Param, 3> kBar{Param{.name = "text", .kind = Kind::text_key},
                                    or_nil(number("value", -kMaxNumber, kMaxNumber)), number("most", 1, kMaxNumber)};
constexpr Param kListedColony = number("colony", 1, kMaxGameNumber);
constexpr Param kItem = number("item", 1, kMaxGameNumber);
constexpr Param kPlace = number("place", 1, 7);  // of a building list
constexpr std::array<Param, 1> kOneColony{kListedColony};
constexpr std::array<Param, 2> kColonyItem{kListedColony, kItem};
constexpr std::array<Param, 2> kColonyBuilding{kListedColony, number("building", 1, kMaxGameNumber)};
constexpr std::array<Param, 2> kColonyPlace{kListedColony, kPlace};
constexpr std::array<Param, 2> kColonyJob{kListedColony, one_of("job", kJobs)};
constexpr std::array<Param, 2> kAskChoice{kListed, one_of("what", kChoiceNumbers)};
constexpr std::array<Param, 2> kAskFleet{kListed, one_of("what", kFleetNumbers)};
constexpr std::array<Param, 2> kAskStar{kListed, one_of("what", kStarNumbers)};
constexpr std::array<Param, 2> kAskLeader{kListed, one_of("what", kLeaderNumbers)};
constexpr std::array<Param, 1> kPercent{number("percent", 0, 50)};
constexpr std::array<Param, 4> kPeople{kListedColony, one_of("from", kJobs), one_of("to", kJobs),
                                       number("count", 1, 42)};
constexpr std::array<Param, 2> kSend{number("fleet", 1, kMaxGameNumber), number("star", 1, kMaxGameNumber)};
constexpr std::array<Param, 2> kPost{number("leader", 1, kMaxGameNumber), number("colony", 0, kMaxGameNumber)};
constexpr std::array<Param, 1> kOneItem{kItem};
constexpr std::array<Param, 3> kButton{Param{.name = "text", .kind = Kind::text_key}, id("name"),
                                       number("number", -kMaxNumber, kMaxNumber)};
constexpr std::array<Param, 1> kVariable{id("variable")};
constexpr std::array<Param, 1> kGoal{id("goal")};
constexpr std::array<Param, 1> kWho{empire("who")};
constexpr std::array<Param, 2> kWhoPlace{empire("who"), id("place")};
constexpr std::array<Param, 2> kWhoNumber{empire("who"), number("number", 0, kMaxGameNumber)};
constexpr std::array<Param, 2> kWhoWhom{empire("who"), empire("whom")};
constexpr std::array<Param, 1> kText{Param{.name = "text", .kind = Kind::text_key}};
constexpr std::array<Param, 2> kEndGoal{id("goal"), one_of("state", kGoalEnds)};
constexpr std::array<Param, 2> kSetFlag{id("variable"), Param{.name = "value", .kind = Kind::boolean}};
constexpr std::array<Param, 2> kAdd{id("variable"), number("amount", -1'000'000, 1'000'000)};
constexpr std::array<Param, 1> kOutcome{id("outcome")};
constexpr std::array<Param, 2> kGiveMoney{empire("who"), number("amount", -1'000'000, 1'000'000)};
constexpr std::array<Param, 3> kGiveBuilding{empire("who"), id("place"), number("number", 0, kMaxGameNumber)};
constexpr std::array<Param, 3> kSetTreaty{empire("who"), empire("whom"), one_of("treaty", kTreaties)};
constexpr std::array<Param, 3> kLockTreaty{empire("who"), empire("whom"), number("turns", 1, 1000)};
constexpr std::array<Param, 2> kTell{empire("who"), Param{.name = "text", .kind = Kind::text_key}};
constexpr std::array<Param, 3> kRelation{empire("who"), empire("whom"), number("amount", -100, 100)};
constexpr std::array<Param, 3> kAsk{empire("who"), Param{.name = "text", .kind = Kind::text_key},
                                    Param{.name = "answers", .kind = Kind::answers}};
constexpr std::array<Param, 2> kRandom{number("from", -kMaxNumber, kMaxNumber), number("to", -kMaxNumber, kMaxNumber)};
constexpr std::array<Param, 2> kGiveResearch{empire("who"), number("points", 1, 1'000'000)};
constexpr std::array<Param, 4> kAddPeople{empire("who"), kStar, kPlanet, number("people", -42, 42)};
constexpr Param kSide = number("who", 0, kMostEmpireNumber);  // 0 = the ships of no empire
constexpr std::array<Param, 2> kAnyStar{kStar, one_of("what", kAnyStarNumbers)};
constexpr std::array<Param, 2> kWhoStar{empire("who"), kStar};
constexpr std::array<Param, 2> kSideStar{kSide, kStar};
constexpr std::array<Param, 2> kStarPlanet{kStar, kPlanet};
constexpr std::array<Param, 3> kAnyPlanet{kStar, kPlanet, one_of("what", kPlanetNumbers)};
constexpr std::array<Param, 3> kAnyColony{kStar, kPlanet, one_of("what", kAnyColonyNumbers)};
constexpr std::array<Param, 3> kWorkersAt{kStar, kPlanet, one_of("job", kJobs)};
constexpr std::array<Param, 4> kPeopleOf{kStar, kPlanet, number("race", 0, kMostEmpireNumber), one_of("job", kJobs)};
constexpr std::array<Param, 3> kBuildingAt{kStar, kPlanet, number("building", 1, kMaxGameNumber)};
constexpr std::array<Param, 3> kItemAt{kStar, kPlanet, kPlace};
constexpr Param kInRow = number("number", 1, kMaxNumber);  // a place in a list that can be longer than 999
constexpr std::array<Param, 1> kSideOnly{kSide};
constexpr std::array<Param, 3> kAnyFleet{kSide, kInRow, one_of("what", kAnyFleetNumbers)};
constexpr std::array<Param, 3> kAnyShip{kSide, kInRow, one_of("what", kShipNumbers)};
constexpr std::array<Param, 3> kDesign{empire("who"), number("number", 1, 5), one_of("what", kDesignNumbers)};
constexpr std::array<Param, 3> kAnyLeader{empire("who"), kInRow, one_of("what", kAnyLeaderNumbers)};
constexpr std::array<Param, 3> kBetween{empire("who"), empire("whom"), one_of("what", kDealings)};
constexpr std::array<Param, 3> kTraveller{empire("who"), kInRow, one_of("what", kTravellerNumbers)};
constexpr std::array<Param, 3> kSetSpecial{kStar, kPlanet, one_of("special", kPlanetSpecials)};

using F = Function;
constexpr For kBoth = For::both, kMods = For::mods, kWindows = For::windows;
// A question of a mod's rule script about a single thing (#2951).
constexpr FunctionInfo look(Function function, std::string_view name, const Param& result,
                            std::span<const Param> params, std::string_view help, std::uint32_t price = kLookPrice) {
    return {.function = function,
            .name = name,
            .result = result,
            .params = params,
            .help = help,
            .scripts = For::mods,
            .since = 4,
            .price = price};
}
constexpr std::array<FunctionInfo, kFunctionCount> kFunctions{{
    {F::turn, "turn", false, kCount, {}, "number of the turn, from 1", For::all},
    {F::map, "map", false, id(""), {}, "the station of the map that is played"},
    {F::difficulty, "difficulty", false, one_of("", kDifficulties), {}, "difficulty of the run"},
    {F::flag, "flag", false, kYesNo, kVariable, "a flag of the campaign or mod", kBoth},
    {F::counter, "counter", false, kSigned, kVariable, "a counter of the campaign or mod", kBoth},
    {F::goal_state, "goal_state", false, one_of("", kGoalStates), kGoal, "state of a goal"},
    {F::eliminated, "eliminated", false, kYesNo, kWho, "the empire is out of the game", kBoth},
    {F::treasury, "treasury", false, kSigned, kWho, "BC in store", kBoth},
    {F::income, "income", false, kSigned, kWho, "BC per turn", kBoth},
    {F::colonies, "colonies", false, kCount, kWho, "number of colonies", kBoth},
    {F::population, "population", false, kCount, kWho, "population of all colonies", kBoth},
    {F::systems, "systems", false, kCount, kWho, "systems under control", kBoth},
    {F::fleet_strength, "fleet_strength", false, kCount, kWho, "sum of the ship strengths", kBoth},
    {F::owns_star, "owns_star", false, kYesNo, kWhoPlace, "the place is under the empire's control"},
    {F::explored, "explored", false, kYesNo, kWhoPlace, "the empire has seen the place"},
    {F::ships_at, "ships_at", false, kCount, kWhoPlace, "ships in orbit of the place"},
    {F::buildings, "buildings", false, kCount, kWhoNumber, "colonies with this building", kBoth},
    {F::has_technology, "has_technology", false, kYesNo, kWhoNumber, "the technology is known", kBoth},
    {F::has_leader, "has_leader", false, kYesNo, kWhoNumber, "the leader serves the empire"},
    {F::in_contact, "in_contact", false, kYesNo, kWhoWhom, "the two empires know each other", kBoth},
    {F::at_war, "at_war", false, kYesNo, kWhoWhom, "the two empires are at war", kBoth},
    {F::treaty, "treaty", false, one_of("", kTreaties), kWhoWhom, "treaty between the two empires", kBoth},
    {F::empires, "empires", false, kCount, {}, "how many empires the game began with", kMods},
    {F::person, "person", false, kYesNo, kWho, "a person plays the empire, not the computer", kMods},
    {F::shown, "shown", false, kMaybe, kName, "the number that main.lua has shown last with act.show", kWindows},
    {F::own, "own", false, kMaybe, kOwn, "of the player's own empire now", kWindows},
    {F::own_at, "own_at", false, kMaybe, kOwnAt, "the same at the start of an earlier turn", kWindows},
    {F::colony, "colony", false, kMaybe, kColony, "of a colony in the list of his own", kWindows},
    {F::met_empires, "met_empires", false, kCount, {}, "how many empires are in the list of those he knows", kWindows},
    {F::relation, "relation", false, or_nil(one_of("", kRelations)), kInList,
     "how an empire of that list stands to him", kWindows},
    {F::dealings, "dealings", false, kMaybe, kDealing, "BC or RP a turn of a treaty, or his spies there", kWindows},
    {F::random, "random", false, kSigned, kRandom, "throws the dice of this mod: from `from` to `to`, both included",
     kMods, false, 3},
    {F::message, "message", true, kYesNo, kText, "shows a text of the campaign"},
    {F::show_goal, "show_goal", true, kYesNo, kGoal, "reveals a hidden goal"},
    {F::end_goal, "end_goal", true, kYesNo, kEndGoal, "ends a goal"},
    {F::set_flag, "set_flag", true, kYesNo, kSetFlag, "sets a flag", kBoth},
    {F::add, "add", true, kYesNo, kAdd, "adds to a counter", kBoth},
    {F::end_map, "end_map", true, kYesNo, kOutcome, "ends the map"},
    {F::give_money, "give_money", true, kYesNo, kGiveMoney, "gives BC, or takes them", kBoth},
    {F::give_technology, "give_technology", true, kYesNo, kWhoNumber, "gives a technology", kBoth},
    {F::give_leader, "give_leader", true, kYesNo, kWhoNumber, "gives a leader"},
    {F::give_building, "give_building", true, kYesNo, kGiveBuilding, "gives a building"},
    {F::reveal_star, "reveal_star", true, kYesNo, kWhoPlace, "marks a place as explored"},
    {F::set_treaty, "set_treaty", true, kYesNo, kSetTreaty, "sets the treaty of two empires"},
    {F::lock_treaty, "lock_treaty", true, kYesNo, kLockTreaty, "nobody can end treaty or war for some turns"},
    {F::declare_war, "declare_war", true, kYesNo, kWhoWhom, "starts a war"},
    {F::change_relation, "change_relation", true, kYesNo, kRelation, "changes what the two think of each other", kBoth},
    {F::tell, "tell", true, kYesNo, kTell, "shows a text of the mod to the person who plays the empire", kMods},
    {F::show, "show", true, kYesNo, kShow, "notes a number that window.lua may show to that person", kMods, false, 2},
    {F::give_research, "give_research", true, kYesNo, kGiveResearch, "gives RP for the field the empire works on",
     kMods, false, 3},
    {F::add_people, "add_people", true, kYesNo, kAddPeople,
     "lets people settle in a colony of the empire, or takes them, but never the last one", kMods, false, 3},
    {F::set_special, "set_special", true, kYesNo, kSetSpecial, "changes what a planet has", kMods, false, 3},
    {F::ask, "ask", true, kYesNo, kAsk,
     "asks the person who plays the empire; what he answers comes at the end of the next turn as `answered`", kMods,
     false, 3},
    {F::heading, "heading", true, kYesNo, kText, "begins a part: a heading", kWindows, true},
    {F::text, "text", true, kYesNo, kText, "begins a part: some sentences", kWindows, true},
    {F::table, "table", true, kYesNo, {}, "begins a part: a table", kWindows, true},
    {F::column, "column", true, kYesNo, kText, "names the next column of the table", kWindows, true},
    {F::row, "row", true, kYesNo, {}, "begins a row of the table", kWindows, true},
    {F::bar, "bar", true, kYesNo, kBar, "begins a part: a bar with its text, full at `most`", kWindows, true},
    {F::number, "number", true, kYesNo, kShownNumber,
     "a number for the next place of the text or cell of the row; nil is a dash", kWindows, true},
    {F::word, "word", true, kYesNo, kText, "a text of the mod there", kWindows, true},
    {F::empire_name, "empire_name", true, kYesNo, kOwnOrMet, "the name of an empire there, 0 = his own", kWindows,
     true},
    {F::colony_name, "colony_name", true, kYesNo, kInList, "the name of one of his colonies there", kWindows, true},
    {F::tax_now, "tax", false, kCount, {}, "his tax rate in percent", kWindows, false, 3},
    {F::choices, "choices", false, kCount, {}, "how many lines his list of research targets has", kWindows, false, 3},
    {F::choice, "choice", false, kMaybe, kAskChoice, "of a line of that list; chosen: 1 = the target now", kWindows,
     false, 3},
    {F::item, "item", false, kMaybe, kColonyPlace, "what stands in the building list of a colony", kWindows, false, 3},
    {F::can_build, "can_build", false, kYesNo, kColonyItem, "the colony can build it now", kWindows, false, 3},
    {F::has_building, "has_building", false, kYesNo, kColonyBuilding, "the building stands there", kWindows, false, 3},
    {F::price, "price", false, kMaybe, kOneColony, "BC to buy the first item; nil = it cannot be bought now", kWindows,
     false, 3},
    {F::people_at, "people", false, kMaybe, kColonyJob, "how many colonists do this work", kWindows, false, 3},
    {F::fleets, "fleets", false, kCount, {}, "how many fleets of his are in orbit of a star", kWindows, false, 3},
    {F::fleet, "fleet", false, kMaybe, kAskFleet, "of one of them", kWindows, false, 3},
    {F::stars, "stars", false, kCount, {}, "how many stars he knows by name", kWindows, false, 3},
    {F::star, "star", false, kMaybe, kAskStar,
     "his colonies and armed ships there; explored, and open for act.send: 1 = yes", kWindows, false, 3},
    {F::leaders, "leaders", false, kCount, {}, "how many leaders serve him", kWindows, false, 3},
    {F::leader, "leader", false, kMaybe, kAskLeader,
     "of one of them; governs: 1 = colonies, 0 = ships; colony: where he governs, 0 = in the pool", kWindows, false, 3},
    {F::tax, "tax", true, kYesNo, kPercent, "sets the tax rate, in tens", kWindows, false, 3},
    {F::research, "research", true, kYesNo, kInList, "the next research target, a line of game.choices", kWindows,
     false, 3},
    {F::build, "build", true, kYesNo, kColonyItem, "puts an item at the end of a building list", kWindows, false, 3},
    {F::unbuild, "unbuild", true, kYesNo, kColonyPlace, "takes an item out of a building list", kWindows, false, 3},
    {F::buy, "buy", true, kYesNo, kOneColony, "buys the first item of a building list", kWindows, false, 3},
    {F::people, "people", true, kYesNo, kPeople, "gives colonists another work in their colony", kWindows, false, 3},
    {F::send, "send", true, kYesNo, kSend, "sends a fleet to a star that is open for it", kWindows, false, 3},
    {F::post, "post", true, kYesNo, kPost, "gives a colony leader a colony, 0 = the pool", kWindows, false, 3},
    {F::war, "declare_war", true, kYesNo, kInList, "declares war on an empire he knows", kWindows, false, 3, true},
    {F::scrap, "scrap", true, kYesNo, kInList, "scraps all ships of a fleet", kWindows, false, 3, true},
    {F::sell, "sell", true, kYesNo, kColonyBuilding, "sells a building", kWindows, false, 3, true},
    {F::dismiss, "dismiss", true, kYesNo, kInList, "dismisses a leader", kWindows, false, 3, true},
    {F::button, "button", true, kYesNo, kButton, "begins a part: a button; a press of it is the moment press", kWindows,
     true, 3},
    {F::choice_name, "choice_name", true, kYesNo, kInList, "the name of a line of game.choices there", kWindows, true,
     3},
    {F::item_name, "item_name", true, kYesNo, kOneItem, "the name of an item of a building list there", kWindows, true,
     3},
    {F::star_name, "star_name", true, kYesNo, kInList, "the name of a star there", kWindows, true, 3},
    {F::leader_name, "leader_name", true, kYesNo, kInList, "the name of a leader there", kWindows, true, 3},
    look(F::every_star, "stars", kCount, {}, "how many stars the game has"),
    look(F::any_star, "star", kMaybe, kAnyStar,
         "of a star; colonies: of all empires, without outposts; armed: the armed ships of everybody there, monsters "
         "too; owner: who has more colonies and outposts there than others, 0 = nobody; wormhole: the star at "
         "its other end, 0 = none; "
         "nebula, guarded: 1 = yes"),
    look(F::explored_by, "explored", kYesNo, kWhoStar, "the empire has seen the star"),
    look(F::ships_in_orbit, "ships_at", kCount, kSideStar, "ships in orbit of the star; who 0 = those of no empire"),
    look(F::planet, "planet", kMaybe, kAnyPlanet,
         "of a planet; kind: 1 = asteroids, 2 = gas giant, 3 = a planet to live on; owner: 0 = nobody; outpost: 1 = "
         "yes"),
    look(F::special, "special", or_nil(one_of("", kPlanetFinds)), kStarPlanet, "what a planet has"),
    look(F::colony_at, "colony", kMaybe, kAnyColony, "of a colony; an outpost is none"),
    look(F::workers_at, "people", kMaybe, kWorkersAt, "how many colonists do this work"),
    look(F::people_of, "people_of", kMaybe, kPeopleOf,
         "the same, only of the people of an empire's race; race 0 = natives and androids"),
    look(F::building_at, "has_building", kYesNo, kBuildingAt, "the building stands there"),
    look(F::item_at, "item", kMaybe, kItemAt, "what stands in the building list of a colony"),
    look(F::empire_fleets, "fleets", kCount, kSideOnly,
         "how many fleets an empire has on the map; 0 = those of no empire", kQuestionPrice),
    look(F::empire_fleet, "fleet", kMaybe, kAnyFleet,
         "of one of them; star: 0 = between two stars; to: where it flies, 0 = it stays; turns: until it is there"),
    look(F::empire_ships, "ships", kCount, kSideOnly,
         "how many ships an empire has on the map, without those being built or refitted; 0 = those of no empire",
         kQuestionPrice),
    look(F::empire_ship, "ship", kMaybe, kAnyShip,
         "of one of them; fleet: its place in game.fleet; kind: 0 = warship, 1 = colony ship, 2 = transport, 4 = "
         "outpost ship; design: which of the empire's designs it is, 0 = none"),
    look(F::design, "design", kMaybe, kDesign, "of a design of the empire"),
    look(F::empire_leaders, "leaders", kCount, kWho, "how many leaders serve the empire", kQuestionPrice),
    look(F::empire_leader, "leader", kMaybe, kAnyLeader,
         "of one of them; governs: 1 = colonies, 0 = ships; star: where he is, 0 = nowhere, or on a ship that is "
         "under way or being refitted; ship: his place in game.ship, 0 = none there; turns: until he is there"),
    look(F::leader_serves, "has_leader", kYesNo, kWhoNumber, "the leader serves the empire"),
    look(F::between, "dealings", kSigned, kBetween,
         "BC or RP a turn of a treaty, or the spies of who at whom; the spies of an empire at itself are at home"),
    look(F::travellers, "travellers", kCount, kWho, "how many groups of colonists are on their way", kQuestionPrice),
    look(F::traveller, "traveller", kMaybe, kTraveller, "of one of them: where to, how many, and the turns until then"),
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
static_assert(static_cast<std::size_t>(Function::traveller) + 1 == kFunctionCount);

constexpr bool is_lower(char c) {
    return c >= 'a' && c <= 'z';
}
constexpr bool is_id_char(char c) {
    return is_lower(c) || (c >= '0' && c <= '9') || c == '_';
}

// Parts of letters, digits and _, joined by single dots.
bool valid_text_key(std::string_view text) {
    if (text.empty() || text.size() > kMaxTextKeyLength || text.front() == '.' || text.back() == '.' ||
        text.find("..") != std::string_view::npos) {
        return false;
    }
    return std::ranges::all_of(text, [](char c) { return is_id_char(c) || c == '.'; });
}

// 1 to kMostAnswers keys, none of them twice, and the one for "closed" among them.
bool valid_answers(const Answers& answers) {
    const std::vector<std::string>& keys = answers.keys;
    if (keys.empty() || keys.size() > kMostAnswers || std::ranges::find(keys, answers.closed) == keys.end()) {
        return false;
    }
    for (auto key = keys.begin(); key != keys.end(); ++key) {
        if (!valid_text_key(*key) || std::find(keys.begin(), key, *key) != key) {
            return false;
        }
    }
    return true;
}

std::string_view kind_of(const Value& value) {
    constexpr std::array<std::string_view, 5> kNames{"nil", "a boolean", "a number", "a text", "a table"};
    static_assert(kNames.size() == std::variant_size_v<Value>);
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
std::string expectation(const Param& param, Owner owner) {
    if (param.or_nil) {
        Param known = param;
        known.or_nil = false;
        return expectation(known, owner) + ", or nil";
    }
    switch (param.kind) {
        case Kind::none:
            return "nothing";
        case Kind::boolean:
            return "true or false";
        case Kind::integer:
            return std::format("a whole number from {} to {}", param.min, param.max);
        case Kind::empire:
            if (owner == Owner::window) {
                return "nothing";
            }
            if (owner == Owner::mod) {
                return "the number of an empire, from 1";
            }
            [[fallthrough]];
        case Kind::id:
            return std::format("an id (a-z, 0-9, _, at most {} characters)", kMaxIdLength);
        case Kind::text_key:
            return std::format("a key of a text (at most {} characters)", kMaxTextKeyLength);
        case Kind::choice:
            return "one of " + choices_text(param.choices);
        case Kind::answers:
            return std::format(
                "a table of 1 to {} keys of texts, each another one, and `closed` = the one of them that counts when "
                "he "
                "closes the box",
                kMostAnswers);
    }
    return "?";
}

bool matches(const Param& param, const Value& value, Owner owner) {
    if (param.or_nil && std::holds_alternative<std::monostate>(value)) {
        return true;
    }
    const auto* number_value = std::get_if<std::int64_t>(&value);
    const auto* text = std::get_if<std::string>(&value);
    switch (param.kind) {
        case Kind::none:
            return std::holds_alternative<std::monostate>(value);
        case Kind::boolean:
            return std::holds_alternative<bool>(value);
        case Kind::integer:
            return number_value != nullptr && *number_value >= param.min && *number_value <= param.max;
        case Kind::empire:
            if (owner == Owner::window) {
                return false;
            }
            if (owner == Owner::mod) {
                return number_value != nullptr && *number_value >= param.min && *number_value <= param.max;
            }
            [[fallthrough]];
        case Kind::id:
            return text != nullptr && is_id(*text);
        case Kind::text_key:
            return text != nullptr && valid_text_key(*text);
        case Kind::choice:
            return text != nullptr && std::ranges::find(param.choices, *text) != param.choices.end();
        case Kind::answers:
            return std::holds_alternative<Answers>(value) && valid_answers(std::get<Answers>(value));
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
    if (const auto* answers = std::get_if<Answers>(&value)) {
        std::string out;
        for (const std::string& key : answers->keys) {
            out += std::format("'{}', ", log::untrusted(key, 60));
        }
        return std::format("{{{}closed = '{}'}}", out, log::untrusted(answers->closed, 60));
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
    return std::format("{}.{}", table_of(row), row.name);
}

}  // namespace

bool is_id(std::string_view text) noexcept {
    return !text.empty() && text.size() <= kMaxIdLength && is_lower(text.front()) &&
           std::ranges::all_of(text, is_id_char);
}

std::string_view table_of(const FunctionInfo& row) noexcept {
    return row.part ? "page" : row.command ? "act" : "game";
}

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
        case Event::page:
            return "page";
        case Event::panel:
            return "panel";
        case Event::answered:
            return "answered";
        case Event::colony_founded:
            return "colony_founded";
        case Event::colony_lost:
            return "colony_lost";
        case Event::technology_known:
            return "technology_known";
        case Event::battle_fought:
            return "battle_fought";
        case Event::press:
            return "press";
        case Event::my_turn:
            return "my_turn";
    }
    return "?";
}

bool has_event(Owner owner, Event event) noexcept {
    return has_event(owner, event, newest_version(owner));
}

bool has_event(Owner owner, Event event, int version) noexcept {
    constexpr int kSinceHappenings = 3;
    switch (event) {
        case Event::turn_start:
        case Event::turn_end:
            return includes(For::both, owner);
        case Event::battle_start:
        case Event::battle_round:
        case Event::goal_reached:
            return includes(For::campaigns, owner);
        case Event::page:
        case Event::panel:
        case Event::press:
        case Event::my_turn:
            return includes(For::windows, owner);
        case Event::answered:
            return includes(For::mods, owner) && version >= info(Function::ask).since;
        case Event::colony_founded:
        case Event::colony_lost:
        case Event::technology_known:
        case Event::battle_fought:
            return includes(For::mods, owner) && version >= kSinceHappenings;
    }
    return false;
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

std::string_view ApiSession::order_out_of_place(const FunctionInfo& row) const noexcept {
    if (commands_.size() >= kMaxCommands) {
        return "too many orders at once";
    }
    if (!commands_.empty() && info(commands_.front().function).binds) {
        return "an order that binds stands alone";
    }
    if (row.binds && orders_ != OrderMoment::press) {
        return "an order that binds needs a press";
    }
    return row.binds && !commands_.empty() ? "an order that binds stands alone" : std::string_view{};
}

Expected<Value, std::string> ApiSession::call(Function function, std::span<const Value> args) {
    refused_.clear();
    const FunctionInfo& row = info(function);
    if (!row.is_for(owner_, version_)) {  // the room does not even show it
        return Unexpected{std::format("{} is not for such a script", full_name(row))};
    }
    if (args.size() != row.params.size()) {
        return Unexpected{
            std::format("{}: {} arguments expected, got {}", full_name(row), row.params.size(), args.size())};
    }
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Param& param = row.params[i];
        if (!matches(param, args[i], owner_)) {
            return Unexpected{std::format("{}: '{}' must be {}, got {} ({})", full_name(row), param.name,
                                          expectation(param, owner_), shown(args[i]), kind_of(args[i]))};
        }
    }

    if (!row.command) {
        Expected<Value, std::string> answer = access_.ask(function, args);
        if (!answer) {
            note(row, answer.error());
            return Unexpected{std::format("{}: the game has no answer to ({})", full_name(row), shown(args))};
        }
        if (!matches(row.result, *answer, owner_)) {
            // A mistake of the game, not of the script: never handed on as if it were true.
            note(row, shown(*answer));
            return Unexpected{std::format("{}: the game gave no valid answer", full_name(row))};
        }
        return answer;
    }

    if (row.part) {
        // A name that the mod does not have or a number outside of a list is a mistake, as in a question.
        std::string why;
        if (page_ == nullptr) {
            why = "there is no window";
        } else if (const std::string wrong =
                       access_.refusal({.function = function, .args = {args.begin(), args.end()}});
                   !wrong.empty()) {
            note(row, wrong);
            why = std::format("{} ({})", wrong, shown(args));  // only a window has parts, and it knows all this itself
        } else {
            why = page_->add(function, args);
        }
        return why.empty() ? Expected<Value, std::string>{Value{true}}
                           : Unexpected{std::format("{}: {}", full_name(row), why)};
    }

    if (owner_ == Owner::window) {
        if (!orders_) {  // while it is filled: looking changes nothing
            return Unexpected{
                std::format("{}: orders are given only in the moments press and my_turn", full_name(row))};
        }
        if (const std::string_view why = order_out_of_place(row); !why.empty()) {
            refused_ = why;
            return Value{false};
        }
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
    const bool words = function == Function::message || function == Function::tell;
    if (commands_.size() >= commands_left_) {
        refused_ = "too many commands in this turn";
    } else if (function == Function::tell && messages_ >= kMaxModMessages) {
        refused_ = "too many messages in this event";
    } else if (function == Function::ask && questions_ >= kMaxModQuestions) {
        refused_ = "too many questions in this turn";
    } else if (words && messages_ >= messages_left_) {
        refused_ = "too many messages in this turn";
    } else if (const std::string why = access_.refusal(command); !why.empty()) {
        note(row, why);
        refused_ = "the game refuses it now";
    }
    if (!refused_.empty()) {
        return Value{false};
    }
    messages_ += words ? std::size_t{1} : std::size_t{0};
    questions_ += function == Function::ask ? std::size_t{1} : std::size_t{0};
    map_ends_ = function == Function::end_map;
    commands_.push_back(std::move(command));
    return Value{true};
}

std::string functions_markdown(Owner owner) {
    // Questions, orders, parts of a window; a kind of script without one of them has no table for it.
    constexpr std::array<std::string_view, 3> kHeads{"| Question | Arguments | Answer |\n|---|---|---|\n",
                                                     "| Command | Arguments | What it does |\n|---|---|---|\n",
                                                     "| Part | Arguments | What it does |\n|---|---|---|\n"};
    constexpr std::array<std::string_view, 3> kTables{"game", "act", "page"};
    std::string out;
    for (std::size_t group = 0; group < kTables.size(); ++group) {
        std::string lines;
        for (const FunctionInfo& row : kFunctions) {
            if (table_of(row) != kTables.at(group) || !row.is_for(owner)) {
                continue;
            }
            std::string names;
            std::string rules;
            for (const Param& param : row.params) {
                names += (names.empty() ? "" : ", ") + std::string(param.name);
                if (param.kind != Kind::id && param.kind != Kind::empire) {
                    rules += (rules.empty() ? "" : "; ") + std::format("{}: {}", param.name, expectation(param, owner));
                }
            }
            lines += std::format("| `{}({})` | {} | {}{} |\n", full_name(row), names, rules, row.help,
                                 row.command ? "" : std::format(": {}", expectation(row.result, owner)));
        }
        if (!lines.empty()) {
            out += (out.empty() ? "" : "\n") + std::string{kHeads.at(group)} + lines;
        }
    }
    return out;
}

}  // namespace openmoo2::scripting
