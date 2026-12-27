// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the build lists (#295) need of an open build screen; defined beside open_build_screen (app.cpp).
#include <cstdint>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/ui/build_screen.hpp"

namespace openmoo2::app {

// The build screen's view of a colony of the viewer: its queue and what can be built. `session` has a save and rules.
[[nodiscard]] Expected<sim::BuildScreenView, std::string> read_build_view(const Session& session, std::uint16_t colony);
// Sends the edits of the open screen as its OK does; true when there were none or the command was taken. A refused one
// is told on the screen.
[[nodiscard]] bool store_build_edits(Session& session, ui::BuildScreen& screen);
// The screen shows the queue the game has now.
void show_build_queue(Session& session, ui::BuildScreen& screen);

}  // namespace openmoo2::app
