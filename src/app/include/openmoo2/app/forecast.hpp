// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The battle forecast on the screens (#303, #888, docs/design/battle-forecast.md). Remake only (comfort
// `battle_forecast`, off by default). Reads only: the game and its generator stay untouched.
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
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {

// The forecast in words: the lines of the strip in the codes of the fonts, and what was counted (UTF-8) for the box at
// the pointer.
struct ForecastWords {
    std::vector<std::string> lines{};
    std::string parts{};
};

// For the window that asks whom to attack at `star`: one line for every fleet or colony `human` can attack there, then
// what the estimate assumes. `game` and `tables` are the game as the battle step sees it. Empty: comfort off or nobody
// to fight.
[[nodiscard]] ForecastWords target_forecast(Session& session, const save::SaveFile& game,
                                            const sim::EconomyState& tables, int star, int human);

// For the fleet panel: the marked ships against what the player sees of monsters and of the fleets and colonies of
// empires at war at `star`. Empty: comfort off, no armed ship marked or nobody there.
[[nodiscard]] std::vector<std::string> panel_forecast(Session& session, const std::vector<std::uint16_t>& marked,
                                                      std::size_t star);

// The last line of the strip: what the estimate assumes about these enemies (owner numbers; 8 and up are no empires).
[[nodiscard]] std::string forecast_assumption(const sim::EmpireLayout& layout, Language language,
                                              const std::set<int>& enemies);

// At most `rows` lines: what does not fit goes to the box at the pointer, first the assumption, then the heading.
// `counted` = the rows the lines take when drawn; without it one row a line (#1843: a long line takes two).
[[nodiscard]] ForecastWords fit_rows(const Session& session, ForecastWords words, std::size_t rows,
                                     const std::function<std::size_t(const std::vector<std::string>&)>& counted = {});

// The words as a strip under a window with its corner at `origin`; empty when there is nothing to say.
[[nodiscard]] ui::TargetFooter forecast_footer(Session& session, ForecastWords words, render::Point origin);

}  // namespace openmoo2::app
