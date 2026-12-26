// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which game was running, for a crash report (#1344): kept beside the session, because a report must not read the
// session itself (it may be written on another thread, in the middle of a change).
#include <string_view>

#include "openmoo2/core/crash.hpp"

namespace openmoo2::app {

struct Session;

// Called with every picture: some numbers of the game and the name of the open screen, no names and no folders.
void note_running_game(const Session& session, std::string_view screen) noexcept;

// The lines for the report: screen, rules, stardate, empires, player, generator state. "game: none" before the first
// one.
[[nodiscard]] crash::AppInfo running_game_info();

}  // namespace openmoo2::app
