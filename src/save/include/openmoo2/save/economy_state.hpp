// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the economy's state (docs/re/economy.md "Inputs and their encoding", issue #96): the colony,
// planet, star, leader, player, event and ship tables as bytes, the counts, the difficulty and the generator state,
// and the original's load fix-ups as a step of their own. Only reads.
#include <optional>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kSettingsOffset = 0x2E;  // game settings block of the header
inline constexpr std::size_t kBattleSwitchOffset =
    0x2E + 0xB4;  // the battle's five option switches (core/game_options.hpp)
inline constexpr std::size_t kDifficultyOffset = 0x2E + 0xD4;  // difficulty byte, 0..4
inline constexpr std::size_t kLeaderOffset = 0x19A9B;          // 67 records of 0x3B bytes, in the gap after the stars
inline constexpr std::size_t kEventOffset = 0x31FDA;           // 36 records of 9 bytes, in the tail
inline constexpr std::size_t kRngSeedOffset = 0x257;           // generator state (also SaveHeader::rng_seed)

// Fails (too_short) when the file ends before the event table, (count_out_of_range) for a difficulty above 4 or a
// colony, player or ship count above its table. The message names file, offset and value.
[[nodiscard]] Expected<sim::EconomyState, SaveError> to_economy_state(const SaveFile& save,
                                                                      std::string_view name = "<save>");

// The reverse of to_economy_state() (docs/design/save-sidecar.md, issue #118): writes the colony, planet, star, leader,
// player, event and ship tables, the colony high-water mark, the player and ship counts and the generator state of
// `after` into `save`. Only bytes that differ from the state read from the same save are written, so an unchanged
// state changes nothing. Not written: effects, notes (ship completion, messages) and the
// stardate, which the economy does not model. Fails (count_out_of_range) when a count does not fit its table; on an
// error `save` is unchanged.
[[nodiscard]] std::optional<SaveError> apply_economy_state(SaveFile& save, const sim::EconomyState& after,
                                                           std::string_view name = "<save>");

// What the original does once when it loads a file (sim::EconomyState::apply_load_fixups): above all it forgets the
// wars and peaces agreed for the next turn change, and the map shows the whole galaxy again. Not part of
// to_economy_state(), or a running game would forget them too. A file the economy cannot read stays as it is.
void apply_load_fixups(SaveFile& save);

}  // namespace openmoo2::save
