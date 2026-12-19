// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The leader that offers to join after a turn (docs/re/turn-reports.md, probe 6; issue #247).
#include <functional>
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The hire popup when a leader waits for the viewer's answer, else nothing. The answer goes out as a command, then
// `answered` runs (the map shows the new treasury and arms its next prompt).
[[nodiscard]] std::optional<ui::Transition> leader_offer_prompt(Session& session, std::function<void()> answered);

}  // namespace openmoo2::app
