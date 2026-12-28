// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The leader that offers to join after a turn (docs/re/turn-reports.md, probe 6; issue #247).
#include <functional>
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/leader_skill_help.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::app {

// The help of a leader's skill lines (#1872); nothing in the Classic program.
[[nodiscard]] ui::SkillHelp skill_help(Session& session, ui::BoxPlace place);

// The hire popup when a leader waits for the viewer's answer, else nothing. The answer goes out as a command, then
// `answered` runs (the map shows the new treasury and arms its next prompt).
[[nodiscard]] std::optional<ui::Transition> leader_offer_prompt(Session& session, std::function<void()> answered);

}  // namespace openmoo2::app
