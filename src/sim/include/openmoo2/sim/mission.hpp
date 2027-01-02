// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rules of one map of a campaign (docs/design/campaign.md sections 4 and 5, issue #620; Remake only): goals,
// failures and events are conditions on the state of the game, evaluated once before the first turn and once after
// every whole turn. What a campaign changes goes through one place, apply_campaign_order(), as checked orders.
//
// Numbers only: the campaign's ids, texts and values per difficulty are resolved by the layer above
// (campaign/campaign.hpp). Nothing here draws random numbers; a game without a campaign never comes here.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/design_spec.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// ---- conditions ----

enum class ConditionKind : std::uint8_t {
    all,       // every part is true
    any,       // at least one part is true
    negation,  // the one part is not true
    turn_reached,
    owns_star,
    owns_systems,
    colonies,
    population,
    building,
    treasury,
    income,
    technology,
    ships_at,
    leader,
    contact,
    treaty,
    war,
    eliminated,
    explored,
    won_council,
    beat_guardian,
    beat_invaders,
    flag,
    counter,
    goal,
    difficulty,
    group_alive,  // at least `amount` ships of the group are left
    group_lost,   // the group was there, and no ship of it is left
    group_at,     // at least `amount` ships of the group are in orbit of `star`
    some,         // at least `amount` parts are true
    // Counted from the start of the map on (map_counts.hpp); `whom` and `star` may be -1 = any.
    battle_won,
    battle_lost,
    battle_fought,
    ships_lost,
    ships_destroyed,
    colonies_lost,
    thefts,
    spies_lost,
    spies_caught,
    hungry_turns,
    // As it is now.
    technologies,  // known ones; with `since_start` those that came on this map
    ships,         // anywhere
    ships_moving,  // under way between stars
    troops_at,     // units on the ground, `star` = -1 everywhere
    self_fed,      // every colony makes the food it eats
    guard_gone,    // no monster and no guardian is at `star`
    // So many turns ago or more (#2101).
    since_event,  // event `index` happened, for the last time when it repeats
    since_goal,   // goal `index` was reached
    since_scene,  // scene `index` was shown, for the last time
    asked_for,    // the player has opened a talk with `whom` in the turn that ends
};

enum class GoalState : std::uint8_t { open, reached, failed };
enum class TreatyKind : std::uint8_t { non_aggression, alliance, trade, research, none };

// One condition; which members count depends on the kind.
struct MissionCondition {
    ConditionKind kind = ConditionKind::all;
    int who = -1;   // empire
    int whom = -1;  // the other empire
    int star = -1;
    int number = -1;           // building, technology or leader
    std::vector<int> also{};   // building: one of these does as well
    int hull = -1;             // kinds with ships: warships of this hull class or larger, -1 = every ship
    int index = -1;            // variable (flag, counter), goal or ship group
    std::int64_t amount = 1;   // the turn, "at least" or count; the level of `difficulty` (0 easy .. 2 hard)
    bool of_start = false;     // `amount` is per cent of what it was at the start of the map
    bool since_start = false;  // only what is more than at the start of the map
    int base = -1;             // of_start, since_start: the number of the start in MissionState::bases
    GoalState state = GoalState::reached;
    TreatyKind treaty = TreatyKind::non_aggression;
    std::vector<MissionCondition> parts{};
};

// ---- orders of the campaign ----

enum class CampaignOrderKind : std::uint8_t {
    message,      // `text`, from empire `who` (-1 = the author)
    show_scene,   // scene `index` of the campaign waits for the player: somebody speaks (#1937)
    show_goal,    // goal `index` is shown from now on
    end_goal,     // goal `index` becomes `state`
    set_flag,     // variable `index` = `amount` (0 or 1)
    add,          // variable `index` += `amount`, kept inside its limits
    end_map,      // the map ends with the result `text`
    give_money,   // empire `who` gets `amount` BC, or loses them (never below 0)
    reveal_star,  // empire `who` has explored `star`
    // The orders below need the rules of the game (campaign_orders.cpp).
    // `amount` ships of design `number` for `who` at `star`, in group `index` (-1 none), held or not. `who` is -1 for a
    // design of a raid (#2928): those ships belong to the invaders or the monsters, and without `hold` they leave after
    // the battles of the next turn.
    create_ships,
    remove_group,     // the ships of group `index` leave the game
    hold_group,       // the ships of group `index` are held where they are (`hold`), or free again
    give_technology,  // `who` knows technology `number`
    give_building,    // the colony of `who` at `star` (`orbit`, -1 the largest one) has building `number`
    create_colony,    // `who` has a colony at `star` (`orbit`, -1 the best free planet) with `amount` people
    set_treaty,       // `treaty` between `who` and `whom`; they know each other from then on
    declare_war,      // `who` declares war on `whom`; the same
    lock_treaty,      // nobody ends the treaty or war between `who` and `whom` for `amount` turns
    change_relation,  // what `who` and `whom` think of each other: + `amount`
    remove_ships,     // every ship of `who` that belongs to no group leaves the game (the normal start ships)
    give_leader,      // leader `number`, whom nobody has, serves `who`
    // Leader `number` comes along from the map before with the experience `amount` (#2488): he serves `who`, and where
    // this map would have offered him nobody is any more. Refused when he serves somebody here or finds no place.
    bring_leader,
    // What research may do (#2502). `who` = -1 means every empire. Technology `number` is locked (`hold`) or free
    // again: nobody can research it, trade it, steal it or find it; whoever knows it keeps it.
    lock_technology,
    // Every technology whose research costs more than `amount` points is locked (-1 = none), with `hold` all endless
    // levels as well.
    limit_research,
    take_technology,  // `who` does not know technology `number` any more
    // Field `number` of the research, finished on the map before, is finished here for `who`, too, and the next one
    // opens; a repeatable field has `amount` levels (#2488). Only a field that is open now, with
    // `hold` also a closed one behind a field that stays open (#2502).
    bring_field,
    // The planet at `star`, place `orbit`, has the climate `number` (0..9) and the minerals `amount` (0..4) from now on
    // (#1809), and the size `index` (0..4, -1 = as it is). Only one without a colony or an outpost.
    change_planet,
    lock_leader,  // hold reserves the leader for the story, otherwise free him
    // Only from scripts of mods (#2802, script_orders.cpp).
    give_research,  // `amount` RP for the field `who` works on
    add_people,     // `amount` people settle in the colony of `who` at `star`, `orbit`, or below 0: leave it
    set_special,    // the planet at `star`, `orbit` has the PlanetSpecial `number` from now on
    // No ship leaves a star for another one for `amount` turns: the game's own event, with a fixed length (#2928).
    close_roads,
};
// What a planet can have that is nothing but a value of it.
enum class PlanetSpecial : std::uint8_t { none, gold, gems, artifacts };
inline constexpr int kPlanetSpecialCount = 4;

struct CampaignOrder {
    CampaignOrderKind kind = CampaignOrderKind::message;
    int who = -1;
    int whom = -1;
    int star = -1;
    int orbit = -1;   // place of the planet at the star, 0..4 from the inside
    int index = -1;   // goal, variable, ship group or scene
    int number = -1;  // design, technology, building or leader
    std::int64_t amount = 0;
    std::array<std::uint32_t, 2> skills{};  // of a leader who comes along: general and special; none = those he has
    bool hold = false;
    GoalState state = GoalState::reached;
    TreatyKind treaty = TreatyKind::none;
    std::string text{};   // a text key or the name of a result; never shown or logged as it is by this layer
    bool script = false;  // a script gave it (#159): its message is shown as words of the campaign
};

// ---- the map's rules ----

struct MissionGoal {
    bool required = true;
    bool hidden = false;  // shown only when it is reached or an event shows it
    MissionCondition when{};
    std::int64_t hold_turns = 1;  // true at so many turn ends in a row
    std::int64_t until_turn = 0;  // the last turn end that counts, 0 = no limit
    std::int64_t points = 0;
    std::vector<CampaignOrder> then{};
};
struct MissionFailure {
    MissionCondition when{};
    std::int64_t hold_turns = 1;
};
struct MissionTrigger {
    MissionCondition when{};
    std::int64_t repeat_every = 0;  // turns until it may happen again, 0 = once
    std::vector<CampaignOrder> then{};
};
// The limits of a flag (0..1) or counter.
struct MissionVariable {
    std::int64_t min = 0;
    std::int64_t max = 1;
};
// What the player can answer in a scene (#2101).
struct MissionAnswer {
    std::vector<MissionCondition> needs{};  // all must be true, or the answer is closed
    bool again = false;                     // the question comes back without this answer
    int to = -1;                            // the scene the talk goes on with, always a later one
    std::vector<CampaignOrder> then{};
};
struct MissionTalk {
    std::vector<int> speakers{};           // empires: with all of them gone nobody asks any more
    std::vector<MissionAnswer> answers{};  // none = it is only listened to
};
struct Mission {
    int human = 0;
    int difficulty = 1;               // 0 easy, 1 normal, 2 hard
    bool usual_victory_wins = false;  // the game's own victories win the map; else they do not end it
    // They win it as well, but nobody loses it by them: a map whose script has ended (#159) can always be finished.
    bool usual_victory_too = false;
    bool may_play_on = true;  // whether who has won may stay on the map (#2444)
    int groups = 0;           // ship groups the orders name
    int scenes = 0;           // scenes of the campaign, which show_scene names
    // One per scene, or none at all when no scene of this map asks something.
    std::vector<MissionTalk> talks{};
    int first_scene = -1;  // waits from the start on, to be told before the briefing
    std::vector<CampaignDesign> designs{};
    int arrival_group = -1, reserve_design = -1;  // ships from the bag
    std::vector<MissionVariable> variables{};
    std::vector<CampaignOrder> at_start{};
    std::vector<MissionGoal> goals{};
    std::vector<MissionFailure> failures{};
    std::vector<MissionTrigger> triggers{};
    bool counts = false;  // a condition asks for MissionState::counts; else nothing is counted, and nothing saved
    std::vector<MissionCondition> bases{};  // whose values are kept at the start of the map, after `at_start`
    bool turns_kept = false;                // a condition asks when a goal was reached or a scene shown
    bool asks_kept = false;                 // a condition asks whom the player has talked to
};

// ---- the state of the map, saved with the game ----

struct GoalProgress {
    GoalState state = GoalState::open;
    bool shown = true;
    std::int64_t held = 0;  // turn ends in a row at which the condition was true
    friend bool operator==(const GoalProgress&, const GoalProgress&) = default;
};
struct TriggerProgress {
    std::int64_t times = 0;
    std::int64_t last_turn = 0;  // of the last time
    friend bool operator==(const TriggerProgress&, const TriggerProgress&) = default;
};
// A scene that was asked for and that the player has not heard yet.
struct WaitingScene {
    int scene = -1;
    std::int64_t turn = 0;   // the turn end that asked for it, 0 = the start of the map
    std::uint32_t used = 0;  // a bit for each answer that was given
    int reply = -1;          // the answer whose reply is told now
    bool before = false;     // told before the briefing
    friend bool operator==(const WaitingScene&, const WaitingScene&) = default;
};
// Whether the player goes on with a map he has won, because a goal he need not reach is still open (#2101).
enum class PlayOn : std::uint8_t { none, offered, chosen };
struct MissionState {
    std::vector<GoalProgress> goals{};
    std::vector<std::int64_t> failures_held{};
    std::vector<TriggerProgress> triggers{};
    std::vector<std::int64_t> variables{};
    std::vector<std::int64_t> groups{};  // ships that were ever put into each group; who is left: campaign_marks.hpp
    std::vector<std::int64_t> bases{};   // the values of Mission::bases at the start
    MapCounts counts{};                  // what has happened since the start
    std::vector<WaitingScene> scenes{};  // in the order they were asked for, each once; read = taken away (heard)
    std::string result{};                // empty = the map goes on; "won", "lost" or a name of the author
    // Only for the maps that ask for them (Mission::turns_kept, asks_kept); -1 or no entry = never.
    std::vector<std::int64_t> goal_turns{};   // when each goal was reached
    std::vector<std::int64_t> scene_turns{};  // when each scene was shown last
    std::uint32_t asked = 0;                  // a bit for each empire the player has talked to in this turn
    PlayOn play_on = PlayOn::none;
    std::int64_t won_turn = 0;  // PlayOn::chosen: the turn of the victory
    // Only on a map with a scene before its briefing: the variables as the briefing was told with them.
    std::vector<std::int64_t> briefed{};
    // Only while a map is prepared: the slots of the ships that came along (#2525). `remove_ships` clears the fleet
    // every new game gives, never these. -1 = another starting order took it away. Empty in a running map and in every
    // save.
    std::vector<int> arrivals{};
    friend bool operator==(const MissionState&, const MissionState&) = default;
};

inline constexpr std::string_view kMissionWon = "won";
inline constexpr std::string_view kMissionLost = "lost";
inline constexpr int kMissionLevels = 4;                   // conditions inside conditions
inline constexpr std::size_t kMissionOrdersPerTurn = 256;  // what one evaluation carries out at most
inline constexpr std::int64_t kMissionMoneyMax = 1'000'000'000;
inline constexpr std::int64_t kMissionShipsPerOrder = 20;
inline constexpr std::int64_t kMissionClosedTurns = 100;
inline constexpr std::int64_t kMissionPeople = 42;  // of a new colony, at most

// Something the player is told, in the order it happened.
struct MissionNews {
    enum class Kind : std::uint8_t {
        message,
        goal_shown,
        goal_reached,
        goal_failed,
        failure,
        eliminated,
        script_stopped,  // the script of the campaign has ended for this map (campaign/script.hpp says why)
    };
    Kind kind = Kind::message;
    int index = -1;       // goal or failure
    int who = -1;         // message: the empire that speaks
    std::string text{};   // message: the text key
    bool script = false;  // message: an order of the campaign's script, which is shown as such
    friend bool operator==(const MissionNews&, const MissionNews&) = default;
};

// What an evaluation did.
struct MissionStep {
    std::vector<MissionNews> news{};
    std::vector<std::string> journal{};  // the orders that changed the game, as text for the journal of the game
    bool game_changed = false;           // an order changed the game itself, not only the state of the map
    std::size_t refused = 0;             // orders that could not be carried out (logged)
    std::size_t dropped = 0;             // orders above kMissionOrdersPerTurn
};

// How the game's own end check ended the turn.
enum class UsualEnd : std::uint8_t { none, human_won, human_lost };

// The state at the start of a map; `variables` are the values the run brings along (one per variable).
[[nodiscard]] MissionState start_mission(const Mission& mission, std::vector<std::int64_t> variables);
// Whether a saved state fits the map (numbers of goals, failures, events and variables, values inside the limits,
// scenes the campaign has).
[[nodiscard]] bool fits_mission(const Mission& mission, const MissionState& state) noexcept;

// The player has heard the scene that waits first, or left it: it does not come again. One that asks something stays
// until it is answered; behind the reply to an answer with `again` it asks once more.
void scene_heard(const Mission& mission, MissionState& state);
// Keeps the variables for the pages of the briefing as soon as no scene waits before it any more (#2365). The state of
// a save without them keeps what it has now.
void note_briefed(const Mission& mission, MissionState& state);

// ---- answers (#2101) ----

// What the scene can be answered with; null = it only tells something.
[[nodiscard]] const MissionTalk* question_of(const Mission& mission, int scene) noexcept;
// Whether a scene waits for an answer: the turn does not end before it has one.
[[nodiscard]] bool question_waits(const Mission& mission, const MissionState& state) noexcept;
// Whether the answer can be given now, as far as its `needs` say.
[[nodiscard]] bool answer_open(const TurnState& game, const Mission& mission, const MissionState& state,
                               const MissionAnswer& answer);
// Gives an answer to a scene that waits for one: its orders are carried out at once, the next scene of the talk waits
// behind it, and it stays there itself until its reply is heard. The result is empty, or says why it was refused; then
// nothing has changed.
[[nodiscard]] std::string answer_scene(TurnState& game, const Mission& mission, MissionState& state, int scene,
                                       int answer, MissionStep& step, const TurnRules* rules);
// The first open answer that ends the talk, -1 = none: what counts when nobody is there to answer.
[[nodiscard]] int answer_by_itself(const TurnState& game, const Mission& mission, const MissionState& state, int scene);
// An answer as one line for the journal.
[[nodiscard]] std::string answer_text(int empire, int scene, int answer);

// ---- playing on after the victory (#2101) ----

// Whether a goal that the player sees and need not reach is still open.
[[nodiscard]] bool optional_goal_open(const Mission& mission, const MissionState& state) noexcept;
// Whether he is asked now if he stays: the author allows it, and there is still something to reach.
[[nodiscard]] bool asks_to_play_on(const Mission& mission, const MissionState& state) noexcept;
// He plays on: the map has no result any more, but whatever ends it now, it is won. False = it was not offered.
bool play_on(MissionState& state, std::int64_t turn);
// He has played on and goes on with the story now. False = he did not play on.
bool go_on(MissionState& state);
// The player has opened a talk with the empire, for asked_for.
void note_talk(const Mission& mission, MissionState& state, int empire) noexcept;

// Ended turns since the start of the game: 0 before the first turn.
[[nodiscard]] std::int64_t mission_turn(const TurnState& game) noexcept;
// Whether the empire has colonies or outposts at the star, and more than any other.
[[nodiscard]] bool owns_star(const TurnState& game, int empire, int star);
// The owner of every star in that sense, -1 = nobody or several alike.
[[nodiscard]] std::vector<int> star_owners(const TurnState& game);
// The ships of the empire as the graph of the fleets counts them: 20 for the smallest hull, twice as much for each
// larger one.
[[nodiscard]] std::int64_t fleet_strength(const TurnState& game, int empire);
// The number a condition with "at least" compares, for the progress the player sees ("2 of 3"); 1 or 0 for the others.
[[nodiscard]] std::int64_t condition_value(const TurnState& game, const Mission& mission, const MissionState& state,
                                           const MissionCondition& condition);
// What that number must reach: `amount`, or with `of_start` so much per cent of the start's number, rounded up, at
// least 1.
[[nodiscard]] std::int64_t condition_amount(const MissionState& state, const MissionCondition& condition) noexcept;
// Whether condition_value() counts up to condition_amount().
[[nodiscard]] bool counts_up(ConditionKind kind) noexcept;
// Whether the condition counts what happens on the map, so that it is 0 at its start.
[[nodiscard]] bool counts_from_start(ConditionKind kind) noexcept;
[[nodiscard]] bool holds(const TurnState& game, const Mission& mission, const MissionState& state,
                         const MissionCondition& condition);

// Remove starting offers and finds before choosing who comes along.
void reserve_map_leaders(TurnState& game, const std::vector<int>& leaders);

// Restore the experience and drawn skills for a bring_leader order or its preview. The record must exist.
void restore_bag_leader(RecordTable& leaders, const CampaignOrder& order, const TurnRules& rules);

// The only way a campaign changes a game: checks one order and carries it out. The result is empty, or says why it was
// refused; then nothing has changed. `step` (may be null) gets the news for the player. Without the `rules` the orders
// that need them are refused. No order draws from the random stream of the game.
[[nodiscard]] std::string apply_campaign_order(TurnState& game, const Mission& mission, MissionState& state,
                                               const CampaignOrder& order, MissionStep* step = nullptr,
                                               const TurnRules* rules = nullptr);
// Why the order would be refused, as far as that can be said without carrying it out; empty = nothing speaks against
// it. Changes nothing.
[[nodiscard]] std::string campaign_order_fault(const TurnState& game, const Mission& mission, const MissionState& state,
                                               const CampaignOrder& order);
// Whether the order ends the map, itself or through a goal it reaches.
[[nodiscard]] bool ends_map(const Mission& mission, const CampaignOrder& order);
// Whether such an order works on the records of the game and not only on the state of the map; reaching a goal does,
// for the goal may have orders of its own.
[[nodiscard]] bool touches_game(CampaignOrderKind kind) noexcept;
// One order with everything that follows from a goal it reaches, as an event has it carried out. A refusal, or an
// exception, leaves no trace of the order in the game: a script goes on or stops, but never with half of an order.
[[nodiscard]] std::string carry_out_order(TurnState& game, const Mission& mission, MissionState& state,
                                          const CampaignOrder& order, MissionStep& step, const TurnRules* rules);
// set_flag and add alone, which touch nothing of the game: the value inside its limits.
void change_variable(const Mission& mission, MissionState& state, const CampaignOrder& order);
// The map ends when an order between two evaluations has closed the last goal it hung on.
void settle_mission(const Mission& mission, MissionState& state);
// By planet: how many people of its owner's race still find room in the colony there, 0 without one. What add_people
// will find, for a script that asks often: one look at the whole game.
[[nodiscard]] std::vector<int> room_for_people(const TurnState& game, const TurnRules& rules);
// By planet: how many people the colony there can hold, as the list of colonies says it; 0 without one.
[[nodiscard]] std::vector<int> most_people(const TurnState& game, const TurnRules& rules);
// Whether the building stands in a colony once it is finished; the others change the planet and are used up, so
// give_building refuses them.
[[nodiscard]] bool building_stays(int number) noexcept;
// The order as one line of numbers, for the journal.
[[nodiscard]] std::string campaign_order_text(const CampaignOrder& order);

// Before the first turn: `at_start`, then the events. Goals and failures are first judged at the end of turn 1.
MissionStep begin_mission(TurnState& game, const Mission& mission, MissionState& state,
                          const TurnRules* rules = nullptr);
// After a whole turn: what it has reported is counted (count_turn) if the map asks for it, then events in their order,
// goals, failures, the end of the human's empire. When a victory and a defeat fall together the victory counts. Does
// nothing once the map has a result. `first` = what a script ordered during the battles of the turn; it comes before
// everything else.
MissionStep evaluate_mission(TurnState& game, const Mission& mission, MissionState& state,
                             UsualEnd usual = UsualEnd::none, const TurnRules* rules = nullptr,
                             const std::function<void(MissionStep& step)>& first = {});

}  // namespace openmoo2::sim
