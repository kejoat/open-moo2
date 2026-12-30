// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a person at another computer sends is checked against what this computer knows, never against itself
// (docs/design/one-door.md "What is checked at the side that decides"). The numbers in an order the rules look up in
// the game. Some orders also carry a value that a screen took from somewhere: the bytes of a design, a line of a list.
// At one computer it is the program's own; from another one it could be anything. This is the one place for those
// values.
#include <cstdint>
#include <optional>
#include <string>

#include "openmoo2/app/door.hpp"
#include "openmoo2/sim/commands.hpp"

namespace openmoo2::app {

// Why an order of his is not carried out. The sentence is for the log of this computer.
struct OrderFault {
    sim::CommandRefusal refusal = sim::CommandRefusal::none;
    std::string message{};
};
// Checks the values that an order brings along, and puts those of this computer in their place. Nothing = they are
// fine. Every order from another computer goes through here before anything else looks at it.
// `his_copy`: the game as he has it, by his numbers.
[[nodiscard]] std::optional<OrderFault> check_what_came(const ToldHim& told, const save::SaveFile& his_copy,
                                                        sim::Command& command);

// What the design slots of `empire` hold now, added to what they have held before in this turn.
void note_designs(ToldHim& told, const save::SaveFile& game, sim::PlayerId empire);
// After an order of his was carried out: a list of the exchange that its answer brings takes the place of the one
// before, as on his screen, and lines that it takes away go.
void note_exchange(ToldHim& told, const sim::Command& command, const sim::CommandResult& result);

}  // namespace openmoo2::app
