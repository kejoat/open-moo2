// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What has happened in a game since its scripts looked at it last (#2802, docs/design/scripting.md section 12; not part
// of the public interface): the look, its lines in a save, and the moments that follow from it.
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/mods/script.hpp"

namespace openmoo2::mods {

// The game as it stands now.
[[nodiscard]] SeenGame see(const sim::TurnState& game);

// Lines of a save: "seen planets <a letter for each>" and "seen technologies <53 digits>" for each empire.
[[nodiscard]] std::vector<std::string> seen_lines(const SeenGame& seen);
// Back again; null = no lines, or none this program writes. Then the scripts go on and begin to look anew.
[[nodiscard]] std::shared_ptr<const SeenGame> read_seen(std::span<const std::string> lines);

// What has happened, in the order of the kinds and then of their numbers: colonies and technologies since `seen` (null,
// or one of another game: nothing), and the battles of the finished turn (TurnState::effects, map_counts.hpp).
[[nodiscard]] std::vector<scripting::EventInfo> happenings(const sim::TurnState& game, const SeenGame* seen,
                                                           std::int64_t turn);

// The planet at place `orbit` (from 0) of the star, -1 none.
[[nodiscard]] int planet_at(const sim::TurnState& game, int star, int orbit);

// Where the dice of a script begin.
[[nodiscard]] std::uint64_t first_dice(std::string_view mark, std::uint32_t galaxy_seed);

}  // namespace openmoo2::mods
