// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Remake: speed, range and command points under the fleets screen's ship grid.
#include "openmoo2/ui/fleet_figures.hpp"

#include <cstddef>
#include <cstdint>
#include <format>

#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {

// The line of figures in the language.
std::string fleet_figures_text(const sim::FleetFigures& f, Language language) {
    const bool de = language == Language::german;
    const std::string range = f.range < sim::kUnlimitedRange ? std::format("{} pc", f.range)
                              : de                           ? std::string{"unbegrenzt"}
                                                             : std::string{"unlimited"};
    return de ? std::format("Tempo {}   Reichweite {}   Kommando {}", f.speed, range, f.command)
              : std::format("Speed {}   Range {}   Command {}", f.speed, range, f.command);
}

// Draws it for an own fleet.
void draw_fleet_figures(Surface& surface, const render::FontSet& fonts, const sim::FleetsView& view,
                        const FleetsState& state, Language language, const FleetsLayout& layout) {
    // The bare strip between the grid and the buttons.
    constexpr std::int32_t kTop = 361;
    const std::int32_t down = layout.grid_down() + (layout.down() - layout.grid_down()) / 2;
    if (!fleets_shows_own(view, state)) {
        return;
    }
    const auto figures = sim::fleet_figures(view.ships[static_cast<std::size_t>(state.icon)], state.selected);
    if (!figures) {
        return;
    }
    const ColourFinder finder(surface.palette());
    render::TextStyle style;
    style.font = 2;
    style.colours.fill(finder.closest({50, 51, 54}));
    style.outline_style = 1;
    style.outline_colour = style.colours[0] = finder.closest({0, 0, 0});
    const std::string text = fleet_figures_text(*figures, language);
    surface.clear_clip();
    render::draw_text(surface.pixels(), fonts, style,
                      {layout.grid_middle() - render::text_width(fonts, style, text) / 2, kTop + down}, text, nullptr);
}

}  // namespace openmoo2::ui
