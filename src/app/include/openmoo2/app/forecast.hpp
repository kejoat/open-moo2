// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The battle forecast on the screens (#303, docs/design/battle-forecast.md). Remake only (comfort `battle_forecast`,
// off by default). Reads only: the game and its generator stay untouched.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {

// For the window that asks whom to attack at `star`: one line for every side `human` can attack there, then what the
// estimate assumes. `game` and `tables` are the game as the battle step sees it. Empty: comfort off or nobody to fight.
[[nodiscard]] std::vector<std::string> target_forecast(Session& session, const save::SaveFile& game,
                                                       const sim::EconomyState& tables, int star, int human);

// For the fleet panel: the marked ships against what the player sees of monsters and of fleets of empires at war at
// `star`. Empty: comfort off, no armed ship marked or no such fleet there.
[[nodiscard]] std::vector<std::string> panel_forecast(Session& session, const std::vector<std::uint16_t>& marked,
                                                      std::size_t star);

// The last line of the strip: what the estimate assumes about these enemies (owner numbers; 8 and up are no empires).
[[nodiscard]] std::string forecast_assumption(const sim::EmpireLayout& layout, Language language,
                                              const std::set<int>& enemies);

// The lines as a strip under a window with its corner at `origin`; empty when there is nothing to say.
[[nodiscard]] std::function<void(ui::Surface&)> forecast_footer(Session& session, std::vector<std::string> lines,
                                                                render::Point origin);

}  // namespace openmoo2::app
