// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// "Does this empire see everything?" It does with the race pick (player byte +0x8BA) or with a hired officer who has
// the lore skill (+0xE75), and every place that asks goes through here, so none forgets one of the two (#1435, #1436).
// A few places of the original ask for one byte only; they read that byte themselves and their document says so.
#include <cstddef>
#include <cstdint>
#include <span>

namespace openmoo2::sim {

inline constexpr std::size_t kSeesAllPickByte = 0x8BA;  // player record: the race pick
inline constexpr std::size_t kSeesAllLoreByte = 0xE75;  // player record: set by hiring a lore officer

// The answer for a player record; false for a record too short to hold the bytes (no such empire).
[[nodiscard]] constexpr bool empire_sees_all(std::span<const std::uint8_t> player) noexcept {
    return player.size() > kSeesAllLoreByte && (player[kSeesAllPickByte] != 0 || player[kSeesAllLoreByte] != 0);
}

}  // namespace openmoo2::sim
