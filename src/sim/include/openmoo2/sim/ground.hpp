// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Ground fights of 1.31 (docs/re/combat.md section 7c, issue #120): the troop block of a player, the set-up of the two
// sides and one round of a boarding or raid fight. Side blocks are kept byte for byte (0x37 bytes, the original's
// layout), so every field can be compared with the model (original/tools/ground.py).
#include <array>
#include <cstdint>
#include <utility>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim::ground {

inline constexpr int kBlock = 0x37;  // one side of a fight
inline constexpr int kTroop = 0x13;  // the troop strength block of a player
using Block = std::array<std::uint8_t, kBlock>;
using Troop = std::array<std::uint8_t, kTroop>;

// The troop block of player `player` (a signed word; 8 and above is no player). `level` = the game difficulty byte,
// `flag` switches on bonus 0xe.
[[nodiscard]] Troop troop_block(const CombatRules& rules, const RecordTable& players, int level, int player, int flag);
// Fills the four class strengths and hit points of side block `s` from its own troop block `p` and the other side's
// `q`.
void side_setup(Block& s, const Troop& p, const Troop* q);
// The two side blocks of a boarding: side A (a_count fighters at class 1) against side B.
[[nodiscard]] std::pair<Block, Block> board_setup(const CombatRules& rules, const RecordTable& players, int level,
                                                  int a_player, int a_count, int a_bonus, int b_player, int b_count,
                                                  int b_bonus, int flag = 0);
// One round: both sides roll 1..100 (A first) on top of the front class's strength; the lower total takes a hit.
void fight_round(Rng& rng, Block& a, Block& b);
// Little-endian word of a side block.
[[nodiscard]] int word(const Block& b, int off) noexcept;

}  // namespace openmoo2::sim::ground
