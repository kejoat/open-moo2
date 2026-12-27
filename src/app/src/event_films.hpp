// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The small films of events in their window over the galaxy map (docs/re/videos.md "Event clips", #225, #260).
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The film `clip` in its window. Without a sound sink the program plays no films: an error, as for a missing file.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> event_film(Session& session, std::string_view clip);

// The video of the player's data that shows this kind of film.
[[nodiscard]] std::string_view battle_film_clip(sim::BattleFilm::Kind kind) noexcept;

// The text of the box after the film of the beaten guardian: the message, then a line per technology.
[[nodiscard]] std::string guardian_reward_text(std::string_view message, const std::vector<std::string>& techs);

// The film of the battle step and, for the beaten guardian, the box that follows it. A film that cannot be played is
// left out; an error when nothing is left to show. `lost`: gets the reason when a part is left out and the rest shown.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> battle_film_screen(Session& session,
                                                                                    const sim::BattleFilm& film,
                                                                                    std::string* lost = nullptr);

}  // namespace openmoo2::app
