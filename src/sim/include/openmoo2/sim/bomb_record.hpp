// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The record of a bombing (docs/re/combat.md 7h): what fleets, events and the tactical battle do to a colony.
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2::sim {

// The original's record has 0x49 bytes, kept byte for byte: +0 attacker, +1 colony, +2 flag, +3 s16 bomb hits, +6 s16
// biological hits, +8 s16 infantry killed, +0xA s16 tanks killed, +0xC s16 pops killed, +0xE + id a building
// destroyed, +0x3F s16 pops killed by biological weapons, +0x41 something was hit, +0x42 the colony is gone, +0x43 s16
// production lost, +0x45 s32 bomb hits used. The byte behind it is ours: the colony's number above 255, which only a
// game with a larger colony table has (#1382).
inline constexpr std::size_t kOldBombRecord = 0x49;
using BombRecord = std::array<std::uint8_t, kOldBombRecord + 1>;

[[nodiscard]] constexpr int bombed_colony(const BombRecord& r) noexcept {
    return r[1] | (r[kOldBombRecord] << 8);
}
constexpr void set_bombed_colony(BombRecord& r, int colony) noexcept {
    r[1] = static_cast<std::uint8_t>(colony & 0xFF);
    r[kOldBombRecord] = static_cast<std::uint8_t>((colony >> 8) & 0xFF);
}

}  // namespace openmoo2::sim
