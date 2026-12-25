// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the build screen's view (docs/re/build-screen.md, issue #193) and the BUY preview the
// original's boxes need. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::save {

// What the build screen of a colony shows.
[[nodiscard]] Expected<sim::BuildScreenView, SaveError> to_build_screen_view(const SaveFile& save,
                                                                             const sim::TurnRules& rules,
                                                                             sim::PlayerId viewer, std::uint16_t colony,
                                                                             std::string_view name = "<save>");

// What BUY of `colony` would do now (the refusal with its numbers, or the confirmation's cost and production).
[[nodiscard]] Expected<sim::CommandResult, SaveError> preview_buy(const SaveFile& save, const sim::TurnRules& rules,
                                                                  sim::PlayerId viewer, std::uint16_t colony,
                                                                  std::string_view name = "<save>");

// The same for the queue `queue`, which is not ordered yet; its refusal comes first.
[[nodiscard]] Expected<sim::CommandResult, SaveError> preview_buy_with(const SaveFile& save,
                                                                       const sim::TurnRules& rules,
                                                                       sim::PlayerId viewer,
                                                                       const sim::SetBuildQueue& queue,
                                                                       std::string_view name = "<save>");

// The colony the build screen's '<' (`forward`) or '>' key switches to: the original steps to the next (or previous)
// colony index until one has the same owner as `from` and colony byte +6 = 0, or the search is back at `from`. Stepping
// back from index 0 goes to the first slot past the colonies (a free slot: it only matches when its owner byte does).
[[nodiscard]] std::uint16_t next_colony_of_owner(const SaveFile& save, std::uint16_t from, bool forward);

}  // namespace openmoo2::save
