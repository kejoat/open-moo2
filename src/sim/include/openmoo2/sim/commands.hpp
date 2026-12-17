// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Player orders as commands of the simulation (ADR 0005, docs/design/commands.md, issue #184): the UI, tests, replays
// and later AI controllers and network play never change the game state themselves; they send a Command, the sim
// validates it against the state and the rule tables and applies it, or refuses it with a reason and changes nothing.
// Pure and deterministic: no I/O, no clock, no random draws. The app logs every command and keeps its text form in
// the save sidecar's journal.
//
// Order types so far: the colony production orders of the 1.31 build screen and BUY (docs/re/build-queue.md).
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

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

struct Command {
    PlayerId player = 0;  // the empire that gives the order
    std::variant<SetBuildQueue, BuyProduction> order{};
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

// The text form of a command, one line, for logs, the sidecar journal and --order:
//   build-queue <player> <colony> <autobuild 0|1> <code> x7     buy <player> <colony>
[[nodiscard]] std::string to_text(const Command& command);
// Reads the text form; the error names the word and the value that do not fit.
[[nodiscard]] Expected<Command, std::string> parse_command(std::string_view text);

}  // namespace openmoo2::sim
