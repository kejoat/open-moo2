// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's own help for the minefield round a star system (#759, decision Q82): the original's help and manual name
// other damage than the game does, and each its own. The numbers come from the rules in force, so other rule tables
// change the text as well.
#include <array>
#include <cstddef>
#include <string>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/sim/combat_rules.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kMinefieldBuilding =
    3;  // its building id (sim::kBuildingHelpRecord gives the help record)

// The text in the game's font. `hulls`: the names of the six hull classes, from the player's data; a class that can
// never be hit is left out.
[[nodiscard]] std::string minefield_help(const sim::CombatRules& rules, const std::array<std::string, 6>& hulls,
                                         Language language);

}  // namespace openmoo2::ui
