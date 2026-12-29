// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/more_overlays.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>

#include "map_figures.hpp"
#include "map_star_names.hpp"
#include "openmoo2/sim/star_colonies.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/map_growth.hpp"
#include "openmoo2/ui/map_lines.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kSmallFont = 1;

// A 7 x 7 picture as text, '#' = set. Our own drawings: the game has no picture this small for these things.
using Glyph = std::array<std::string_view, 7>;
constexpr Glyph kGrows{".......", "...#...", "..###..", ".#####.", "#######", ".......", "......."};
constexpr Glyph kShrinks{".......", "#######", ".#####.", "..###..", "...#...", ".......", "......."};
constexpr Glyph kFull{".......", ".......", "#######", ".......", "#######", ".......", "......."};
constexpr Glyph kPickaxe{".####..", "....##.", "....###", "...#.##", "..#...#", ".#....#", "#......"};
constexpr std::int32_t kGlyphSide = 7;  // not an empire: pixels

// A small glyph with an outline, inside the clip.
void draw_glyph(Surface& surface, const Glyph& glyph, render::Point at, std::uint8_t colour, std::uint8_t outline) {
    const render::ClipRect clip = *surface.clip();
    render::Framebuffer8& fb = surface.pixels();
    const auto plot = [&](std::int32_t x, std::int32_t y, std::uint8_t c) {
        if (x >= clip.x1 && x <= clip.x2 && y >= clip.y1 && y <= clip.y2) {
            fb.fill_rect({x, y, 1, 1}, c);
        }
    };
    const auto for_each = [&](const auto& what) {
        for (std::int32_t y = 0; y < kGlyphSide; ++y) {
            for (std::int32_t x = 0; x < kGlyphSide; ++x) {
                if (glyph[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == '#') {
                    what(at.x + x, at.y + y);
                }
            }
        }
    };
    for_each([&](std::int32_t x, std::int32_t y) {
        for (std::int32_t d = 0; d < 9; ++d) {
            plot(x + d % 3 - 1, y + d / 3 - 1, outline);
        }
    });
    for_each([&](std::int32_t x, std::int32_t y) { plot(x, y, colour); });
}

// One-colour text style with an outline.
render::TextStyle outlined(std::size_t font, std::uint8_t colour, std::uint8_t outline) {
    render::TextStyle style;
    style.font = font;
    style.colours.fill(colour);
    style.colours[0] = outline;
    style.outline_style = 1;
    style.outline_colour = outline;
    return style;
}

}  // namespace

// Marks at the stars: unexplored, colony growth, production.
void draw_star_marks(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view,
                     const MapViewport& viewport, const MapOverlays& overlays, MapFigures* figures) {
    const OverlaySettings& on = overlays.settings;
    if (!art.fonts || !surface.clip() || (!on.unexplored && !on.colony_state && !on.production)) {
        return;
    }
    const ColourFinder finder(surface.palette());
    const std::uint8_t black = finder.closest({0, 0, 0});
    const std::uint8_t green = access_mark(surface, true, finder.closest({16, 52, 16}));
    const std::uint8_t yellow = finder.closest({58, 52, 12});
    const std::uint8_t red = access_mark(surface, false, finder.closest({60, 14, 10}));
    const std::uint8_t grey = finder.closest({44, 45, 49});
    const render::FontSet& fonts = *art.fonts;
    const auto width = [&](std::string_view words) {
        return render::text_width(fonts, outlined(kSmallFont, grey, black), words);
    };
    const auto text = [&](render::Point at, std::string_view words, std::uint8_t colour) {
        render::draw_text(surface.pixels(), fonts, outlined(kSmallFont, colour, black), at, words, &*surface.clip());
    };
    MapFigures only_these{*surface.clip(), {}};
    MapFigures& places = figures != nullptr ? *figures : only_these;
    const std::int32_t text_height = fonts.faces[kSmallFont].height;
    constexpr render::Size kGlyph{kGlyphSide, kGlyphSide};
    const auto& colonies = overlays.data.colonies;
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const sim::StarSight& star = view.stars[i];
        const render::Point c = viewport.to_screen(star.x, star.y);
        const std::int32_t half = shown_star_side(viewport, view, i) / 2;
        const std::int32_t below = c.y + half - star.size;  // where the star's name starts
        const FigureStar place{
            .centre = c, .half = half, .name = map_name_box(surface.pixels().size(), art, view, viewport, i)};
        // Every unexplored star (#2221); a name in brackets says it already. A star known by its owner shows its name,
        // so the mark stands under that.
        if (on.unexplored && !star.explored && !star.foreign_unexplored &&
            star.spectral != sim::StarClass::black_hole) {
            const std::int32_t wide = width("?");
            const std::int32_t down = star.name_tone == sim::NameTone::hidden ? 1 : map_name_height(art, viewport) + 2;
            text(places.at_star(place, {wide, text_height}, {c.x + 1 - wide / 2, below + down}), "?", grey);
        }
        if (i >= colonies.size() || colonies[i].colonies == 0) {
            continue;
        }
        const sim::StarColonies& mark = colonies[i];
        const auto beside = [&](const Glyph& glyph, std::uint8_t colour) {
            const render::Point usual{c.x - half - kGlyphSide - 1, c.y - kGlyphSide / 2};
            draw_glyph(surface, glyph, places.at_star(place, kGlyph, usual), colour, black);
        };
        if (on.colony_state && mark.growth == sim::GrowthMark::growing) {
            beside(kGrows, green);
        } else if (on.colony_state && mark.growth == sim::GrowthMark::shrinking) {
            beside(kShrinks, red);
        } else if (on.colony_state && mark.growth == sim::GrowthMark::full) {
            beside(kFull, yellow);
        }
        if (on.production && (mark.idle > 0 || mark.turns > 0)) {
            // Under the star's name, at the window's edge where there is room: how long the first item still takes; a
            // red mark when a colony builds nothing.
            const std::string turns = mark.turns > 0 ? std::to_string(mark.turns) : std::string{};
            const std::int32_t digits = turns.empty() ? 0 : width(turns) + 2;
            const std::int32_t all = kGlyphSide + 2 + digits + (mark.idle > 0 ? width("!") : 0);
            render::Point at = places.at_star(place, {all, std::max(kGlyphSide, text_height)},
                                              {c.x + 1 - all / 2, below + map_name_height(art, viewport) + 2});
            draw_glyph(surface, kPickaxe, at, grey, black);
            at.x += kGlyphSide + 2;
            text(at, turns, grey);
            at.x += digits;
            if (mark.idle > 0) {
                text(at, "!", red);
            }
        }
    }
}

// Outline of the area ships reach from the supply stars.
void draw_ship_range(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport,
                     const MapOverlays& overlays) {
    if (!overlays.settings.ship_range || !surface.clip()) {
        return;
    }
    std::uint16_t parsecs = overlays.data.ship_range;
    for (const sim::FleetSight& f : view.fleets) {
        parsecs = f.selected && f.owner == view.viewer ? f.range : parsecs;
    }
    if (parsecs == 0 || parsecs >= sim::kUnlimitedRange) {
        return;
    }
    const std::int32_t r = parsecs * sim::kUnitsPerParsec;
    const std::uint8_t colour = ColourFinder(surface.palette()).closest(kShipRangeColour);
    const render::ClipRect clip = *surface.clip();
    const auto& supply = overlays.data.supply;
    // A point of one circle that lies inside another one is not part of the outline.
    const auto covered = [&](std::size_t own, std::int32_t x, std::int32_t y) {
        for (std::size_t k = 0; k < supply.size(); ++k) {
            if (k != own && supply[k] < view.stars.size()) {
                const std::int32_t dx = x - view.stars[supply[k]].x;
                const std::int32_t dy = y - view.stars[supply[k]].y;
                if (dx * dx + dy * dy < r * r) {
                    return true;
                }
            }
        }
        return false;
    };
    for (std::size_t k = 0; k < supply.size(); ++k) {
        if (supply[k] >= view.stars.size()) {
            continue;
        }
        const sim::StarSight& star = view.stars[supply[k]];
        const auto plot = [&](std::int32_t dx, std::int32_t dy, bool along_x) {
            const render::Point p = viewport.to_screen(star.x + dx, star.y + dy);
            const bool inside = p.x >= clip.x1 && p.x <= clip.x2 && p.y >= clip.y1 && p.y <= clip.y2;
            constexpr std::int32_t kDot = 2;  // two pixels on, two off
            const auto dot = [](render::Point at, bool columns) { return (columns ? at.x : at.y) / kDot % 2 == 0; };
            if (inside && dot(p, along_x) && !covered(k, star.x + dx, star.y + dy)) {
                surface.pixels().put(p, colour);
            }
            if (inside && viewport.fine && viewport.fine->scale < 10.0) {
                // Closer than a pixel per galaxy unit: the pixels up to the next point of the circle.
                const render::Point next =
                    viewport.to_screen(star.x + dx + (along_x ? 1 : 0), star.y + dy + (along_x ? 0 : 1));
                for (render::Point q = along_x ? render::Point{p.x + 1, p.y} : render::Point{p.x, p.y + 1};
                     (along_x ? q.x < next.x && q.x <= clip.x2 : q.y < next.y && q.y <= clip.y2);
                     along_x ? ++q.x : ++q.y) {
                    if (dot(q, along_x) && !covered(k, star.x + dx, star.y + dy)) {
                        surface.pixels().put(q, colour);
                    }
                }
            }
        };
        for (std::int32_t a = 0, b = r; a <= b; ++a) {
            while (b > 0 && a * a + b * b > r * r) {
                --b;
            }
            for (const std::int32_t x : {a, -a}) {
                for (const std::int32_t y : {b, -b}) {
                    plot(x, y, true);
                    plot(y, x, false);
                }
            }
        }
    }
}

// Net output of each job in the colonies list's cells.
void draw_net_output(Surface& surface, const render::FontSet& fonts, const sim::ColoniesListView& view,
                     const ColoniesListState& state, const ColoniesListLayout& layout) {
    constexpr std::int32_t kDown = 19;  // in the lower right corner of the cell
    constexpr std::int32_t kFromRight = 8;
    const ColourFinder finder(surface.palette());
    const std::uint8_t black = finder.closest({0, 0, 0});
    const std::uint8_t white = finder.closest({56, 57, 60});
    const std::uint8_t red = finder.closest({62, 18, 14});
    surface.clear_clip();
    for (std::size_t r = 0; r < layout.rows() && state.first + r < state.order.size(); ++r) {
        const sim::ColoniesListRow& row = view.rows[state.order[state.first + r]];
        for (std::size_t job = 0; job < sim::kJobCount; ++job) {
            const sim::ProductionRow& made = row.view.production[job];
            const int net = static_cast<std::int16_t>(made.total) - made.spent;
            const render::TextStyle style = outlined(kSmallFont, net < 0 ? red : white, black);
            const std::string text = job == 0 ? std::format("{:+}", net) : std::to_string(net);
            const std::int32_t x = layout.pop_limit[job] - kFromRight - render::text_width(fonts, style, text);
            const std::int32_t y = kListRowTop + kListRowPitch * static_cast<std::int32_t>(r) + kDown;
            render::draw_text(surface.pixels(), fonts, style, {x, y}, text, nullptr);
        }
    }
}

// Each planet's distance in the planets list.
void draw_distances(Surface& surface, const render::FontSet& fonts, const sim::PlanetsListView& view,
                    const PlanetsListState& state, const std::vector<std::int16_t>& parsecs,
                    const PlanetsListLayout& layout) {
    constexpr std::int32_t kDown = 37;  // under the column's second line
    render::TextStyle style;            // the colours of the row's other small lines
    style.font = kSmallFont;
    style.colours.fill(0x41);
    style.colours[0] = 0x40;
    style.colours[2] = 0x43;
    surface.clear_clip();
    for (std::size_t r = 0; r < layout.rows() && state.first + r < state.list.order.size(); ++r) {
        const std::size_t star = view.planets[state.list.order[state.first + r]].star;
        if (star >= parsecs.size() || parsecs[star] == sim::kNoDistance) {
            continue;
        }
        const std::string text = std::format("{} pc", parsecs[star]);
        const std::int32_t x = layout.centre.back() - render::text_width(fonts, style, text) / 2;
        render::draw_text(surface.pixels(), fonts, style, {x, kPlanetRowTop + layout.content_delta(r) + kDown}, text,
                          nullptr);
    }
}

// Turns to finish in each research slot.
void draw_research_turns(Surface& surface, const render::FontSet& fonts, const ResearchTurns& turns, Language language,
                         ResearchMode mode) {
    constexpr std::int32_t kTurnsDy = 84;  // the last line of a slot, at its right border
    const bool de = language == Language::german;
    render::TextStyle style;
    style.font = kResearchTextFont;
    style.colours = research_colours(mode).normal;
    for (std::size_t p = 0; p < turns.size(); ++p) {
        if (!turns[p]) {
            continue;
        }
        const int n = *turns[p];
        const std::string text =
            render::utf8_to_font_text(de ? std::format("etwa {} {}", n, n == 1 ? "Spielzug" : "Spielzüge")
                                         : std::format("about {} turn{}", n, n == 1 ? "" : "s"));
        const render::Point o = research_slot_origin(mode, p);
        const std::int32_t w = render::text_width(fonts, style, text);
        render::draw_text(surface.pixels(), fonts, style, {o.x + kResearchCostRight - (w - 1), o.y + kTurnsDy}, text,
                          nullptr);
    }
}

// What the points leave of the dark field.
std::int32_t research_chance_room(const render::FontSet& fonts, std::string_view cost) {
    constexpr std::int32_t kGap = 4;
    render::TextStyle style;
    style.font = kResearchTextFont;
    return kResearchCostRight + 1 - render::text_width(fonts, style, cost) - kGap - kResearchChanceLeft;
}

// The chance of a breakthrough at the left edge of the dark field that has the points at its right edge, in their
// colours (Q59). Without a chance there is no figure, as on the galaxy map's panel.
void draw_research_chances(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state,
                           const ResearchChances& chances) {
    if (!art.fonts) {
        return;
    }
    const ResearchColourSets& sets = research_colours(art.mode());
    const auto shown = [&](std::size_t p) { return art.slots[p].present && chances[p].value_or(0) > 0; };
    // Beside many points the figures are squeezed, so that the two never touch: all into the narrowest room, so that
    // equal chances look alike.
    std::int32_t room = kResearchCostRight;
    for (std::size_t p = 0; p < chances.size(); ++p) {
        if (shown(p)) {
            room = std::min(room, research_chance_room(*art.fonts, art.slots[p].cost));
        }
    }
    for (std::size_t p = 0; p < chances.size(); ++p) {
        const ResearchSlotArt& slot = art.slots[p];
        if (!shown(p)) {
            continue;
        }
        render::TextStyle style;
        style.font = kResearchTextFont;
        style.colours = state.slot == p ? sets.hover : slot.target ? sets.target : sets.normal;
        const render::Point o = research_slot_origin(art.mode(), p);
        render::draw_squeezed_text(surface.pixels(), *art.fonts, style,
                                   {o.x + kResearchChanceLeft, o.y + kResearchCostDy}, std::format("{}%", *chances[p]),
                                   room);
    }
}

}  // namespace openmoo2::ui
