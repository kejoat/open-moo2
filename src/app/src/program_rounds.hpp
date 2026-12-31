// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The program from its start to its end: one round, and another one after each import of another copy of the game.
#include <functional>

#include "campaign_drop.hpp"
#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// One round. `restart` is set when another one follows, with `next`; `dropped` belongs to all of them (#2829).
using RunRound = std::function<int(const Options& options, bool& restart, Options& next, DroppedFiles& dropped)>;
// Gives the exit code of the last round.
[[nodiscard]] int run_rounds(const Options& cli_options, const RunRound& round);

}  // namespace openmoo2::app
