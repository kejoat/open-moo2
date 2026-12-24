// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The job values the original remembers of the colony it calculated last, kept between the orders of a game (#718).
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// The memory for the next calculation of the session's save: the kept one, that of a load when there is none for this
// save, switched off with fix.economy.job_memory.
[[nodiscard]] sim::JobMemory jobs_remembered(const Session& session, const sim::TurnState& state,
                                             const sim::TurnRules& rules);

// The memory as the session's game uses it: the rating of the colonies looks at it only in Classic (#975). For values
// that come from a text, which does not say it.
[[nodiscard]] sim::JobMemory jobs_of_game(const Session& session, sim::JobMemory memory);

// Whether the session has a memory of its own for its save; without one it is that of a load.
[[nodiscard]] bool own_jobs(const Session& session);

// The memory as numbers with blanks between them, for a recording and a turn that waits in a save (#1028), and back;
// nothing for a text that is none. Every set: colony, empire, a bit for each kind of people it knows, their values.
[[nodiscard]] std::string jobs_text(const sim::JobMemory& memory);
[[nodiscard]] std::optional<sim::JobMemory> jobs_from_text(std::string_view text);

// Keeps the memory a calculation left for the save it made.
void remember_jobs(Session& session, std::shared_ptr<const save::SaveFile> of, const sim::JobMemory& memory);

// The save was replaced by a copy with another mark of a screen: the memory goes along.
void keep_jobs(Session& session, const std::shared_ptr<const save::SaveFile>& before);

}  // namespace openmoo2::app
