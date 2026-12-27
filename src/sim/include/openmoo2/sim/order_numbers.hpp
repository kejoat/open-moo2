// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// An order whose numbers of ships, colonies and planets mean another table (network play step 2, #1722,
// docs/design/one-door.md): a person at another computer has numbers of his own for what he knows, and his orders are
// translated before the game sees them. Stars, empires, leaders and technologies have the same number for everybody.
#include <cstdint>
#include <functional>
#include <optional>

#include "openmoo2/sim/commands.hpp"

namespace openmoo2::sim {

// Another number for one, or none when it is not known. `officer`: whether the leader serves on a ship, so that his
// post is a ship and not a star.
struct NumberMap {
    using One = std::function<std::optional<std::uint16_t>(std::uint16_t)>;
    One ship{}, colony{}, planet{};
    std::function<bool(std::uint8_t leader)> officer{};
};

// The same order with the other numbers; nullopt when it names something the map does not know. Lists of ships whose
// order says nothing come out ascending, so that the numbers of the person decide nothing in the game.
[[nodiscard]] std::optional<Command> with_numbers(const Command& command, const NumberMap& map);

}  // namespace openmoo2::sim
