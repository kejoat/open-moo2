// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Player orders as commands of the simulation (ADR 0005, docs/design/commands.md, issue #184): the UI, tests, replays
// and later AI controllers and network play never change the game state themselves; they send a Command, the sim
// validates it against the state and the rule tables and applies it, or refuses it with a reason and changes nothing.
// Pure and deterministic: no I/O, no clock, no random draws. The app logs every command and keeps its text form in
// the save sidecar's journal.
//
// Order types so far: the colony production orders of the 1.31 build screen and BUY (docs/re/build-queue.md), colony
// jobs (docs/re/colony-jobs.md), the research choice (docs/re/research.md 4.1) and ship move orders
// (docs/re/fleet-movement.md, docs/re/planets-list.md "Sending ships").
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

inline constexpr int kQueueSlots = 7;  // colony +0x115, seven s16 codes

// Queue codes with a fixed meaning (docs/re/economy.md "Production"); 1..48 are building ids, <= -100 ships under
// construction (-100 - ship slot), -50..-99 the empire's design slots.
inline constexpr std::int16_t kQueueEmpty = -1;
inline constexpr std::int16_t kQueueTradeGoods = -2;
inline constexpr std::int16_t kQueueHousing = -3;
inline constexpr std::int16_t kQueueSpy = -7;
inline constexpr std::int16_t kQueueRepeat = -10;  // "repeat the item before me"
inline constexpr std::int16_t kQueueFreighters = -15;
inline constexpr std::int16_t kColonyBaseBuilding = 11;  // offered in the ship list, limited by the free planets

// The build screen's OK: the colony's whole queue (empty slots are closed up) and its automatic-build flag (+0x129).
struct SetBuildQueue {
    std::uint16_t colony = 0;
    std::array<std::int16_t, kQueueSlots> items{kQueueEmpty, kQueueEmpty, kQueueEmpty, kQueueEmpty,
                                                kQueueEmpty, kQueueEmpty, kQueueEmpty};
    bool autobuild = false;
    friend bool operator==(const SetBuildQueue&, const SetBuildQueue&) = default;
};

// BUY on the colony screen, the colonies list or the build screen: the treasury pays the rest of the first queue item.
struct BuyProduction {
    std::uint16_t colony = 0;
    friend bool operator==(const BuyProduction&, const BuyProduction&) = default;
};

// A click on a colonist icon of the colony screen followed by a click on a job row: the colonist `pop` and every
// colonist from it on that is identical (same job, kind, race and origin) are taken off their work, then they and every
// other unemployed colonist of the colony go to `job` (0 farmers, 1 workers, 2 scientists).
struct MoveColonists {
    std::uint16_t colony = 0;
    std::uint8_t pop = 0;  // index in the colony's population list
    std::uint8_t job = 0;
    friend bool operator==(const MoveColonists&, const MoveColonists&) = default;
};

// A line of the research box (or of the choice dialog at the start of a turn): the next research target of the empire.
// The points collected so far stay with the new target.
struct ChooseResearch {
    std::uint8_t field = 0;
    std::uint16_t app = 0;  // 0 = the placeholder line of a field whose applications are all given or hidden
    friend bool operator==(const ChooseResearch&, const ChooseResearch&) = default;
};

// A move order: the ships fly to `star` (a star number). With `colonise_planet` >= 0 the ship also gets the colonise
// order for that planet (the planets list's SEND buttons). The ships must be the empire's own, all at one place.
struct MoveShips {
    std::vector<std::uint16_t> ships{};  // ship slots
    std::uint8_t star = 0;
    std::int16_t colonise_planet = -1;
    friend bool operator==(const MoveShips&, const MoveShips&) = default;
};

struct Command {
    PlayerId player = 0;  // the empire that gives the order
    std::variant<SetBuildQueue, BuyProduction, MoveColonists, ChooseResearch, MoveShips> order{};
    friend bool operator==(const Command&, const Command&) = default;
};

// Why a command was refused; stable identifiers (to_string) for logs and tests.
enum class CommandRefusal : std::uint8_t {
    none,
    unknown_player,      // no such empire, or it is out of the game
    unknown_colony,      // no colony in that slot
    not_owner,           // the colony belongs to another empire
    outpost,             // outposts have no production
    bad_item,            // a code that is never a queue item
    item_not_available,  // the colony cannot build it now (technology, planet, buildings)
    duplicate_item,      // a building, housing or trade goods twice, or building 11 more often than free planets
    ship_not_queued,     // a ship code that is not under construction in this colony's queue
    misplaced_repeat,    // a repeat marker first, after another marker or after housing / trade goods
    bought_item_locked,  // the first item was bought this turn and must stay first
    unsupported,         // the original allows it, the remake does not model it yet (named in the message)
    already_bought,      // BUY twice in one turn
    blockaded,           // BUY at a star an enemy blockades
    not_buyable,         // nothing to buy: housing, trade goods, empty, or already paid in full
    cannot_afford,       // the treasury is short (CommandResult::bc = the missing BC)
    bad_pop,             // no colonist with that index in the colony
    pop_locked,          // the colonist cannot be taken off its work (a special kind) or may not take that job
    no_food_here,        // the planet grows no food: nobody can farm it
    bad_field,           // not a research field, or one the box does not list
    bad_app,             // the application is not one the field offers now
    no_ships,            // an empty ship list
    bad_ship,            // no such ship, not the empire's, not a ship that can be ordered, or the group is split
    bad_star,            // no such star
    trip_refused,        // the trip planner says no (range, drive, black hole lane, hyperspace flux)
    bad_planet,          // the colonise order names a planet that is not a target (not at the star, not free)
    no_free_ship,        // the ship table has no free record left for a new ship item
};
[[nodiscard]] std::string_view to_string(CommandRefusal refusal) noexcept;

struct CommandResult {
    CommandRefusal refusal = CommandRefusal::none;
    std::string message{};        // one sentence with the values involved (own words, never game texts)
    std::int32_t bc = 0;          // BUY: BC paid, or BC missing when refused for cannot_afford
    std::int32_t production = 0;  // BUY: production points bought
    [[nodiscard]] bool ok() const noexcept { return refusal == CommandRefusal::none; }
};

// Validates `command` against `state` and, when it is valid, applies it (then recalculates the colony and its empire's
// sums as the original's screens do). A refused command leaves `state` unchanged. Never draws random numbers.
[[nodiscard]] CommandResult apply_command(TurnState& state, const TurnRules& rules, const Command& command);

// What the trip planner says about sending ships to a star (the fleet panel's hover readout, docs/re/fleet-panel.md
// "Status line"): the original's 14-byte planner result without the order. Changes nothing.
struct MovePlan {
    bool ok = false;
    std::uint8_t eta = 0;        // turns (meaningful when ok)
    bool blocked = false;        // a black hole lies in the lane
    bool no_drive = false;       // the empire has no drive
    bool out_of_range = false;   // the star is outside the supply range
    std::uint8_t range_gap = 0;  // parsecs beyond the range (0 with out_of_range: a black hole blocks the range)
    bool refused = false;        // the hyperspace flux forbids the move
    friend bool operator==(const MovePlan&, const MovePlan&) = default;
};
// Plans a move of `ships` (slots, the empire's own, all at one place) to `star` without ordering it. nullopt when the
// ships or the star do not exist or the planner does not end. The nebula pictures must be in `state.movement_shell`.
[[nodiscard]] std::optional<MovePlan> plan_move(TurnState& state, const TurnRules& rules, PlayerId player,
                                                const std::vector<std::uint16_t>& ships, std::uint8_t star);

// The text form of a command, one line, for logs, the sidecar journal and --order:
//   build-queue <player> <colony> <autobuild 0|1> <code> x7     buy <player> <colony>
//   jobs <player> <colony> <pop> <job 0..2>     research <player> <field> <app>
//   move <player> <star> <colonise planet or -1> <ship> [<ship> ...]
[[nodiscard]] std::string to_text(const Command& command);
// Reads the text form; the error names the word and the value that do not fit.
[[nodiscard]] Expected<Command, std::string> parse_command(std::string_view text);

}  // namespace openmoo2::sim
