// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The texts of the tooltips (#234, comfort setting `tooltips`): what a picture without a word stands for and the number
// behind it, only what the viewer already knows. Pure functions from a screen point to a text ("" = nothing there), so
// tests need no window; ComfortLayer draws them. English and German are the remake's own words; the units are those of
// `data_language` (Assets::language, units.hpp), as in the box the text is about (#885).
#include <cstdint>
#include <optional>
#include <string>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/map_values.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/map_bar.hpp"
#include "openmoo2/ui/wide_colony.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

struct ColoniesListState;

// The galaxy map's five pictures at the right border of a canvas: money, command points, food,
// freighters, research. The numbers are the ones the panel itself shows (GalaxyView::values).
[[nodiscard]] std::string map_panel_tooltip(render::Point at, render::Size canvas, const sim::MapValues& values,
                                            Language language, unsigned data_language);
// The two new buttons of the map's bar (#1892): the tooltip, and the box of a right click with its title. `key`: the
// name of the key that does the same, empty = none.
[[nodiscard]] std::string bar_button_tooltip(BarButton button, const std::string& key, Language language);
struct BarButtonHelp {
    std::string title;
    std::string text;
};
// A turning picture of the encyclopedia (#2499, #2839): what a click on it does now.
[[nodiscard]] std::string book_motion_tooltip(bool moving, Language language);
// The button "known" beside its search (#2808), too.
[[nodiscard]] std::string book_known_tooltip(bool on, Language language);
// The same for CODEX on the information screen (#2480), which no setting of its own takes away.
[[nodiscard]] BarButtonHelp info_codex_help(const std::string& key, Language language);
// `own_ships`: false = Tactical Combat is off, the game designs the ships itself.
[[nodiscard]] BarButtonHelp bar_button_help(BarButton button, const std::string& key, Language language,
                                            bool own_ships = true);
// A fleet icon of the galaxy map: whose, how many ships the viewer sees and the turns left of a moving one.
[[nodiscard]] std::string fleet_tooltip(const sim::FleetSight& fleet, sim::PlayerId viewer, Language language);
// The icon rows of the colony screen: money, food, industry and research at the left, the morale (in steps of 5 %, when
// it is known) and the three jobs in the middle. What a click opens is named (#2382).
[[nodiscard]] std::string colony_tooltip(render::Point at, const sim::ColonyView& view, Language language,
                                         unsigned data_language, const ColonyPlaces& places = {},
                                         std::optional<int> morale = std::nullopt);
// The colonies list: the colonists of a row by job with what they make, the columns of a wide canvas and the icon rows
// of the selected colony.
[[nodiscard]] std::string colonies_list_tooltip(render::Point at, const ColoniesListState& state,
                                                const sim::ColoniesListView& view, Language language,
                                                unsigned data_language, const ColoniesListLayout& layout = {});

// One line about production kind `kind` (0 food, 1 industry, 2 research, 3 money), e.g. "Food: 16 made, 15 eaten".
[[nodiscard]] std::string production_line(const sim::ColonyView& view, std::size_t kind, Language language,
                                          unsigned data_language);

}  // namespace openmoo2::ui
