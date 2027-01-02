// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Colonists carried on the colonies list (issue #251, docs/re/colony-jobs.md): what a pick-up shows, the questions, the
// refusal and the report of colonists sent to another colony, and the orders at the end.
#include <cstdint>
#include <functional>
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"

namespace openmoo2::app {

// What the screen under the boxes of colonists that are sent away has to know.
struct SendingScreen {
    // The order is given, or nobody goes: the colonists still in hand and whether a question was asked. Called before
    // the report opens.
    std::function<void(std::optional<ui::CarriedColonists>, bool asked)> done{};
    // The refusal opens; the first `sent` colonists (at least one) go when it closes.
    std::function<void(std::uint8_t sent)> refused{};
    // The report was closed.
    std::function<void()> reported{};
};

// The colonists in hand are put down in the colony `to` as `job` (sim::kKeepJob = as what they are): the order for
// their own colony, or the questions, the refusal, the order and the report for another one. `session` has to outlive
// the boxes.
[[nodiscard]] ui::Transition drop_carried(Session& session, ui::CarriedColonists carried, std::uint16_t to,
                                          std::int8_t job, const SendingScreen& screen);

// `session` has to outlive the screen that gets the handlers.
[[nodiscard]] ui::ColoniesListScreen::ColonistHandlers colonist_handlers(Session& session);
// The pictures of the colonies list: the Remake has a tidied scroll bar (#2987).
[[nodiscard]] Expected<std::shared_ptr<const ui::ColoniesListArt>, std::string> colonies_art(
    const Session& session, const sim::ColoniesListView& view);

}  // namespace openmoo2::app
