// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Goals, failures and events of a campaign map: the conditions, the orders and their evaluation (mission.hpp).
#include "openmoo2/sim/mission.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <set>

#include "mission_orders.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

// Offsets in the records (docs/re/formats/save.md).
constexpr int kEliminated = 0x24, kTreasury = 0x32, kNetBc = 0xB2, kTechState = 0x117, kTechKnown = 3,
              kTechnologies = 212;
constexpr int kBeatGuardian = 0x1EF, kBeatInvaders = 0x1F0, kWonCouncil = 0x1F1;
constexpr int kContact = 0x584, kTreaty = 0x627, kTrade = 0x62F, kResearch = 0x637;
constexpr int kNonAggression = 1, kAlliance = 2, kFirstWar = 4;  // treaty states; 4 and above are wars
constexpr int kColonyOwner = 0, kColonyPlanet = 2, kColonyOutpost = 6, kColonyPopulation = 0x0A, kColonyFood = 0xE7,
              kColonyFoodUpkeep = 0xEF, kColonyInfantry = 0x130, kColonyTanks = 0x132, kColonyBuildings = 0x136,
              kBuildings = 49;
constexpr int kPlanetStar = 2, kStarExplored = 0x33;
constexpr int kShipHull = 0x10, kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;
constexpr int kModeOrbit = 0, kModeMoving = 1, kModeFree = 5, kModeRetreat = 9;  // from 5 to 8: no ship of the map
constexpr int kLeaderStatus = 0x39, kLeaderEmployer = 0x3A, kIdle = 0, kOnDuty = 1;
constexpr std::int64_t kStartStardate = 35000;

bool is_empire(const TurnState& game, int empire) noexcept {
    return empire >= 0 && empire < game.num_players;
}
bool is_star(const TurnState& game, int star) noexcept {
    return star >= 0 && star < game.num_stars;
}
bool plays(const TurnState& game, int empire) {
    return is_empire(game, empire) && game.players.u8(empire, kEliminated) == 0;
}
// The star of a colony, -1 for a record without a planet.
int star_of_colony(const TurnState& game, int colony) {
    const int planet = game.colonies.i16(colony, kColonyPlanet);
    return planet >= 0 && planet < game.planets.count() ? game.planets.u8(planet, kPlanetStar) : -1;
}

// Calls `f(colony)` for every colony and outpost of the empire.
template <class F>
void each_colony(const TurnState& game, int empire, F&& f) {
    for (int c = 0; c < std::min(game.num_colonies, game.colonies.count()); ++c) {
        if (game.colonies.i8(c, kColonyOwner) == empire) {
            f(c);
        }
    }
}

// Calls `f(colony)` for those at the star of the condition, or for all without one.
template <class F>
void each_colony_of(const TurnState& game, const MissionCondition& c, F&& f) {
    each_colony(game, c.who, [&](int colony) {
        if (c.star < 0 || star_of_colony(game, colony) == c.star) {
            f(colony);
        }
    });
}

std::int64_t count_colonies(const TurnState& game, const MissionCondition& c) {
    std::int64_t n = 0;
    each_colony_of(game, c, [&](int colony) { n += game.colonies.u8(colony, kColonyOutpost) == 0 ? 1 : 0; });
    return n;
}

std::int64_t count_people(const TurnState& game, const MissionCondition& c) {
    std::int64_t people = 0;
    each_colony_of(game, c, [&](int colony) { people += game.colonies.u8(colony, kColonyPopulation); });
    return people;
}

std::int64_t count_troops(const TurnState& game, const MissionCondition& c) {
    std::int64_t units = 0;
    each_colony_of(game, c, [&](int colony) {
        units += std::max<int>(game.colonies.i16(colony, kColonyInfantry), 0) +
                 std::max<int>(game.colonies.i16(colony, kColonyTanks), 0);
    });
    return units;
}

// Colonies with the building, or with one of those that do as well.
std::int64_t count_buildings(const TurnState& game, const MissionCondition& c) {
    std::int64_t n = 0;
    each_colony_of(game, c, [&](int colony) {
        const auto stands = [&](int number) {
            return number >= 1 && number < kBuildings && game.colonies.u8(colony, kColonyBuildings + number) != 0;
        };
        n += stands(c.number) || std::ranges::any_of(c.also, stands) ? 1 : 0;
    });
    return n;
}

// The colonies make as much food as is eaten in them; without a colony the empire feeds nobody.
bool feeds_itself(const TurnState& game, int empire) {
    int colonies = 0, short_of_food = 0;
    each_colony(game, empire, [&](int c) {
        if (game.colonies.u8(c, kColonyOutpost) == 0) {
            ++colonies;
            short_of_food += game.colonies.i16(c, kColonyFood) < game.colonies.u8(c, kColonyFoodUpkeep) ? 1 : 0;
        }
    });
    return colonies > 0 && short_of_food == 0;
}

std::int64_t count_technologies(const TurnState& game, int empire) {
    std::int64_t n = 0;
    for (int k = 1; k < kTechnologies; ++k) {
        n += game.players.u8(empire, kTechState + k) == kTechKnown ? 1 : 0;
    }
    return n;
}

}  // namespace

// A monster or the guardian is in orbit of the star.
bool guarded(const TurnState& game, int star) {
    const EmpireLayout& lay = layout_of(game.players);
    for (int s = 0; s < std::min(game.num_ships, game.ships.count()); ++s) {
        const int owner = game.ships.u8(s, kShipOwner);
        if (game.ships.u8(s, kShipMode) == kModeOrbit && game.ships.i16(s, kShipStar) == star &&
            (lay.is(SpecialOwner::guardian, owner) || lay.monster(owner))) {
            return true;
        }
    }
    return false;
}

namespace {

// Ships in orbit of the condition's star, of the whole map, or between two stars.
std::int64_t count_ships(const TurnState& game, const MissionCondition& c) {
    std::int64_t n = 0;
    for (int s = 0; s < std::min(game.num_ships, game.ships.count()); ++s) {
        const int mode = game.ships.u8(s, kShipMode);
        const bool there = c.kind == ConditionKind::ships ? mode < kModeFree || mode == kModeRetreat
                           : c.kind == ConditionKind::ships_moving
                               ? mode == kModeMoving
                               : mode == kModeOrbit && game.ships.i16(s, kShipStar) == c.star;
        const bool here = game.ships.u8(s, kShipOwner) == c.who && there;
        const bool fits = c.hull < 0 || (game.ships.u8(s, kShipKind) == 0 && game.ships.u8(s, kShipHull) >= c.hull);
        n += here && fits ? 1 : 0;
    }
    return n;
}

// Ships of the group that are left; with `at_star` only those in orbit of the condition's star.
std::int64_t count_group(const TurnState& game, const MissionCondition& c, bool at_star) {
    std::int64_t n = 0;
    const int marked = std::min(static_cast<int>(game.ships.marks().size()), game.ships.count());
    for (int s = 0; c.index >= 0 && s < marked; ++s) {
        const bool here = !at_star || (game.ships.u8(s, kShipMode) == 0 && game.ships.i16(s, kShipStar) == c.star);
        n += here && ship_group(game.ships, s) == c.index ? 1 : 0;
    }
    return n;
}

// What the map has counted since its start. A battle one side has won is one the other side has lost.
std::int64_t counted(const MapCounts& counts, const MissionCondition& c) {
    using enum MapCountKind;
    const auto won = [&] { return counts.sum(battle_won, c.who, c.whom, c.star); };
    const auto lost = [&] { return counts.sum(battle_won, c.whom, c.who, c.star); };
    switch (c.kind) {
        case ConditionKind::battle_won:
            return won();
        case ConditionKind::battle_lost:
            return lost();
        case ConditionKind::battle_fought:
            return won() + lost() + counts.sum(battle_drawn, c.who, c.whom, c.star) +
                   counts.sum(battle_drawn, c.whom, c.who, c.star);
        case ConditionKind::ships_lost:
            return counts.sum(ship_lost, c.who, c.whom, -1, c.hull);
        case ConditionKind::ships_destroyed:
            return counts.sum(ship_lost, c.whom, c.who, -1, c.hull);
        case ConditionKind::colonies_lost:
            return counts.sum(colony_lost, c.who, -1);
        case ConditionKind::thefts:
            return counts.sum(theft, c.who, c.whom);
        case ConditionKind::spies_lost:
            return counts.sum(spy_lost, c.who, -1);
        case ConditionKind::spies_caught:
            return counts.sum(spy_caught, c.who, -1);
        case ConditionKind::hungry_turns:
            return counts.sum(hungry_turn, c.who, -1);
        default:
            return 0;
    }
}

bool has_treaty(const TurnState& game, const MissionCondition& c) {
    switch (c.treaty) {
        case TreatyKind::non_aggression:
            return game.players.u8_of(c.who, kTreaty, c.whom) == kNonAggression;
        case TreatyKind::alliance:
            return game.players.u8_of(c.who, kTreaty, c.whom) == kAlliance;
        case TreatyKind::trade:
            return game.players.u8_of(c.who, kTrade, c.whom) != 0;
        case TreatyKind::research:
            return game.players.u8_of(c.who, kResearch, c.whom) != 0;
        case TreatyKind::none:
            break;
    }
    return false;
}

bool serves(const TurnState& game, const MissionCondition& c) {
    if (c.number < 0 || c.number >= game.leaders.count() || game.leaders.i8(c.number, kLeaderEmployer) != c.who) {
        return false;
    }
    const int status = game.leaders.u8(c.number, kLeaderStatus);
    return status == kIdle || status == kOnDuty;
}

template <class T>
const T* entry(const std::vector<T>& list, int index) noexcept {
    return index >= 0 && static_cast<std::size_t>(index) < list.size() ? &list[static_cast<std::size_t>(index)]
                                                                       : nullptr;
}
template <class T>
T* entry(std::vector<T>& list, int index) noexcept {
    return index >= 0 && static_cast<std::size_t>(index) < list.size() ? &list[static_cast<std::size_t>(index)]
                                                                       : nullptr;
}

// Conditions that need an empire, a second one or a star; without a valid one they are false.
bool names_fit(const TurnState& game, const MissionCondition& c) {
    switch (c.kind) {
        case ConditionKind::all:
        case ConditionKind::any:
        case ConditionKind::negation:
        case ConditionKind::some:
        case ConditionKind::turn_reached:
        case ConditionKind::flag:
        case ConditionKind::counter:
        case ConditionKind::goal:
        case ConditionKind::difficulty:
        case ConditionKind::group_alive:
        case ConditionKind::group_lost:
        case ConditionKind::since_event:
        case ConditionKind::since_goal:
        case ConditionKind::since_scene:
            return true;
        case ConditionKind::asked_for:
            return is_empire(game, c.whom);
        case ConditionKind::group_at:
        case ConditionKind::guard_gone:
            return is_star(game, c.star);
        case ConditionKind::owns_star:
        case ConditionKind::ships_at:
        case ConditionKind::explored:
            return is_empire(game, c.who) && is_star(game, c.star);
        case ConditionKind::contact:
        case ConditionKind::treaty:
        case ConditionKind::war:
            return plays(game, c.who) && plays(game, c.whom) && c.who != c.whom;
        default:
            return is_empire(game, c.who);
    }
}

bool holds_at(const TurnState& game, const Mission& mission, const MissionState& state, const MissionCondition& c,
              int level);

// Turns since something happened, -1 = it has not. `when` = its turn, null or below 0 = never.
std::int64_t turns_since(const TurnState& game, const std::int64_t* when) noexcept {
    return when == nullptr || *when < 0 ? -1 : std::max<std::int64_t>(mission_turn(game) - *when, 0);
}
// Keeps the turn in which number `index` happened.
void keep_turn(std::vector<std::int64_t>& turns, int index, std::int64_t turn) {
    const auto at = static_cast<std::size_t>(std::max(index, 0));
    turns.resize(std::max(turns.size(), at + 1), -1);
    turns[at] = turn;
}

// See condition_value().
std::int64_t value_of(const TurnState& game, const Mission& mission, const MissionState& state,
                      const MissionCondition& c, int level) {
    if (level > kMissionLevels || !names_fit(game, c)) {
        return 0;
    }
    const auto part_holds = [&](const MissionCondition& part) {
        return holds_at(game, mission, state, part, level + 1);
    };
    const auto yes = [](bool b) { return std::int64_t{b ? 1 : 0}; };
    switch (c.kind) {
        case ConditionKind::all:
            return yes(!c.parts.empty() && std::ranges::all_of(c.parts, part_holds));
        case ConditionKind::any:
            return yes(std::ranges::any_of(c.parts, part_holds));
        case ConditionKind::negation:
            return yes(c.parts.size() == 1 && !part_holds(c.parts.front()));
        case ConditionKind::some:
            return std::ranges::count_if(c.parts, part_holds);
        case ConditionKind::turn_reached:
            return mission_turn(game);
        case ConditionKind::owns_star:
            return yes(owns_star(game, c.who, c.star));
        case ConditionKind::owns_systems:
            return std::ranges::count(star_owners(game), c.who);
        case ConditionKind::colonies:
            return count_colonies(game, c);
        case ConditionKind::population:
            return count_people(game, c);
        case ConditionKind::building:
            return count_buildings(game, c);
        case ConditionKind::treasury:
            return static_cast<std::int32_t>(game.players.u32(c.who, kTreasury));
        case ConditionKind::income:
            return game.players.i16(c.who, kNetBc);
        case ConditionKind::technology:
            return yes(c.number >= 0 && c.number < kTechnologies &&
                       game.players.u8(c.who, kTechState + c.number) == kTechKnown);
        case ConditionKind::ships_at:
        case ConditionKind::ships:
        case ConditionKind::ships_moving:
            return count_ships(game, c);
        case ConditionKind::troops_at:
            return count_troops(game, c);
        case ConditionKind::technologies: {
            const std::int64_t* start = c.since_start ? entry(state.bases, c.base) : nullptr;
            return count_technologies(game, c.who) - (start == nullptr ? 0 : *start);
        }
        case ConditionKind::self_fed:
            return yes(feeds_itself(game, c.who));
        case ConditionKind::guard_gone:
            return yes(!guarded(game, c.star));
        case ConditionKind::battle_won:
        case ConditionKind::battle_lost:
        case ConditionKind::battle_fought:
        case ConditionKind::ships_lost:
        case ConditionKind::ships_destroyed:
        case ConditionKind::colonies_lost:
        case ConditionKind::thefts:
        case ConditionKind::spies_lost:
        case ConditionKind::spies_caught:
        case ConditionKind::hungry_turns:
            return counted(state.counts, c);
        case ConditionKind::leader:
            return yes(serves(game, c));
        case ConditionKind::contact:
            return yes(game.players.u8_of(c.who, kContact, c.whom) != 0);
        case ConditionKind::treaty:
            return yes(has_treaty(game, c));
        case ConditionKind::war:
            return yes(game.players.u8_of(c.who, kTreaty, c.whom) >= kFirstWar);
        case ConditionKind::eliminated:
            return yes(!plays(game, c.who));
        case ConditionKind::explored:
            return yes(game.stars.mask_has(c.star, kStarExplored, c.who));
        case ConditionKind::won_council:
            return yes(game.players.u8(c.who, kWonCouncil) != 0);
        case ConditionKind::beat_guardian:
            return yes(game.players.u8(c.who, kBeatGuardian) != 0);
        case ConditionKind::beat_invaders:
            return yes(game.players.u8(c.who, kBeatInvaders) != 0);
        case ConditionKind::flag:
        case ConditionKind::counter: {
            const std::int64_t* value = entry(state.variables, c.index);
            return value == nullptr ? 0 : *value;
        }
        case ConditionKind::goal: {
            const GoalProgress* goal = entry(state.goals, c.index);
            return yes(goal != nullptr && goal->state == c.state);
        }
        case ConditionKind::difficulty:
            return yes(mission.difficulty == c.amount);
        case ConditionKind::group_alive:
        case ConditionKind::group_at:
            return count_group(game, c, c.kind == ConditionKind::group_at);
        case ConditionKind::group_lost: {
            const std::int64_t* made = entry(state.groups, c.index);
            return yes(made != nullptr && *made > 0 && count_group(game, c, false) == 0);
        }
        case ConditionKind::since_event: {
            const TriggerProgress* event = entry(state.triggers, c.index);
            return turns_since(game, event != nullptr && event->times > 0 ? &event->last_turn : nullptr);
        }
        case ConditionKind::since_goal:
            return turns_since(game, entry(state.goal_turns, c.index));
        case ConditionKind::since_scene:
            return turns_since(game, entry(state.scene_turns, c.index));
        case ConditionKind::asked_for:
            return yes((state.asked >> static_cast<unsigned>(c.whom) & 1U) != 0);
    }
    return 0;
}

bool holds_at(const TurnState& game, const Mission& mission, const MissionState& state, const MissionCondition& c,
              int level) {
    if (level > kMissionLevels || !names_fit(game, c)) {
        return false;
    }
    const std::int64_t value = value_of(game, mission, state, c, level);
    return counts_up(c.kind) ? value >= condition_amount(state, c) : value != 0;
}

void tell(MissionStep* step, MissionNews news) {
    if (step != nullptr) {
        step->news.push_back(std::move(news));
    }
}

// Carries out a list of orders; refused and dropped ones are logged.
void carry_out(TurnState& game, const Mission& mission, MissionState& state, const std::vector<CampaignOrder>& orders,
               MissionStep& step, std::size_t& done, const TurnRules* rules) {
    for (const CampaignOrder& order : orders) {
        if (done >= kMissionOrdersPerTurn) {
            ++step.dropped;
            continue;
        }
        ++done;
        if (const std::string why = apply_campaign_order(game, mission, state, order, &step, rules); !why.empty()) {
            ++step.refused;
            OPENMOO2_LOG_WARN("sim", "campaign: not carried out in turn {}: {}: {}", mission_turn(game),
                              campaign_order_text(order), why);
        } else if (const MissionGoal* goal = entry(mission.goals, order.index);
                   order.kind == CampaignOrderKind::end_goal && order.state == GoalState::reached && goal != nullptr) {
            // Its own orders follow, however it was reached. A closed goal cannot be ended again, so this ends.
            carry_out(game, mission, state, goal->then, step, done, rules);
        }
    }
}

// See ends_map(); `seen` = the goals looked at, each once.
bool leads_to_end(const Mission& mission, const CampaignOrder& order, std::set<int>& seen) {
    if (order.kind != CampaignOrderKind::end_goal) {
        return order.kind == CampaignOrderKind::end_map;
    }
    const MissionGoal* goal = entry(mission.goals, order.index);
    return order.state == GoalState::reached && goal != nullptr && seen.insert(order.index).second &&
           std::ranges::any_of(goal->then,
                               [&](const CampaignOrder& next) { return leads_to_end(mission, next, seen); });
}

// The events in their order; each at most once per evaluation. Before the first turn (`begins`) an event that ends the
// map waits for the end of that turn: no map is over before the player has seen it.
void run_triggers(TurnState& game, const Mission& mission, MissionState& state, MissionStep& step, std::size_t& done,
                  const TurnRules* rules, bool begins = false) {
    const std::int64_t turn = mission_turn(game);
    for (std::size_t i = 0; i < mission.triggers.size() && i < state.triggers.size(); ++i) {
        const MissionTrigger& trigger = mission.triggers[i];
        TriggerProgress& progress = state.triggers[i];
        const bool may =
            progress.times == 0 || (trigger.repeat_every > 0 && turn - progress.last_turn >= trigger.repeat_every);
        if (!may || !holds(game, mission, state, trigger.when)) {
            continue;
        }
        if (begins && std::ranges::any_of(trigger.then, [&](const CampaignOrder& o) { return ends_map(mission, o); })) {
            OPENMOO2_LOG_DEBUG("sim", "campaign: event {} ends the map, so it waits for the first turn", i);
            continue;
        }
        ++progress.times;
        progress.last_turn = turn;
        OPENMOO2_LOG_DEBUG("sim", "campaign: event {} happens in turn {} (time {})", i, turn, progress.times);
        carry_out(game, mission, state, trigger.then, step, done, rules);
    }
}

// Closes a goal; its own orders follow when it is reached.
void close_goal(const TurnState& game, const Mission& mission, MissionState& state, int index, GoalState result,
                MissionStep* step) {
    GoalProgress& goal = state.goals[static_cast<std::size_t>(index)];
    goal.state = result;
    if (mission.turns_kept && result == GoalState::reached) {
        keep_turn(state.goal_turns, index, mission_turn(game));
    }
    goal.shown = goal.shown || result == GoalState::reached;
    if (goal.shown) {
        tell(step,
             {.kind = result == GoalState::reached ? MissionNews::Kind::goal_reached : MissionNews::Kind::goal_failed,
              .index = index});
    }
}

void judge_goals(TurnState& game, const Mission& mission, MissionState& state, MissionStep& step, std::size_t& done,
                 const TurnRules* rules) {
    const std::int64_t turn = mission_turn(game);
    for (std::size_t i = 0; i < mission.goals.size() && i < state.goals.size(); ++i) {
        const MissionGoal& goal = mission.goals[i];
        GoalProgress& progress = state.goals[i];
        if (progress.state != GoalState::open) {
            continue;
        }
        progress.held = holds(game, mission, state, goal.when) ? progress.held + 1 : 0;
        if (progress.held >= std::max<std::int64_t>(goal.hold_turns, 1)) {
            OPENMOO2_LOG_INFO("sim", "campaign: goal {} reached in turn {}", i, turn);
            close_goal(game, mission, state, static_cast<int>(i), GoalState::reached, &step);
            carry_out(game, mission, state, goal.then, step, done, rules);
        } else if (goal.until_turn > 0 && turn >= goal.until_turn) {
            OPENMOO2_LOG_INFO("sim", "campaign: goal {} missed, turn {} was the last one", i, turn);
            close_goal(game, mission, state, static_cast<int>(i), GoalState::failed, &step);
        }
    }
}

// Whether the map is won: there are required goals and all of them are reached.
bool all_reached(const Mission& mission, const MissionState& state) {
    bool any = false;
    for (std::size_t i = 0; i < mission.goals.size() && i < state.goals.size(); ++i) {
        if (mission.goals[i].required) {
            any = true;
            if (state.goals[i].state != GoalState::reached) {
                return false;
            }
        }
    }
    return any;
}

// The map is won by its goals; with another one open the player may stay, when the author allows it.
void win(const Mission& mission, MissionState& state) {
    state.result = kMissionWon;
    state.play_on = mission.may_play_on && optional_goal_open(mission, state) ? PlayOn::offered : PlayOn::none;
}

// Scenes that ask something and in which somebody speaks who is not in the game any more: nobody waits for an answer.
void drop_gone(const TurnState& game, const Mission& mission, MissionState& state) {
    std::erase_if(state.scenes, [&](const WaitingScene& s) {
        const MissionTalk* talk = question_of(mission, s.scene);
        const bool gone = talk != nullptr && s.reply < 0 && !talk->speakers.empty() &&
                          std::ranges::none_of(talk->speakers, [&](int empire) { return plays(game, empire); });
        if (gone) {
            OPENMOO2_LOG_INFO("sim", "campaign: scene {} is dropped in turn {}, who speaks in it is gone", s.scene,
                              mission_turn(game));
        }
        return gone;
    });
}

// A failure that holds long enough, a required goal that failed, or the end of the human's empire.
bool is_lost(const TurnState& game, const Mission& mission, MissionState& state, UsualEnd usual, MissionStep& step) {
    bool lost = false;
    for (std::size_t i = 0; i < mission.failures.size() && i < state.failures_held.size(); ++i) {
        std::int64_t& held = state.failures_held[i];
        held = holds(game, mission, state, mission.failures[i].when) ? held + 1 : 0;
        if (held >= std::max<std::int64_t>(mission.failures[i].hold_turns, 1)) {
            tell(&step, {.kind = MissionNews::Kind::failure, .index = static_cast<int>(i)});
            lost = true;
        }
    }
    for (std::size_t i = 0; i < mission.goals.size() && i < state.goals.size(); ++i) {
        lost = lost || (mission.goals[i].required && state.goals[i].state == GoalState::failed);
    }
    if (!plays(game, mission.human)) {
        tell(&step, {.kind = MissionNews::Kind::eliminated, .who = mission.human});
        lost = true;
    }
    return lost || (mission.usual_victory_wins && usual == UsualEnd::human_lost);
}

}  // namespace

bool touches_game(CampaignOrderKind kind) noexcept {
    switch (kind) {
        case CampaignOrderKind::message:
        case CampaignOrderKind::show_scene:
        case CampaignOrderKind::show_goal:
        case CampaignOrderKind::set_flag:
        case CampaignOrderKind::add:
        case CampaignOrderKind::end_map:
            return false;
        default:
            return true;
    }
}

std::vector<int> star_owners(const TurnState& game) {
    std::vector<PerEmpire<int>> counts(static_cast<std::size_t>(std::max(game.num_stars, 0)));
    for (int e = 0; e < game.num_players; ++e) {
        each_colony(game, e, [&](int c) {
            if (const int star = star_of_colony(game, c); is_star(game, star)) {
                ++counts[static_cast<std::size_t>(star)][static_cast<std::size_t>(e)];
            }
        });
    }
    std::vector<int> owners;
    owners.reserve(counts.size());
    for (const PerEmpire<int>& at : counts) {
        const auto best = std::ranges::max_element(at);
        const bool alone = *best > 0 && std::ranges::count(at, *best) == 1;
        owners.push_back(alone ? static_cast<int>(best - at.begin()) : -1);
    }
    return owners;
}

std::int64_t fleet_strength(const TurnState& game, int empire) {
    constexpr int kLargestHull = 31;  // far above every hull there is: a made-up record must not shift too far
    std::int64_t sum = 0;
    for (int s = 0; is_empire(game, empire) && s < std::min(game.num_ships, game.ships.count()); ++s) {
        if (game.ships.i8(s, kShipOwner) == empire && game.ships.u8(s, kShipMode) <= 1) {
            sum += std::int64_t{20} << std::min(static_cast<int>(game.ships.u8(s, kShipHull)), kLargestHull);
        }
    }
    return sum;
}

bool ends_map(const Mission& mission, const CampaignOrder& order) {
    std::set<int> seen;
    return leads_to_end(mission, order, seen);
}

std::string campaign_order_fault(const TurnState& game, const Mission& mission, const MissionState& state,
                                 const CampaignOrder& order) {
    switch (order.kind) {
        case CampaignOrderKind::message:
            return order.text.empty() ? "a message without a text" : "";
        case CampaignOrderKind::show_goal:
        case CampaignOrderKind::end_goal: {
            const GoalProgress* goal = entry(state.goals, order.index);
            if (goal == nullptr) {
                return std::format("there is no goal {}", order.index);
            }
            if (goal->state != GoalState::open) {
                return std::format("goal {} is closed already", order.index);
            }
            if (order.kind == CampaignOrderKind::end_goal && order.state == GoalState::open) {
                return std::format("goal {} cannot be ended as open", order.index);
            }
            return {};
        }
        case CampaignOrderKind::set_flag:
        case CampaignOrderKind::add:
            return entry(state.variables, order.index) == nullptr || entry(mission.variables, order.index) == nullptr
                       ? std::format("there is no variable {}", order.index)
                       : std::string{};
        case CampaignOrderKind::end_map:
            if (order.text.empty()) {
                return "the end of the map has no result";
            }
            return state.result.empty() ? "" : "the map has ended already";
        case CampaignOrderKind::give_money:
            return plays(game, order.who) ? std::string{} : std::format("empire {} is not in the game", order.who);
        case CampaignOrderKind::reveal_star:
            return plays(game, order.who) && is_star(game, order.star)
                       ? std::string{}
                       : std::format("empire {} cannot explore star {}", order.who, order.star);
        default:
            return game_order_fault(game, order);
    }
}

std::string carry_out_order(TurnState& game, const Mission& mission, MissionState& state, const CampaignOrder& order,
                            MissionStep& step, const TurnRules* rules) {
    // What an order may change is kept until it is through: a refusal can come late, from one of the game's routines.
    const auto kept = touches_game(order.kind) ? std::make_unique<TurnState>(game) : nullptr;
    MissionState kept_state = state;
    MissionStep kept_step = step;
    const auto take_back = [&] {
        if (kept != nullptr) {
            game = std::move(*kept);
        }
        state = std::move(kept_state);  // without asking for memory, for want of it may be the reason
        step = std::move(kept_step);
    };
    try {
        if (std::string why = apply_campaign_order(game, mission, state, order, &step, rules); !why.empty()) {
            take_back();
            return why;
        }
        if (const MissionGoal* goal = entry(mission.goals, order.index);
            order.kind == CampaignOrderKind::end_goal && order.state == GoalState::reached && goal != nullptr) {
            std::size_t done = 0;
            carry_out(game, mission, state, goal->then, step, done, rules);
        }
    } catch (...) {
        take_back();
        throw;
    }
    return {};
}

void change_variable(const Mission& mission, MissionState& state, const CampaignOrder& order) {
    std::int64_t* value = entry(state.variables, order.index);
    const MissionVariable* limits = entry(mission.variables, order.index);
    if (value != nullptr && limits != nullptr) {
        // Both numbers are at most a thousand million (the reader's limit), so the sum fits.
        const std::int64_t wanted = order.kind == CampaignOrderKind::add ? *value + order.amount : order.amount;
        *value = std::clamp(wanted, limits->min, limits->max);
    }
}

void settle_mission(const Mission& mission, MissionState& state) {
    if (!state.result.empty()) {
        return;
    }
    if (state.play_on == PlayOn::chosen) {
        return;  // evaluate_mission() says when it is over
    }
    if (all_reached(mission, state)) {
        win(mission, state);
        return;
    }
    for (std::size_t i = 0; i < mission.goals.size() && i < state.goals.size(); ++i) {
        if (mission.goals[i].required && state.goals[i].state == GoalState::failed) {
            state.result = kMissionLost;
        }
    }
}

std::int64_t mission_turn(const TurnState& game) noexcept {
    return game.stardate - kStartStardate;
}

bool counts_up(ConditionKind kind) noexcept {
    switch (kind) {
        case ConditionKind::turn_reached:
        case ConditionKind::owns_systems:
        case ConditionKind::colonies:
        case ConditionKind::population:
        case ConditionKind::building:
        case ConditionKind::treasury:
        case ConditionKind::income:
        case ConditionKind::ships_at:
        case ConditionKind::counter:
        case ConditionKind::group_alive:
        case ConditionKind::group_at:
        case ConditionKind::some:
        case ConditionKind::technologies:
        case ConditionKind::ships:
        case ConditionKind::ships_moving:
        case ConditionKind::troops_at:
        case ConditionKind::since_event:
        case ConditionKind::since_goal:
        case ConditionKind::since_scene:
            return true;
        default:
            return counts_from_start(kind);
    }
}

bool counts_from_start(ConditionKind kind) noexcept {
    return kind >= ConditionKind::battle_won && kind <= ConditionKind::hungry_turns;
}

std::int64_t condition_amount(const MissionState& state, const MissionCondition& condition) noexcept {
    if (!condition.of_start) {
        return condition.amount;
    }
    constexpr std::int64_t kWhole = 100;  // per cent
    const std::int64_t* start = entry(state.bases, condition.base);
    // At least one: "twice as many" of nothing is not there from the first turn on.
    return start == nullptr ? 1 : std::max<std::int64_t>((*start * condition.amount + kWhole - 1) / kWhole, 1);
}

bool owns_star(const TurnState& game, int empire, int star) {
    if (!is_star(game, star)) {
        return false;
    }
    return star_owners(game)[static_cast<std::size_t>(star)] == empire;
}

std::int64_t condition_value(const TurnState& game, const Mission& mission, const MissionState& state,
                             const MissionCondition& condition) {
    return value_of(game, mission, state, condition, 1);
}

bool holds(const TurnState& game, const Mission& mission, const MissionState& state,
           const MissionCondition& condition) {
    return holds_at(game, mission, state, condition, 1);
}

MissionState start_mission(const Mission& mission, std::vector<std::int64_t> variables) {
    MissionState state;
    for (const MissionGoal& goal : mission.goals) {
        state.goals.push_back({.shown = !goal.hidden});
    }
    state.failures_held.assign(mission.failures.size(), 0);
    state.triggers.resize(mission.triggers.size());
    state.groups.assign(static_cast<std::size_t>(std::max(mission.groups, 0)), 0);
    state.bases.assign(mission.bases.size(), 0);
    variables.resize(mission.variables.size(), 0);
    for (std::size_t i = 0; i < variables.size(); ++i) {
        variables[i] = std::clamp(variables[i], mission.variables[i].min, mission.variables[i].max);
    }
    state.variables = std::move(variables);
    return state;
}

bool fits_mission(const Mission& mission, const MissionState& state) noexcept {
    if (state.goals.size() != mission.goals.size() || state.failures_held.size() != mission.failures.size() ||
        state.triggers.size() != mission.triggers.size() || state.variables.size() != mission.variables.size() ||
        state.groups.size() != static_cast<std::size_t>(std::max(mission.groups, 0)) ||
        state.bases.size() != mission.bases.size() ||
        (!state.briefed.empty() && state.briefed.size() != mission.variables.size())) {
        return false;
    }
    for (const std::vector<std::int64_t>* values : {&state.variables, &state.briefed}) {
        for (std::size_t i = 0; i < values->size(); ++i) {
            if ((*values)[i] < mission.variables[i].min || (*values)[i] > mission.variables[i].max) {
                return false;
            }
        }
    }
    for (auto s = state.scenes.begin(); s != state.scenes.end(); ++s) {
        if (s->scene < 0 || s->scene >= mission.scenes || s->turn < 0 ||
            std::ranges::find(state.scenes.begin(), s, s->scene, &WaitingScene::scene) != s) {
            return false;
        }
        const MissionTalk* talk = question_of(mission, s->scene);
        const auto answers = static_cast<int>(talk != nullptr ? talk->answers.size() : 0);
        // Only answers with `again` lie behind a question that still waits.
        for (int i = 0; i < 32; ++i) {
            const bool given = (s->used >> static_cast<unsigned>(i) & 1U) != 0;
            if (given && (i >= answers || (i != s->reply && !talk->answers[static_cast<std::size_t>(i)].again))) {
                return false;
            }
        }
        if (s->reply < -1 || s->reply >= answers ||
            (s->reply >= 0 && (s->used >> static_cast<unsigned>(s->reply) & 1U) == 0)) {
            return false;
        }
    }
    const bool won = state.result == kMissionWon;
    return state.goal_turns.size() <= state.goals.size() &&
           state.scene_turns.size() <= static_cast<std::size_t>(std::max(mission.scenes, 0)) &&
           (state.play_on != PlayOn::offered || won) && state.won_turn >= 0;
}

void scene_heard(const Mission& mission, MissionState& state) {
    if (state.scenes.empty()) {
        return;
    }
    WaitingScene& first = state.scenes.front();
    if (const MissionTalk* talk = question_of(mission, first.scene); talk != nullptr) {
        const MissionAnswer* given = entry(talk->answers, first.reply);
        if (given == nullptr || given->again) {
            first.reply = -1;  // it asks, for the first time or once more
            return;
        }
    }
    state.scenes.erase(state.scenes.begin());
    note_briefed(mission, state);
}

void note_briefed(const Mission& mission, MissionState& state) {
    if (mission.first_scene >= 0 && state.briefed.empty() &&
        std::ranges::none_of(state.scenes, &WaitingScene::before)) {
        state.briefed = state.variables;
    }
}

const MissionTalk* question_of(const Mission& mission, int scene) noexcept {
    const MissionTalk* talk = entry(mission.talks, scene);
    return talk == nullptr || talk->answers.empty() ? nullptr : talk;
}

bool question_waits(const Mission& mission, const MissionState& state) noexcept {
    return std::ranges::any_of(state.scenes, [&](const WaitingScene& s) {
        const MissionTalk* talk = question_of(mission, s.scene);
        const MissionAnswer* given = talk != nullptr ? entry(talk->answers, s.reply) : nullptr;
        return talk != nullptr && (given == nullptr || given->again);
    });
}

bool answer_open(const TurnState& game, const Mission& mission, const MissionState& state,
                 const MissionAnswer& answer) {
    return std::ranges::all_of(answer.needs, [&](const MissionCondition& c) { return holds(game, mission, state, c); });
}

std::string answer_scene(TurnState& game, const Mission& mission, MissionState& state, int scene, int answer,
                         MissionStep& step, const TurnRules* rules) {
    const auto waits = std::ranges::find(state.scenes, scene, &WaitingScene::scene);
    const MissionTalk* talk = question_of(mission, scene);
    if (waits == state.scenes.end() || talk == nullptr) {
        return std::format("scene {} does not wait for an answer", scene);
    }
    const MissionAnswer* given = entry(talk->answers, answer);
    if (given == nullptr) {
        return std::format("scene {} has no answer {}", scene, answer);
    }
    const std::uint32_t bit = 1U << static_cast<unsigned>(answer);
    if (waits->reply >= 0 || (waits->used & bit) != 0) {
        return std::format("answer {} of scene {} was given already", answer, scene);
    }
    if (!answer_open(game, mission, state, *given)) {
        return std::format("answer {} of scene {} is closed", answer, scene);
    }
    waits->used |= bit;
    waits->reply = answer;
    if (given->to > scene && given->to < mission.scenes) {  // never back: a talk ends
        // The talk goes on right behind this scene; one that waits already comes forward.
        const WaitingScene next{.scene = given->to, .turn = waits->turn, .before = waits->before};
        std::erase_if(state.scenes, [&](const WaitingScene& s) { return s.scene == next.scene; });
        const auto here = std::ranges::find(state.scenes, scene, &WaitingScene::scene);
        state.scenes.insert(here + 1, next);
        if (mission.turns_kept) {
            keep_turn(state.scene_turns, next.scene, mission_turn(game));
        }
    }
    OPENMOO2_LOG_INFO("sim", "campaign: scene {} is answered with {} in turn {}", scene, answer, mission_turn(game));
    std::size_t done = 0;
    carry_out(game, mission, state, given->then, step, done, rules);
    drop_gone(game, mission, state);
    note_briefed(mission, state);
    return {};
}

int answer_by_itself(const TurnState& game, const Mission& mission, const MissionState& state, int scene) {
    const MissionTalk* talk = question_of(mission, scene);
    for (std::size_t i = 0; talk != nullptr && i < talk->answers.size(); ++i) {
        if (!talk->answers[i].again && answer_open(game, mission, state, talk->answers[i])) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string answer_text(int empire, int scene, int answer) {
    return std::format("campaign_answer {} {} {}", empire, scene, answer);
}

bool optional_goal_open(const Mission& mission, const MissionState& state) noexcept {
    for (std::size_t i = 0; i < mission.goals.size() && i < state.goals.size(); ++i) {
        if (!mission.goals[i].required && state.goals[i].shown && state.goals[i].state == GoalState::open) {
            return true;
        }
    }
    return false;
}

bool asks_to_play_on(const Mission& mission, const MissionState& state) noexcept {
    return state.play_on == PlayOn::offered && mission.may_play_on && optional_goal_open(mission, state);
}

bool play_on(MissionState& state, std::int64_t turn) {
    if (state.play_on != PlayOn::offered || state.result != kMissionWon) {
        return false;
    }
    state.result.clear();
    state.play_on = PlayOn::chosen;
    state.won_turn = turn;
    OPENMOO2_LOG_INFO("sim", "campaign: the map is won in turn {}, the player plays on", turn);
    return true;
}

bool go_on(MissionState& state) {
    if (state.play_on != PlayOn::chosen || !state.result.empty()) {
        return false;
    }
    state.result = kMissionWon;
    return true;
}

void note_talk(const Mission& mission, MissionState& state, int empire) noexcept {
    if (mission.asks_kept && empire >= 0 && empire < 32) {
        state.asked |= 1U << static_cast<unsigned>(empire);
    }
}

std::string apply_campaign_order(TurnState& game, const Mission& mission, MissionState& state,
                                 const CampaignOrder& order, MissionStep* step, const TurnRules* rules) {
    const auto changed = [&] {
        if (step != nullptr) {
            step->game_changed = true;
            step->journal.push_back(campaign_order_text(order));
        }
    };
    if (std::string why = campaign_order_fault(game, mission, state, order); !why.empty()) {
        return why;
    }
    switch (order.kind) {
        case CampaignOrderKind::message:
            tell(step,
                 {.kind = MissionNews::Kind::message, .who = order.who, .text = order.text, .script = order.script});
            return {};
        case CampaignOrderKind::show_scene:
            if (order.index < 0 || order.index >= mission.scenes) {
                return std::format("there is no scene {}", order.index);
            }
            // One that still waits is not told twice (an event that comes every turn while nobody looks).
            if (std::ranges::find(state.scenes, order.index, &WaitingScene::scene) == state.scenes.end()) {
                state.scenes.push_back({.scene = order.index, .turn = mission_turn(game)});
                if (mission.turns_kept) {
                    keep_turn(state.scene_turns, order.index, mission_turn(game));
                }
            }
            return {};
        case CampaignOrderKind::show_goal:
        case CampaignOrderKind::end_goal: {
            if (order.kind == CampaignOrderKind::show_goal) {
                if (GoalProgress* goal = entry(state.goals, order.index); !goal->shown) {
                    goal->shown = true;
                    tell(step, {.kind = MissionNews::Kind::goal_shown, .index = order.index});
                }
                return {};
            }
            close_goal(game, mission, state, order.index, order.state, step);
            return {};
        }
        case CampaignOrderKind::set_flag:
        case CampaignOrderKind::add:
            change_variable(mission, state, order);
            return {};
        case CampaignOrderKind::end_map:
            state.result = state.play_on == PlayOn::chosen ? std::string{kMissionWon} : order.text;
            return {};
        case CampaignOrderKind::give_money: {
            const std::int64_t now = static_cast<std::int32_t>(game.players.u32(order.who, kTreasury));
            // A loss stops at 0; an empire in debt loses nothing more.
            const std::int64_t lowest = std::min<std::int64_t>(now, 0);
            const std::int64_t highest = std::max(now, kMissionMoneyMax);
            game.players.w32(order.who, kTreasury, std::clamp(now + order.amount, lowest, highest));
            changed();
            return {};
        }
        case CampaignOrderKind::reveal_star:
            game.stars.add_to_mask(order.star, kStarExplored, layout_of(game.players).bit(order.who));
            changed();
            return {};
        default: {
            std::string why = rules == nullptr ? std::string{"the rules of the game are not at hand"}
                                               : apply_game_order(game, *rules, mission, state, order);
            if (why.empty()) {
                changed();
            }
            return why;
        }
    }
}

MissionStep begin_mission(TurnState& game, const Mission& mission, MissionState& state, const TurnRules* rules) {
    MissionStep step;
    std::size_t done = 0;
    if (mission.first_scene >= 0 && mission.first_scene < mission.scenes) {
        state.scenes.push_back({.scene = mission.first_scene, .before = true});
        if (mission.turns_kept) {
            keep_turn(state.scene_turns, mission.first_scene, 0);
        }
    }
    carry_out(game, mission, state, mission.at_start, step, done, rules);
    // What "of the start" and "since the start" mean: the map as its author has made it.
    for (std::size_t i = 0; i < mission.bases.size() && i < state.bases.size(); ++i) {
        state.bases[i] = std::max<std::int64_t>(condition_value(game, mission, state, mission.bases[i]), 0);
    }
    run_triggers(game, mission, state, step, done, rules, true);
    drop_gone(game, mission, state);
    note_briefed(mission, state);
    return step;
}

MissionStep evaluate_mission(TurnState& game, const Mission& mission, MissionState& state, UsualEnd usual,
                             const TurnRules* rules, const std::function<void(MissionStep& step)>& first) {
    MissionStep step;
    if (!state.result.empty()) {
        return step;
    }
    std::size_t done = 0;
    if (mission.counts) {
        count_turn(game, state.counts);
    }
    tidy_ship_marks(game);
    (void)tidy_ship_orders(game);
    if (first) {
        first(step);
    }
    run_triggers(game, mission, state, step, done, rules);
    judge_goals(game, mission, state, step, done, rules);
    const bool lost = is_lost(game, mission, state, usual, step);
    // An event that ended the map said how; otherwise a victory counts before a defeat.
    if (state.result.empty()) {
        const bool usual_won =
            (mission.usual_victory_wins || mission.usual_victory_too) && usual == UsualEnd::human_won;
        if (state.play_on == PlayOn::chosen) {
            // The victory is safe: whatever ends the map now, it is won. So it is with nothing left to do.
            if (usual_won || lost || !optional_goal_open(mission, state)) {
                state.result = kMissionWon;
            }
        } else if (all_reached(mission, state) && !usual_won && plays(game, mission.human)) {
            win(mission, state);
        } else if (all_reached(mission, state) || usual_won) {
            state.result = kMissionWon;
        } else if (lost) {
            state.result = kMissionLost;
        }
    }
    drop_gone(game, mission, state);
    state.asked = 0;
    if (step.dropped != 0) {
        OPENMOO2_LOG_WARN("sim", "campaign: turn {}: {} orders above the limit of {} dropped", mission_turn(game),
                          step.dropped, kMissionOrdersPerTurn);
    }
    if (!state.result.empty()) {
        OPENMOO2_LOG_INFO("sim", "campaign: the map ends in turn {}: {}", mission_turn(game),
                          log::untrusted(state.result));
    }
    return step;
}

}  // namespace openmoo2::sim
