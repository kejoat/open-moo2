// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The question for the home star's name over the galaxy map of turn 0 (docs/re/new-game.md): after a new game was
// made, and again after every load of a save that still stands at turn 0.
#include <cstddef>
#include <functional>
#include <optional>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::app {

// The star of the viewer's capital in the session's save.
[[nodiscard]] std::optional<std::size_t> capital_star(const Session& session);

// Arms the map to ask for the home star's name, with `name` filled in.
void ask_home_star_name(Session& session, ui::GalaxyMapScreen& map, std::size_t star, std::string name);

// The boxes that wait at the start of a game (the scripts of mods, #2801), one after the other, then `then`: the
// question above. A save made while one is open lets it come again. Without a box `then` comes at once.
void ask_behind_reports(Session& session, ui::GalaxyMapScreen& map, std::function<void(ui::GalaxyMapScreen&)> then);

// The same question for the session's loaded save: the star of the viewer's capital. Without one nothing is asked.
void ask_loaded_home_star_name(Session& session, ui::GalaxyMapScreen& map);

}  // namespace openmoo2::app
