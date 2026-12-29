// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The record tables, counts and the generator of a game written back into its save, for the economy and for a turn.
#include <optional>
#include <string_view>

#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::save::detail {

// `before` holds what `save` has. Only bytes that differ are written; with an error the save stays as it was.
[[nodiscard]] std::optional<SaveError> write_tables(SaveFile& save, const sim::EconomyState& before,
                                                    const sim::EconomyState& after, std::string_view name);
[[nodiscard]] std::optional<SaveError> write_tables(SaveFile& save, const sim::TurnState& before,
                                                    const sim::TurnState& after, std::string_view name);

}  // namespace openmoo2::save::detail
