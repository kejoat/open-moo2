// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ships that explore by themselves (#301, docs/design/scouts.md): part of a game, kept in the Remake save only.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace openmoo2 {

// One exploring ship. A slot of the ship table is used again after its ship is gone, so the name is remembered too (as
// a number: names may hold any code of the game's fonts).
struct Scout {
    std::uint8_t empire = 0;
    std::uint16_t ship = 0;
    std::uint32_t name = 0;  // scout_name() of the ship's name
    friend bool operator==(const Scout&, const Scout&) = default;
};

[[nodiscard]] std::uint32_t scout_name(std::string_view name) noexcept;
// "<empire> <ship> <name>"
[[nodiscard]] std::string format_scout(const Scout& scout);
[[nodiscard]] std::optional<Scout> parse_scout(std::string_view line);

}  // namespace openmoo2
