// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The job values the original remembers of the colony it calculated last, kept between the orders of a game (#718).
#pragma once

#include <memory>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// The memory for the next calculation of the session's save: the kept one, that of a load when there is none for this
// save, switched off with fix.economy.job_memory.
[[nodiscard]] sim::JobMemory jobs_remembered(const Session& session, const sim::TurnState& state,
                                             const sim::TurnRules& rules);

// Keeps the memory a calculation left for the save it made.
void remember_jobs(Session& session, std::shared_ptr<const save::SaveFile> of, const sim::JobMemory& memory);

// The save was replaced by a copy with another mark of a screen: the memory goes along.
void keep_jobs(Session& session, const std::shared_ptr<const save::SaveFile>& before);

}  // namespace openmoo2::app
