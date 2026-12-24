// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Drawing of the second group of overlays (#170, docs/design/overlays.md): unexplored stars, growth, production and the
// ships' range on the galaxy map, net output in the colonies list, distances in the planets list, turns in the research
// box. Each function draws over the finished original picture and only
// what its switch asks for, so a screen that does not call it keeps the original's pixels.
#include <cstdint>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/research_screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

class MapFigures;  // src/map_figures.hpp

// The map layers `unexplored`, `colony_state` and `production`; the surface's clip is the map window. `figures` finds
// room for them at the window's edges (#890) and knows what stands there already; null = only these are known.
void draw_star_marks(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view,
                     const MapViewport& viewport, const MapOverlays& overlays, MapFigures* figures = nullptr);

// The map layer `ship_range`: one dotted outline around everything the viewer's ships can reach from a star of
// MapOverlayView::supply. While the panel of an own fleet is open, it is the range of that fleet. Nothing without a
// limit. Black holes in the way and wormholes are not in the outline.
void draw_ship_range(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport,
                     const MapOverlays& overlays);

// Food, industry and research left after the upkeep, at the right end of each job column of the visible rows.
void draw_net_output(Surface& surface, const render::FontSet& fonts, const sim::ColoniesListView& view,
                     const ColoniesListState& state, const ColoniesListLayout& layout = {});

// The parsecs to the nearest own colony (per star), under the size column of the visible rows.
void draw_distances(Surface& surface, const render::FontSet& fonts, const sim::PlanetsListView& view,
                    const PlanetsListState& state, const std::vector<std::int16_t>& parsecs,
                    const PlanetsListLayout& layout = {});

// "about N turns" in every slot of the research box that has a figure.
void draw_research_turns(Surface& surface, const render::FontSet& fonts, const ResearchTurns& turns, Language language,
                         ResearchMode mode = ResearchMode::box);

// The chance of a breakthrough at the end of this turn (#703): at the left edge of the dark field in every slot's
// heading, the points stay at its right edge. A slot without a chance has no figure. `research_chance_room`: the pixels
// the points leave for it.
[[nodiscard]] std::int32_t research_chance_room(const render::FontSet& fonts, std::string_view cost);
void draw_research_chances(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state,
                           const ResearchChances& chances);

}  // namespace openmoo2::ui
