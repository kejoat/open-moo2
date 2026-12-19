// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Colonists carried on the colonies list (issue #251, docs/re/colony-jobs.md): what a pick-up shows, the questions, the
// refusal and the report of colonists sent to another colony, and the orders at the end.
#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"

namespace openmoo2::app {

// `session` has to outlive the screen that gets the handlers.
[[nodiscard]] ui::ColoniesListScreen::ColonistHandlers colonist_handlers(Session& session);

}  // namespace openmoo2::app
