// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Neutral words for the numbers in the log (#446, #447), so that somebody without the source can read it. Our own
// words only: no texts and no names of the game. Nothing here changes a result.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {

// What a code of a build queue stands for, e.g. "outpost ship", "ship of design slot 2".
[[nodiscard]] std::string queue_words(int code);
// The codes of a queue with their words, without the empty places: "-17 outpost ship, 11 building".
[[nodiscard]] std::string queue_text(std::span<const std::int16_t> codes);
// What kind of order a command is, e.g. "report marked as read".
[[nodiscard]] std::string_view order_words(const Command& command) noexcept;
// The order as text for the log: as `to_text`, but without the names a player typed or a design holds.
[[nodiscard]] std::string command_log_text(const Command& command);
// A record of the turn summary: "colony: ship or building finished [bytes 2..9 ...]".
[[nodiscard]] std::string message_words(const Message& m);
// Who won by the 16-bit result of a battle (> 0 the attacker).
[[nodiscard]] std::string_view winner_words(int result) noexcept;
// A treaty by its number (1 pact, 2 alliance, 3 peace, 7 trade, 8 research, 9 tribute).
[[nodiscard]] std::string_view treaty_words(int kind) noexcept;

}  // namespace openmoo2::sim
