// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/planets_list_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/more_overlays.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/wide_columns.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kPlntsum = "PLNTSUM.LBX";
constexpr std::size_t kListPointers = 6;  // the palette whose mouse pointers the list takes
constexpr std::size_t kEntrySort = 1;     // 1..3
constexpr std::size_t kEntryFilter = 4;   // 4..8
constexpr std::size_t kEntryColony = 9;
constexpr std::size_t kEntryOutpost = 10;
constexpr std::size_t kEntryUp = 11;
constexpr std::size_t kEntryDown = 12;
constexpr std::size_t kEntryTrack = 13;
constexpr std::size_t kEntryReturn = 14;
constexpr std::size_t kEntryStars = 15;      // 15..25
constexpr std::size_t kEntryPlanets = 26;    // 26 + climate * 5 + size
constexpr std::size_t kEntryShipIcons = 76;  // 76..83 by empire colour

// H string numbers (docs/re/planets-list.md "Texts"): printf formats of the rows.
constexpr std::size_t kHFood = 0x141;
constexpr std::size_t kHPenalty = 0x142;
constexpr std::size_t kHMaxPop = 0x143;
constexpr std::size_t kHMinerals = 0x152;
constexpr std::size_t kHBlackHole = 0x145;
constexpr std::size_t kHUnexplored = 0x94;
constexpr std::size_t kHNoUndoColony = 0x149, kHNoUndoOutpost = 0x14A;  // the ship's order cannot be undone
constexpr std::size_t kHBlockedByHole = 0x144;                          // "... blocks travel to %s"
constexpr std::size_t kHCannotReach = 0x146;
constexpr std::size_t kHUnreachableStar = 0x147;
// 0x148 (out of range) exists in the record table but the remake's send mode does not use it yet.
constexpr std::size_t kHTurnTo = 0x150;           // %d turn to  (0x151: turns)
constexpr std::size_t kHTurnToName = 0x69;        // %d turn to %s (0x6a: turns)
constexpr std::size_t kHNoPlanetsInStar = 0x14f;  // H string of the warning box for a map star without listed planets
constexpr std::size_t kHEtaOnly = 0x14b;          // eta, %d turn, (0x14c: turns)

constexpr std::size_t kShipLetterFont = 0;  // the letters of the waiting ships on the small map
constexpr std::int32_t kNameWidth = 86;     // the planet name is fitted to this width
constexpr std::int32_t kClimateWidth = 65;  // and the climate word to this one

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The text colours of a row (docs/re/planets-list.md "Text colours"): `owner` is the colour number of the empire that
// has a colony on the planet; state 0 normal, 1 pointer on the row, 2 pointer on a row that cannot be reached.
Colours row_colours(const Surface& surface, std::optional<std::uint8_t> owner, int state, bool new_colours) {
    std::uint8_t a = 0;
    std::uint8_t c = 0;
    std::uint8_t two = 0;
    if (owner) {
        const EmpireInk ink(surface.palette(), kPlanetsEmpires, *owner);
        const int base = 0xCF + 6 * static_cast<int>(ink.row());
        a = ink(base);
        c = ink(base + (state == 0 ? 4 : state == 1 ? 5 : 3));
        // With new colours the second shades of the ramps hold them (kPlanetsSpare): the third one is as good.
        const int darkest = new_colours ? 2 : 1;
        two = ink(base + (state == 0 ? 2 : state == 1 ? 3 : darkest));
    } else if (state == 0) {
        a = 0x40;
        c = 0x41;
        two = 0x43;
    } else if (state == 1) {
        a = 0x40;
        c = 0xFF;
        two = 0x42;
    } else {
        a = 0;
        c = 0x8A;
        two = 0x40;
    }
    Colours colours{};
    colours[0] = a;
    for (std::size_t i = 1; i < colours.size(); ++i) {
        colours[i] = c;
    }
    colours[2] = two;
    return colours;
}

// A text style of this screen: no outline or shadow.
render::TextStyle make_style(std::size_t font, const Colours& colours) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = 0;  // no outline or shadow on this screen (captures)
    return s;
}

// The original's fitted font: from `font` and spacing `spacing` the spacing shrinks to 1, then the next smaller font
// restarts at the full spacing, until the text is narrower than `width`; the last font tried is the smallest allowed.
render::TextStyle fitted_style(const render::FontSet& fonts, const Colours& colours, std::string_view text,
                               std::size_t font, std::int32_t spacing, std::int32_t width, std::size_t min_font) {
    render::TextStyle style = make_style(font, colours);
    std::int32_t s = spacing;
    for (;;) {
        style.hspace = s;
        if (render::text_width(fonts, style, text) < width) {
            return style;
        }
        --s;
        if (s < 1) {
            if (style.font <= min_font) {
                return style;
            }
            --style.font;
            s = spacing;
        }
    }
}

// Centred print: the string's left edge is `x` minus half its width (integer), `y` is the top of the glyphs.
void text_centered_print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                         std::int32_t y, std::string_view text) {
    const std::int32_t left = x - render::text_width(fonts, style, text) / 2;
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {left, y}, text, clip ? &*clip : nullptr);
}

std::int32_t face_height(const render::FontSet& fonts, std::size_t font) {
    return fonts.faces[font].height;
}

// A place at the right that also moves down on a taller canvas.
render::Point placed(render::Point at, const PlanetsListLayout& layout) {
    return {at.x + layout.extra(), at.y + layout.down()};
}

// Draws a picture that may be missing.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// A row text of the data with its number filled in.
std::string format_h(const PlanetsListTexts& texts, std::size_t number, std::int32_t value) {
    return format_game_text(texts.h_string(number), std::array<FormatArg, 1>{value});
}

std::string format_name_line(std::string_view label) {
    return std::format("({})", label);
}

// Where a row stands and how it is coloured.
struct RowPlace {
    std::int32_t y = 0;
    int state = 0;
    Colours colours{};
};

// Words in the middle of a table cell: on one line when they fit, else one word below the other.
void print_cell(Surface& surface, const render::FontSet& fonts, const Colours& colours, std::int32_t middle,
                std::int32_t width, std::int32_t y, std::string_view words) {
    constexpr std::int32_t kCellHeight = 50;
    std::vector<std::string_view> lines{words};
    if (render::text_width(fonts, make_style(2, colours), words) >= width) {
        lines.clear();
        for (std::size_t from = 0; from < words.size();) {
            const std::size_t to = std::min(words.find(' ', from), words.size());
            if (to > from) {
                lines.push_back(words.substr(from, to - from));
            }
            from = to + 1;
        }
    }
    const std::int32_t pitch = face_height(fonts, 2) + 2;
    std::int32_t top = y + (kCellHeight - pitch * static_cast<std::int32_t>(lines.size())) / 2 - 2;
    for (const std::string_view line : lines) {
        text_centered_print(surface, fonts, fitted_style(fonts, colours, line, 2, 2, width, 1), middle, top, line);
        top += pitch;
    }
}

// The columns of a wide canvas: the way to the nearest own colony, the planet's special and who lives there or guards
// the star. The last two stand with the planet's name when there is no room for a column.
void draw_added_columns(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListPlanet& p,
                        const RowPlace& row, const PlanetsListWide& wide) {
    const render::FontSet& fonts = *art.fonts;
    for (const PlanetsListLayout::Column& column : wide.layout.columns) {
        std::string words;
        switch (column.what) {
            case PlanetColumn::distance:
                if (wide.parsecs != nullptr && p.star < wide.parsecs->size() &&
                    (*wide.parsecs)[p.star] != sim::kNoDistance) {
                    words = std::format("{} pc", (*wide.parsecs)[p.star]);
                }
                break;
            case PlanetColumn::special:
                words = p.special != 0 ? art.texts.e_string(kPlanetSpecialWordBase + p.special) : std::string{};
                break;
            case PlanetColumn::owner:
                words = p.colony_owner != sim::kNoColonyOwner || p.guarded ? p.colony_label : std::string{};
                break;
        }
        surface.set_clip({column.x + 2, row.y, column.x + column.w - 2, row.y + 49});
        print_cell(surface, fonts, row.colours, column.x + column.w / 2, column.w - 6, row.y, words);
        surface.clear_clip();
    }
}

// Headings of the wide canvas's extra columns.
void draw_added_headings(Surface& surface, const PlanetsListArt& art, const PlanetsListLayout& layout) {
    constexpr std::int32_t kMiddle = 24;
    constexpr HeadingLook kLight{.letters = kHeadingLetters,
                                 .colours = {.body = {54, 55, 54}, .shadow = formats::Vga6{2, 2, 2}}};
    const Language language = art.german ? Language::german : Language::english;
    for (const PlanetsListLayout::Column& column : layout.columns) {
        const ColumnHeading& heading = column.what == PlanetColumn::distance  ? kDistanceHeading
                                       : column.what == PlanetColumn::special ? kSpecialHeading
                                                                              : kOwnerHeading;
        draw_column_heading(surface, heading, language, kLight, {column.x + column.w / 2, kMiddle}, column.w - 12);
    }
}

// One row (docs/re/planets-list.md "Rows"): `r` is the visible row, `p` the listed planet.
void draw_row(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListPlanet& p, std::size_t r, int state,
              const PlanetsListWide& wide) {
    const PlanetsListLayout& layout = wide.layout;
    const auto [planet_x, climate_x, gravity_x, minerals_x, size_x] = layout.centre;
    const std::int32_t name_growth = layout.growth[0];
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t y0 = kPlanetRowTop + layout.content_delta(r);
    const std::optional<std::uint8_t> owner =
        p.colony_owner != sim::kNoColonyOwner ? std::optional<std::uint8_t>{p.colony_colour} : std::nullopt;
    const Colours colours = row_colours(surface, owner, state, art.new_colours);

    // The planet picture, centred in the cell's 86 x 25 box.
    const std::size_t key = static_cast<std::size_t>(p.climate) * 5 + std::min<std::size_t>(p.size, 4);
    if (const auto pic = art.planets.find(key); pic != art.planets.end() && pic->second) {
        const render::Size size = pic->second->size;
        draw_sprite(surface, pic->second,
                    {kPlanetFieldLeft + (86 + name_growth - size.w) / 2, y0 + 6 + (25 - size.h) / 2});
    }

    if (owner) {  // left of the planet, under the line of the special
        draw_empire_sign(surface, {kPlanetFieldLeft + 6, y0 + 20}, *owner);
    }

    // Special line, name and the owner / guardian line, clipped to the name column.
    surface.set_clip({kPlanetFieldLeft, y0, 104 + name_growth, y0 + layout.row_delta(r + 1)});
    if (p.special != 0 && layout.column(PlanetColumn::special) == nullptr) {
        text_centered_print(surface, fonts, make_style(1, colours), planet_x, y0,
                            art.texts.e_string(kPlanetSpecialWordBase + p.special));
    }
    const std::int32_t h2 = face_height(fonts, 2);
    const render::TextStyle name_style = fitted_style(fonts, colours, p.name, 2, 2, kNameWidth + name_growth, 1);
    text_centered_print(surface, fonts, name_style, planet_x, y0 + 50 - 2 * face_height(fonts, name_style.font),
                        p.name);
    if ((owner || p.guarded) && layout.column(PlanetColumn::owner) == nullptr) {
        const render::TextStyle small = make_style(1, colours);
        text_centered_print(surface, fonts, small, planet_x, y0 + 50 - face_height(fonts, 1) - 2,
                            format_name_line(p.colony_label));
    }
    surface.clear_clip();

    // The four facts columns share one baseline.
    const std::int32_t base = y0 + (50 - 2 * h2) / 2 - 4;
    const std::string climate = art.texts.e_string(kPlanetClimateWords[std::min<std::size_t>(p.climate, 9)]);
    const render::TextStyle climate_style =
        fitted_style(fonts, colours, climate, 2, 2, kClimateWidth + layout.growth[1], 1);
    text_centered_print(surface, fonts, climate_style, climate_x, base, climate);
    text_centered_print(surface, fonts, make_style(1, colours), climate_x,
                        base + face_height(fonts, climate_style.font) + 4, format_h(art.texts, kHFood, p.food));

    const std::string gravity = art.texts.e_string(kPlanetGravityWords[std::min<std::size_t>(p.gravity, 2)]);
    const render::TextStyle font2 = make_style(2, colours);
    if (p.gravity_penalty == 0) {
        text_centered_print(surface, fonts, font2, gravity_x, base + h2 / 2, gravity);
    } else {
        text_centered_print(surface, fonts, font2, gravity_x, base, gravity);
        text_centered_print(surface, fonts, make_style(1, colours), gravity_x, base + h2 + 4,
                            format_h(art.texts, kHPenalty, p.gravity_penalty));
    }

    text_centered_print(surface, fonts, font2, minerals_x, base,
                        art.texts.e_string(kPlanetMineralWords[std::min<std::size_t>(p.richness, 4)]));
    text_centered_print(surface, fonts, make_style(1, colours), minerals_x, base + h2 + 4,
                        format_h(art.texts, kHMinerals, p.minerals));
    text_centered_print(surface, fonts, font2, size_x, base,
                        art.texts.e_string(kPlanetSizeWords[std::min<std::size_t>(p.size, 4)]));
    text_centered_print(surface, fonts, make_style(1, colours), size_x, base + h2 + 4,
                        format_h(art.texts, kHMaxPop, p.max_population));
    draw_added_columns(surface, art, p, {.y = y0, .state = state, .colours = colours}, wide);
}

// The small ship icon in the bottom corner of a row whose planet a ship of the viewer is on its way to colonise
// (docs/re/planets-list.md "Ship icons"): the colony ship's at the right corner, the outpost ship's at the left one.
// The first ship of the kind with a colonise order for the row's planet that its trip planner can bring there, else -1.
std::int32_t ship_for_planet(const sim::PlanetsListView& view, const sim::PlanetsListPlanet& p, std::uint8_t kind) {
    for (std::size_t i = 0; i < view.ships.size(); ++i) {
        const sim::PlanetsListShip& ship = view.ships[i];
        if (ship.kind == kind && ship.colonise_planet == static_cast<std::int16_t>(p.planet) &&
            p.star < ship.eta.size() && ship.eta[p.star] < 128) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// The place of a row's ship icon of `size`.
render::Rect ship_icon_rect(render::Size size, std::uint8_t kind, std::size_t r, const PlanetsListLayout& layout) {
    const std::int32_t x = kind == 1 ? 102 + layout.growth[0] - size.w : 18;
    return {x, layout.row_delta(r) + layout.row_growth(r) + 84 - size.h, size.w, size.h};
}

void draw_ship_icons(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                     const sim::PlanetsListPlanet& p, std::size_t r, const PlanetsListLayout& layout) {
    const auto& icon = art.ship_icons[std::min<std::size_t>(view.viewer_colour, art.ship_icons.size() - 1)];
    if (!icon) {
        return;
    }
    for (const std::uint8_t kind : {std::uint8_t{1}, std::uint8_t{4}}) {
        if (ship_for_planet(view, p, kind) >= 0) {
            const render::Rect at = ship_icon_rect(icon->size, kind, r, layout);
            draw_sprite(surface, icon, {at.x, at.y});
        }
    }
}

// The bar built into the frame.
FrameBarPlace frame_bar_place(const PlanetsListLayout& layout) {
    return {.at = moved(kPlanetFrameBarAt, layout.extra()), .track = layout.track()};
}

// Where the arrows stand.
render::Point up_at(const PlanetsListArt& art, const PlanetsListLayout& layout) {
    return art.frame_bar ? frame_bar_place(layout).up() : moved(kPlanetUpAt, layout.extra());
}
render::Point down_at(const PlanetsListArt& art, const PlanetsListLayout& layout) {
    return art.frame_bar ? frame_bar_place(layout).down() : placed(kPlanetDownAt, layout);
}

// The thumb of the scroll bar: the original's Maxima rule keeps its centre value between h/2 and the track length
// minus h/2; its top is the track length minus the centre value minus h/2 below the track's top.
void draw_thumb(Surface& surface, const PlanetsListArt& art, const PlanetsListState& state,
                const PlanetsListLayout& layout) {
    const std::int32_t dx = layout.extra();
    const std::int32_t h = planets_thumb_height(state.list.order.size(), state.visible, state.track);
    const std::int32_t half = h / 2;
    const std::int32_t centre = std::clamp(state.thumb, half, state.track - half);
    const std::int32_t pos = state.track - (centre + half);
    if (art.frame_bar) {
        draw_frame_bar(surface, *art.frame_bar, frame_bar_place(layout), {.top = pos, .height = h}, state.bar_held);
        return;
    }
    surface.set_clip({421 + dx, 37, 431 + dx, 444 + layout.down()});
    // Ten vertical lines whose colour steps 150, 149, 149, 148 ... down to 145 (x 423..432; the clip cuts the last).
    std::int32_t colour = 150;
    for (std::int32_t i = 0; i < 10; ++i) {
        const std::int32_t x = 423 + dx + i;
        for (std::int32_t y = pos + 38; y <= pos + h + 37; ++y) {
            if (surface.clip() && x <= surface.clip()->x2 && y >= surface.clip()->y1 && y <= surface.clip()->y2) {
                surface.pixels().put({x, y}, static_cast<std::uint8_t>(colour));
            }
        }
        if (i % 2 == 0) {
            --colour;
        }
    }
    surface.clear_clip();
    if (art.track) {
        const RowInsert longer{.before = 200, .first = 180, .last = 200, .count = layout.down()};
        draw_tall_sprite(surface, *art.track, moved(kPlanetTrackAt, dx), longer);
    }
}

}  // namespace

namespace {

// A galaxy position on the small map.
render::Point map_point_at(const sim::PlanetsListView& view, std::int32_t x, std::int32_t y, const render::Rect& box) {
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    return {box.x + (x * 1000 / scale) * 10 / (1000 * 506 / box.w),
            box.y + (y * 1000 / scale) * 10 / (1000 * 400 / box.h)};
}

}  // namespace

render::Point map_star_at(const sim::PlanetsListView& view, std::size_t index, const render::Rect& box) {
    return map_point_at(view, view.stars[index].x, view.stars[index].y, box);
}

render::Rect map_star_field(const sim::PlanetsListView& view, std::size_t index, const render::Rect& box) {
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    const sim::PlanetsMapStar& star = view.stars[index];
    return {box.x + (star.x * 1000 / scale) * 10 / (1000 * 506 / box.w + 1) - 2,
            box.y + (star.y * 1000 / scale) * 10 / (1000 * 400 / box.h + 1) - 2, 6, 6};
}

namespace {

// The markers of the stars, each in its first picture but the scanned star's, which twinkles.
void draw_stars(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                const PlanetsListState& state, const render::Rect& box) {
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const render::Point c = map_star_at(view, i, box);
        const auto& frames = art.map_stars[std::min<std::size_t>(view.stars[i].marker, art.map_stars.size() - 1)];
        // Calm pictures: still, the square round it says which one it is.
        const bool twinkles = static_cast<std::int32_t>(i) == state.scanned_star && !access_look().calm;
        draw_sprite(surface, frames[twinkles ? state.star_frame % kPlanetsMapStarFrames : 0], {c.x - 2, c.y - 2});
    }
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        draw_star_sign(surface, map_star_at(view, i, box), view.stars[i].marker);
    }
}

// Ship kind of the chosen SEND button: 1 colony ship, 4 outpost ship.
std::uint8_t send_kind(std::int8_t choice) {
    return choice == 0 ? 1 : 4;
}

// Whether the filtered list has a planet of this star.
bool star_listed(const PlanetsListState& state, const sim::PlanetsListView& view, std::size_t star) {
    return std::any_of(state.list.order.begin(), state.list.order.end(),
                       [&](std::size_t i) { return view.planets[i].star == star; });
}

// What the line under the map says about the scanned star (the original's scanned-star print): the name, with the trip
// time of the nearest ship when a SEND button is chosen (green), "cannot reach" or the black hole warning (red).
struct ScanLine {
    std::string text{};
    int colour = 0;  // 0 neutral, 1 red, 2 green
    std::size_t font = 2;
};

ScanLine scan_line(const PlanetsListArt& art, const sim::PlanetsListView& view, const PlanetsListState& state,
                   std::size_t index) {
    const sim::PlanetsMapStar& star = view.stars[index];
    const bool send = state.ship_button == 0 || state.ship_button == 1;
    const std::uint8_t kind = send_kind(state.ship_button);
    const bool listed = star_listed(state, view, index);
    ScanLine line;
    const auto eta_of_nearest = [&]() {
        const std::int32_t ship = sim::nearest_ship(view, kind, index);
        return ship < 0 ? 0 : static_cast<std::int32_t>(view.ships[static_cast<std::size_t>(ship)].eta[index]);
    };
    if (send && listed && sim::star_blocked_by_black_hole(view, kind, index)) {
        line.text = format_game_text(art.texts.h_string(kHBlockedByHole),
                                     std::array<FormatArg, 1>{std::string_view{star.name}});
        line.colour = 1;
        line.font = 1;
        return line;
    }
    if (!send && state.scan_by_ship) {
        return line;  // the choice was taken back since the row was scanned: empty until the next row (seen 2026-12-24)
    }
    if (send && state.scan_by_ship) {
        const std::int32_t eta = state.shown_turns >= 0 ? state.shown_turns : eta_of_nearest();
        line.colour = 2;
        if (!star.explored) {
            line.text = format_h(art.texts, kHEtaOnly + 1, eta);
        } else {
            line.text = format_game_text(art.texts.h_string(eta == 1 ? kHTurnToName : kHTurnToName + 1),
                                         std::array<FormatArg, 2>{eta, std::string_view{star.name}});
        }
        return line;
    }
    if (star.black_hole) {
        line.text = art.texts.h_string(kHBlackHole);
        line.colour = 1;
        return line;
    }
    const bool reachable = listed && sim::star_reachable(view, kind, index);
    if (star.explored) {
        line.text = star.name;
        if (send) {
            if (!reachable) {
                line.text = art.texts.h_string(kHCannotReach) + star.name;
                line.colour = 1;
            } else {
                const std::int32_t eta = eta_of_nearest();
                if (eta > 0) {
                    line.text = format_h(art.texts, eta == 1 ? kHTurnTo : kHTurnTo + 1, eta) + star.name;
                }
                line.colour = 2;
            }
        }
        return line;
    }
    if (!send) {
        line.text = art.texts.h_string(kHUnexplored);
    } else if (!reachable) {
        line.text = art.texts.h_string(kHUnreachableStar);
        line.colour = 1;
    } else {
        const std::int32_t eta = eta_of_nearest();
        line.text = eta > 0 ? format_h(art.texts, eta == 1 ? kHEtaOnly : kHEtaOnly + 1, eta) : std::string{};
        line.colour = 2;
    }
    return line;
}

// The colours of a state of the scan line: the original's neutral, red and green slot sets.
Colours scan_colours(int colour) {
    switch (colour) {
        case 1:
            return {0xCF, 0xD3, 0xD2, 0xD3, 0xD3, 0xD3, 0xD3, 0xD3};
        case 2:
            return {0xDB, 0xDE, 0xDD, 0xDE, 0xDE, 0xDE, 0xDE, 0xDE};
        default:
            return {0x40, 0xFF, 0x43, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    }
}

// The frame around the scanned star (docs/re/planets-list.md "Scanned star").
void draw_scan_frame(Surface& surface, const sim::PlanetsListView& view, const PlanetsListState& state,
                     const render::Rect& box) {
    const std::int32_t index = state.scanned_star;
    if (index < 0 || static_cast<std::size_t>(index) >= view.stars.size()) {
        return;
    }
    const auto star_index = static_cast<std::size_t>(index);
    const sim::PlanetsMapStar& star = view.stars[star_index];
    const auto [cx, cy] = map_star_at(view, star_index, box);
    const EmpireInk ink(surface.palette(), kPlanetsEmpires,
                        static_cast<std::size_t>(std::max<int>(star.home_colour, 0)));
    const std::uint8_t colour =
        star.home_colour >= 0 ? ink(static_cast<int>(ink.row()) * 6 + 0xD4) : std::uint8_t{0xE2};
    auto& fb = surface.pixels();
    for (std::int32_t d = -4; d <= 4; ++d) {
        fb.put({cx + d, cy - 4}, colour);
        fb.put({cx + d, cy + 4}, colour);
        fb.put({cx - 4, cy + d}, colour);
        fb.put({cx + 4, cy + d}, colour);
    }
}

// The line under the map about the scanned star.
void draw_scan_line(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                    const PlanetsListState& state, const PlanetsListLayout& layout) {
    const std::int32_t index = state.scanned_star;
    if (index < 0 || static_cast<std::size_t>(index) >= view.stars.size()) {
        return;
    }
    const auto star_index = static_cast<std::size_t>(index);
    if (!art.fonts) {
        return;
    }
    const ScanLine line = scan_line(art, view, state, star_index);
    const std::int32_t height = face_height(*art.fonts, line.font);
    const std::int32_t top = kPlanetScanTextAt.y + layout.down() + (line.font == 1 ? height / 2 : (height + 2) / 2);
    text_centered_print(surface, *art.fonts, make_style(line.font, scan_colours(line.colour)),
                        kPlanetScanTextAt.x + layout.extra(), top, line.text);
}

// The approximated distance of the original: the longer of both ways plus half of the shorter.
std::int32_t rough_distance(render::Point a, render::Point b) {
    const std::int32_t across = std::abs(b.x - a.x);
    const std::int32_t down = std::abs(b.y - a.y);
    return std::max(across, down) + std::min(across, down) / 2;
}

// Whether the route line is that of an outpost ship. It is drawn without a chosen SEND button, too (0x9BC46, seen
// 2026-12-24): then a colony ship's, or an outpost ship's when no colony ship is free. The original asks for a button
// that is lit where it means the chosen one: with both kinds free the line is the other kind's.
bool route_of_outpost_ship(const sim::PlanetsListView& view, const PlanetsListState& state) {
    if (state.both_kinds_faults) {
        const bool colony =
            state.colony_button == 1 || (state.outpost_button != 1 && (view.colony_ship || !view.outpost_ship));
        return !colony;
    }
    const bool send = state.ship_button == 0 || state.ship_button == 1;
    return send ? state.ship_button == 1 : !view.colony_ship && view.outpost_ship;
}

// The ship the original's route line starts at: a row has one field for both kinds, so it is the ship whose trip to the
// star was entered last (as the best of its kind so far) when the list looked at its ships; `otherwise` without one.
const sim::PlanetsListShip& last_looked_at(const sim::PlanetsListView& view, const PlanetsListState& state,
                                           std::size_t star, const sim::PlanetsListShip& otherwise) {
    const sim::PlanetsListShip* last = nullptr;
    for (const bool every_kind : {state.looked_at < 0, true}) {
        std::array<std::int32_t, 2> best{-1, -1};
        for (const sim::PlanetsListShip& ship : view.ships) {
            const bool outpost = ship.kind == 4;
            if (ship.passed_over || star >= ship.eta.size() || ship.eta[star] == 255 ||
                (!every_kind && outpost != (state.looked_at == 1))) {
                continue;
            }
            const std::int32_t cost = ship.eta[star] + ship.weight;
            std::int32_t& least = best[outpost ? 1 : 0];
            if (least < 0 || cost < least) {
                least = cost;
                last = &ship;
            }
        }
        if (last != nullptr) {
            return *last;
        }
    }
    return otherwise;
}

// The route line of the nearest ship to the scanned star: below the frame, the letters and the stars.
void draw_route(Surface& surface, const sim::PlanetsListView& view, const PlanetsListState& state,
                const render::Rect& box) {
    constexpr render::LinePattern kPattern{0xE2, 0xE3, 0xE4, 0xE5, 0xE4, 0xE3, 0xE3, 0xE2};
    if (state.scanned_star < 0 || static_cast<std::size_t>(state.scanned_star) >= view.stars.size()) {
        return;
    }
    const auto star = static_cast<std::size_t>(state.scanned_star);
    const bool outpost = route_of_outpost_ship(view, state);
    const std::int32_t ship_at = sim::nearest_ship(view, outpost ? 4 : 1, star);
    if (ship_at < 0 || !star_listed(state, view, star)) {
        return;
    }
    const sim::PlanetsListShip& ship = view.ships[static_cast<std::size_t>(ship_at)];
    const sim::PlanetsListShip& start = state.both_kinds_faults ? last_looked_at(view, state, star, ship) : ship;
    const render::Point from = map_point_at(view, start.x, start.y, box);
    const render::Point to = map_star_at(view, star, box);
    // Not for a ship with a colony to found; only for more than 10 pixels. The line starts under the ship's letter.
    if (ship.free && rough_distance({from.x - 1, from.y - 3}, {to.x + 2, to.y + 1}) > 10) {
        render::movement_line(surface.pixels(), {from.x + (outpost ? 7 : 6), from.y - 1}, to, kPattern,
                              state.route_phase, &*surface.clip());
    }
}

// The box of colour 1 behind the letters at `pen`.
void fill_letter_box(Surface& surface, render::Point pen, std::int32_t width, std::int32_t height) {
    for (std::int32_t y = pen.y; y <= pen.y + height; ++y) {
        for (std::int32_t x = pen.x; x <= pen.x + width; ++x) {
            surface.pixels().put({x, y}, 1);
        }
    }
}

// The letters next to the places where free ships of the viewer wait: c for colony ships, o for outpost ships. While
// the pointer scans a row a ship can reach, they stand in a box and the letter of the chosen kind glows.
void draw_ship_letters(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                       const PlanetsListState& state, const render::Rect& box) {
    if (!art.fonts) {
        return;
    }
    constexpr Colours kSteady{0x00, 0x3A, 0x3A, 0x43, 0x42, 0x41, 0x3F, 0x3F};
    Colours glowing = kSteady;
    // Calm pictures: held at the brightest step, so the letter of the chosen kind still stands out.
    constexpr std::int32_t kHeldPhase = 3;
    const std::int32_t phase = access_look().calm ? kHeldPhase : state.letter_phase;
    for (std::int32_t i = 1; i < 8; ++i) {
        glowing[static_cast<std::size_t>(i)] = kSteady[static_cast<std::size_t>(std::clamp(phase + i, 1, 7))];
    }
    const std::int32_t height = face_height(*art.fonts, kShipLetterFont);
    if (state.both_kinds_faults) {
        // The original meant "oc" where both kinds wait, but its list has one entry for each ship: the letters stand on
        // each other, in a box only the last one shows.
        for (const sim::PlanetsListShip& ship : view.ships) {
            if (!ship.free) {
                continue;
            }
            const render::Point at = map_point_at(view, ship.x, ship.y, box);
            const render::Point pen{at.x + 5, at.y - 4};
            const std::string_view letter = ship.kind == 1 ? "c" : "o";
            const render::TextStyle style = make_style(kShipLetterFont, state.scan_by_ship ? glowing : kSteady);
            if (state.scan_by_ship) {
                fill_letter_box(surface, pen, render::text_width(*art.fonts, style, letter), height);
            }
            render::draw_text(surface.pixels(), *art.fonts, style, pen, letter, &*surface.clip());
        }
        return;
    }
    for (std::size_t i = 0; i < view.ships.size(); ++i) {
        const sim::PlanetsListShip& ship = view.ships[i];
        const auto same_place = [&](const sim::PlanetsListShip& other) {
            return other.free && other.x == ship.x && other.y == ship.y;
        };
        if (!ship.free ||
            std::any_of(view.ships.begin(), view.ships.begin() + static_cast<std::ptrdiff_t>(i), same_place)) {
            continue;  // one mark per place
        }
        const auto waits = [&](std::uint8_t kind) {
            return std::any_of(view.ships.begin(), view.ships.end(), [&](const sim::PlanetsListShip& other) {
                return same_place(other) && other.kind == kind;
            });
        };
        const bool colony = waits(1);
        const bool outpost = waits(4);
        if (!colony && !outpost) {
            continue;
        }
        const render::Point at = map_point_at(view, ship.x, ship.y, box);
        const render::Point pen{at.x + (colony && outpost ? 2 : 5), at.y - 4};
        const render::TextStyle steady = make_style(kShipLetterFont, kSteady);
        const std::string_view both = colony && outpost ? "oc" : colony ? "c" : "o";
        if (!state.scan_by_ship) {
            render::draw_text(surface.pixels(), *art.fonts, steady, pen, both, &*surface.clip());
            continue;
        }
        const std::int32_t width = render::text_width(*art.fonts, steady, both);
        fill_letter_box(surface, pen, width, height);
        const render::TextStyle glow = make_style(kShipLetterFont, glowing);
        if (both.size() == 1) {
            render::draw_text(surface.pixels(), *art.fonts, glow, pen, both, &*surface.clip());
            continue;
        }
        render::draw_text(surface.pixels(), *art.fonts, state.ship_button == 1 ? glow : steady, pen, "o",
                          &*surface.clip());
        render::draw_text(surface.pixels(), *art.fonts, state.ship_button == 1 ? steady : glow,
                          {pen.x + render::text_width(*art.fonts, steady, "o"), pen.y}, "c", &*surface.clip());
    }
}

// The small map: the route line, the scanned star's frame, the ships' letters and the stars over them all.
void draw_small_map(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                    const PlanetsListState& state, const render::Rect& box) {
    surface.set_clip({box.x, box.y, box.x + box.w - 1, box.y + box.h - 1});
    draw_route(surface, view, state, box);
    draw_scan_frame(surface, view, state, box);
    draw_ship_letters(surface, art, view, state, box);
    draw_stars(surface, art, view, state, box);
    surface.clear_clip();
}

}  // namespace

// Texts of the data by number; empty when the table or entry is missing.
std::string PlanetsListTexts::e_string(std::size_t number) const {
    if (!e) {
        return {};
    }
    auto s = e->at(number);
    return s ? std::string{*s} : std::string{};
}

std::string PlanetsListTexts::h_string(std::size_t number) const {
    if (!h) {
        return {};
    }
    auto s = h->at(number);
    return s ? std::string{*s} : std::string{};
}

std::int32_t planets_thumb_height(std::size_t count, std::int32_t visible, std::int32_t track) noexcept {
    return ScrollBar{.visible = visible, .track = track, .total = static_cast<std::int32_t>(count)}.height();
}

namespace {

// Lets the shared scroll bar work on the list's state.
template <typename Work>
void with_bar(PlanetsListState& state, Work work) {
    ScrollBar bar{.visible = state.visible,
                  .track = state.track,
                  .total = static_cast<std::int32_t>(state.list.order.size()),
                  .first = static_cast<std::int32_t>(state.first),
                  .position = state.thumb,
                  .previous = state.bar_prev,
                  .committed = state.bar_commit};
    work(bar);
    state.first = static_cast<std::size_t>(bar.first);
    state.thumb = bar.position;
    state.bar_prev = bar.previous;
    state.bar_commit = bar.committed;
}

}  // namespace

void PlanetsFieldTable::list_made(std::size_t fields) {
    // The map stars and the scroll bar stand before RETURN and have no key; an older RETURN further back stays.
    fields_ = std::min(fields, kPlaces - 3);
    if (fields_ > 0) {
        std::fill_n(keys_.begin(), fields_ - 1, char{0});
        keys_[fields_ - 1] = kEscape;
    }
}

void PlanetsFieldTable::box_opens(bool question) {
    keys_[fields_ + 1] = question ? 'y' : kEscape;
    if (question) {
        keys_[fields_ + 2] = 'n';
    }
}

char PlanetsFieldTable::lost_key() const noexcept {
    return keys_[fields_];
}

void planets_list_reset_buttons(PlanetsListState& state, const sim::PlanetsListView& view) {
    // The original's button check (docs/re/planets-list.md "Buttons"): a free colony ship lights and chooses its
    // button, else a free outpost ship does; with neither (or an empty list) both are dark and the choice stays as it
    // was.
    state.colony_button = 0;
    state.outpost_button = 0;
    if (state.list.order.empty() || view.hyperspace_flux) {
        return;  // nothing to send a ship to, or no ship may start (#1003)
    }
    if (view.colony_ship) {
        state.ship_button = 0;
        state.colony_button = 2;
        state.outpost_button = view.outpost_ship ? 1 : 0;
    } else if (view.outpost_ship) {
        state.ship_button = 1;
        state.outpost_button = 2;
    }
}

void planets_list_keep_choice(PlanetsListState& state, const sim::PlanetsListView& view, std::int8_t chosen) {
    if (state.list.order.empty() || view.hyperspace_flux || (!view.colony_ship && !view.outpost_ship)) {
        return;  // both dark, the choice stays
    }
    const bool free = chosen == 0 ? view.colony_ship : chosen == 1 && view.outpost_ship;
    state.ship_button = free ? chosen : std::int8_t{-1};
    const auto frame = [&](bool available, std::int8_t kind) {
        return static_cast<std::uint8_t>(!available ? 0 : state.ship_button == kind ? 2 : 1);
    };
    state.colony_button = frame(view.colony_ship, 0);
    state.outpost_button = frame(view.outpost_ship, 1);
}

void planets_list_bar_frame(PlanetsListState& state) {
    with_bar(state, [](ScrollBar& bar) { bar.pass(); });
}

void planets_list_resize(PlanetsListState& state, std::int32_t visible, std::int32_t track) {
    state.visible = visible;
    state.track = track;
    state.hover_row = -1;
    state.last_row = -1;
    state.bar_prev = -1;  // the bar stands anew where its list is
    const auto total = static_cast<std::int32_t>(state.list.order.size());
    const std::int32_t first = std::clamp(static_cast<std::int32_t>(state.first), 0, std::max(total - visible, 0));
    with_bar(state, [&](ScrollBar& bar) { bar.follow(total, first); });
}

PlanetsListState planets_list_initial_state(const sim::PlanetsListView& view, const PlanetsListChoices& choices) {
    PlanetsListState s;
    s.filters = choices.filters;
    s.sort = choices.sort;
    s.list.refilter(view, s.filters, s.sort);
    s.thumb = s.track - planets_thumb_height(s.list.order.size()) / 2;
    planets_list_bar_frame(s);
    planets_list_reset_buttons(s, view);
    return s;
}

void planets_list_scroll(PlanetsListState& state, std::int32_t rows) {
    if (state.list.order.size() > static_cast<std::size_t>(state.visible)) {
        state.last_row = -1;  // another planet stands in the row now
    }
    with_bar(state, [&](ScrollBar& bar) { bar.scroll(rows); });
}

namespace {

// After a restriction changed: the first row is pulled back so that a full page shows, with the original's thumb value.
void fix_first_row(PlanetsListState& state) {
    const auto total = static_cast<std::int32_t>(state.list.order.size());
    if (total < state.visible) {
        state.first = 0;
    } else if (total < static_cast<std::int32_t>(state.first) + state.visible) {
        state.first = static_cast<std::size_t>(total - state.visible);
        const std::int32_t ratio = static_cast<std::int32_t>(state.first) * 1000 / total;
        state.thumb = state.track - ratio * state.track / 1000;
    }
}

// The five restrictions in the order of their buttons.
std::array<bool, kPlanetFilterCount> filters_on(const sim::PlanetsFilters& f) noexcept {
    return {f.no_enemy, f.normal_gravity, f.non_hostile, f.mineral_rich, f.in_range};
}

// A chosen sort button as it looks over the bare background: its picture has holes, and the released picture that lies
// below it while the button is held must not show through them.
std::shared_ptr<const render::Sprite> over_background(const render::Sprite& background, const render::Sprite& top,
                                                      render::Point at) {
    render::Framebuffer8 ground(kScreenSize, 0);
    render::draw_sprite(ground, background, {0, 0}, nullptr);
    render::draw_sprite(ground, top, at, nullptr);
    auto out = std::make_shared<render::Sprite>();
    out->size = top.size;
    out->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < top.size.h; ++y) {
        const auto row =
            ground.row(at.y + y).subspan(static_cast<std::size_t>(at.x), static_cast<std::size_t>(top.size.w));
        out->bytes.insert(out->bytes.end(), row.begin(), row.end());
    }
    return out;
}

}  // namespace

void planets_list_view_changed(PlanetsListState& state, const sim::PlanetsListView& before,
                               const sim::PlanetsListView& now) {
    if (std::ranges::equal(before.planets, now.planets, {}, &sim::PlanetsListPlanet::planet,
                           &sim::PlanetsListPlanet::planet)) {
        return;
    }
    std::vector<std::size_t> kept;
    kept.reserve(state.list.order.size());
    for (const std::size_t i : state.list.order) {
        const auto it = std::ranges::find(now.planets, before.planets[i].planet, &sim::PlanetsListPlanet::planet);
        if (it != now.planets.end()) {
            kept.push_back(static_cast<std::size_t>(it - now.planets.begin()));
        }
    }
    state.list.order = std::move(kept);
    state.hover_row = -1;
    state.last_row = -1;
    state.scanned_star = -1;  // as after a restriction; the ship of the shown trip may be used up
    state.scan_by_ship = false;
    OPENMOO2_LOG_DEBUG("ui", "planets list: the planets changed, {} rows kept", state.list.order.size());
    fix_first_row(state);
}

bool planets_list_show_star(PlanetsListState& state, const sim::PlanetsListView& view, std::size_t star, bool exact) {
    const auto& order = state.list.order;
    const auto it =
        std::find_if(order.begin(), order.end(), [&](std::size_t i) { return view.planets[i].star == star; });
    if (it == order.end()) {
        OPENMOO2_LOG_DEBUG("ui", "planets list: star {} has no listed planet", star);
        return false;  // the original shows a message box instead
    }
    const auto total = static_cast<std::int32_t>(order.size());
    const auto index = static_cast<std::int32_t>(it - order.begin());
    if (exact) {
        const std::int32_t first = std::min(index, std::max(total - state.visible, 0));
        with_bar(state, [&](ScrollBar& bar) { bar.follow(total, first); });
        OPENMOO2_LOG_DEBUG("ui", "planets list: star {} is at row {}, first row {}", star, index, first);
        return true;
    }
    // The original sets the first row to the planet's place and the position by its own formula; the next drawing pass
    // of the bar (planets_list_bar_frame) clamps the position and moves the row with it.
    state.first = static_cast<std::size_t>(index);
    state.thumb = state.track - (state.track / total + 1) * index;
    planets_list_bar_frame(state);
    OPENMOO2_LOG_DEBUG("ui", "planets list: scrolled to star {}, row {}", star, index);
    return true;
}

void planets_list_toggle_filter(PlanetsListState& state, const sim::PlanetsListView& view, PlanetsFilter filter) {
    bool* flag = nullptr;
    switch (filter) {
        case PlanetsFilter::no_enemy:
            flag = &state.filters.no_enemy;
            break;
        case PlanetsFilter::normal_gravity:
            flag = &state.filters.normal_gravity;
            break;
        case PlanetsFilter::non_hostile:
            flag = &state.filters.non_hostile;
            break;
        case PlanetsFilter::mineral_rich:
            flag = &state.filters.mineral_rich;
            break;
        case PlanetsFilter::in_range:
            flag = &state.filters.in_range;
            break;
    }
    *flag = !*flag;
    state.last_row = -1;
    const bool was_empty = state.list.order.empty();
    if (state.list.refilter(view, state.filters, state.sort)) {
        state.scanned_star = -1;  // the original forgets the scanned star when the list is replaced
        state.refiltered = true;
        state.scan_by_ship = false;
        if (was_empty != state.list.order.empty()) {
            planets_list_reset_buttons(state, view);
        }
    }
    fix_first_row(state);
    OPENMOO2_LOG_DEBUG("ui", "planets list: restriction {} is now {}, {} planets listed", static_cast<int>(filter),
                       *flag, state.list.order.size());
}

void planets_list_set_sort(PlanetsListState& state, const sim::PlanetsListView& view, sim::PlanetsSort sort) {
    if (state.sort == sort) {
        return;
    }
    // Sorts the list anew; hover and scanned star are forgotten.
    state.sort = sort;
    state.list.resort(view, sort);
    state.last_row = -1;
    OPENMOO2_LOG_DEBUG("ui", "planets list: sorted by {}", static_cast<int>(sort));
    state.scanned_star = -1;
    state.scan_by_ship = false;
}

// The data's text for a monster owner (9..14, from 25 on with more than 8 empires); empty for others or a missing text.
std::string monster_name(Assets& assets, int owner) {
    if (sim::kLayout13.special(owner)) {
        owner = sim::EmpireLayout{}.special_base + sim::kLayout13.special_index(owner);
    }
    constexpr std::array<std::size_t, 6> kNames{659, 173, 246, 272, 281, 324};  // E strings of the owners 9..14
    const auto at = static_cast<std::size_t>(owner - 9);
    auto e = assets.e_strings();
    if (owner < 9 || at >= kNames.size() || !e) {  // not an empire: a guardian or monster, see above
        return {};
    }
    const auto name = (*e)->at(kNames[at]);
    return name ? std::string{*name} : std::string{};
}

// A guarded planet without colony is labelled with its guard.
void name_planet_guards(sim::PlanetsListView& view, Assets& assets) {
    for (sim::PlanetsListPlanet& row : view.planets) {
        if (!row.guarded) {
            continue;
        }
        if (std::string name = monster_name(assets, row.guard_owner); !name.empty()) {
            row.colony_label = std::move(name);
        }
    }
}

namespace {

// The frame of a SEND button that is chosen; its word is orange.
constexpr std::size_t kChosenButton = 2;

// The palette part of the background as a whole palette.
formats::Vga6Palette palette_of(const formats::PalettePart& part) {
    formats::Vga6Palette out{};
    for (std::size_t i = 0; i < part.colours.size() && part.start + i < out.size(); ++i) {
        out[part.start + i] = part.colours[i];
    }
    return out;
}

// The orange dots of a button as a picture of their own, each of them 1; null without a button.
std::shared_ptr<const render::Sprite> orange_word(const std::shared_ptr<const render::Sprite>& button,
                                                  const formats::Vga6Palette& colours) {
    if (!button) {
        return nullptr;
    }
    constexpr int kOrange = 14;  // so much more red than blue; the edges of the letters are weaker than their middle
    const PixelImage pixels = to_pixels(*button);
    auto out = std::make_shared<render::Sprite>();
    out->size = pixels.size;
    out->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < pixels.size.h; ++y) {
        for (std::int32_t x = 0; x < pixels.size.w; ++x) {
            const std::int16_t v = pixels.at(x, y);
            const formats::Vga6 c = v < 0 ? formats::Vga6{} : colours.at(static_cast<std::size_t>(v));
            out->bytes.push_back(int{c.r} - int{c.b} >= kOrange ? 1 : 0);
        }
    }
    return out;
}

}  // namespace

Expected<std::shared_ptr<const PlanetsListArt>, std::string> load_planets_list_art(Assets& assets,
                                                                                   const sim::PlanetsListView& view,
                                                                                   PlanetsBarLook bar) {
    auto art = std::make_shared<PlanetsListArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("planets list: {}", what);
        }
    };
    // One sprite of the screen's archive; the first failure is kept in `error`.
    const auto load = [&](std::size_t entry, std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(kPlntsum, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    if (auto picture = assets.picture(kPlntsum, 0)) {
        art->palette = (*picture)->palette;
    } else {
        fail(picture.error());
    }
    art->pointer_images = pointer_of_palette(assets, kListPointers);
    art->new_colours =
        is_new_colour(view.viewer_colour) ||
        std::ranges::any_of(view.stars, [](const auto& s) { return s.marker >= sim::kFirstNewPicture; }) ||
        std::ranges::any_of(view.planets, [](const auto& p) { return is_new_colour(p.colony_colour); });
    const formats::Vga6Palette colours = empire_palette(art->palette, kPlanetsEmpires);
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    // Buttons, scroll bar, map stars, ship icons and the planet pictures the view needs.
    art->background = load(0);
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        art->sort_normal[i] = load(kEntrySort + i, 0);
        art->sort_selected[i] = load(kEntrySort + i, 1);
        if (art->background && art->sort_selected[i]) {
            art->sort_held[i] =
                over_background(*art->background, *art->sort_selected[i], {kPlanetSortX[i], kPlanetSortY});
        }
    }
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
        art->filter_off[i] = load(kEntryFilter + i, 0);
        art->filter_on[i] = load(kEntryFilter + i, 1);
    }
    for (std::size_t f = 0; f < 3; ++f) {
        art->colony_button[f] = load(kEntryColony, f);
        art->outpost_button[f] = load(kEntryOutpost, f);
    }
    art->colony_word = orange_word(art->colony_button[kChosenButton], colours);
    art->outpost_word = orange_word(art->outpost_button[kChosenButton], colours);
    art->up = load(kEntryUp);
    art->down = load(kEntryDown);
    art->track = load(kEntryTrack);
    art->return_button = load(kEntryReturn);
    art->up_pressed = pressed_picture(assets, kPlntsum, kEntryUp);
    art->down_pressed = pressed_picture(assets, kPlntsum, kEntryDown);
    art->return_pressed = pressed_picture(assets, kPlntsum, kEntryReturn);
    if (bar == PlanetsBarLook::in_frame && art->palette &&
        !assets.own_pictures().contains({std::string{kPlntsum}, kEntryTrack})) {
        // In the colours the screen has: with new empires some entries of the picture's palette are theirs.
        art->frame_bar = make_frame_bar(art->new_colours ? colours : palette_of(*art->palette));
        art->up = art->frame_bar->up;
        art->down = art->frame_bar->down;
        art->up_pressed = art->frame_bar->up_pressed;
        art->down_pressed = art->frame_bar->down_pressed;
    }
    for (std::size_t i = 0; i < art->map_stars.size(); ++i) {
        for (std::size_t f = 0; has_marker(i, art->new_colours) && f < kPlanetsMapStarFrames; ++f) {
            auto s = marker_sprite(assets, kPlntsum, kEntryStars, i, f, colours, kPlanetsEmpires);
            s ? static_cast<void>(art->map_stars[i][f] = *s) : fail(s.error());
        }
    }
    for (std::size_t i = 0; i < art->ship_icons.size(); ++i) {
        if (!is_new_colour(i) || art->new_colours) {
            auto s = empire_sprite(assets, kPlntsum, kEntryShipIcons, 1, i, 0, colours, kPlanetsEmpires);
            s ? static_cast<void>(art->ship_icons[i] = *s) : fail(s.error());
        }
    }
    for (const sim::PlanetsListPlanet& p : view.planets) {
        const std::size_t key = static_cast<std::size_t>(p.climate) * 5 + std::min<std::size_t>(p.size, 4);
        if (!art->planets.contains(key)) {
            art->planets[key] = load(kEntryPlanets + key);
        }
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    // The warning box is remapped to the screen's palette.
    if (art->palette) {
        if (auto box = load_warning_box_art(assets, palette_of(*art->palette))) {
            art->warning_box = *box;
        } else {
            fail(box.error());
        }
    }
    if (auto e = assets.e_strings()) {
        art->texts.e = *e;
    } else {
        fail(e.error());
    }
    if (auto h = assets.h_strings()) {
        art->texts.h = *h;
    } else {
        fail(h.error());
    }
    art->german = assets.language() == 1;
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const PlanetsListArt>{std::move(art)};
}

void draw_planets_list(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                       const PlanetsListState& state, const PlanetsListWide& wide) {
    // Background, then buttons, small map, rows, SEND buttons and the warning box.
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (art.new_colours) {
        add_empire_colours(surface, kPlanetsEmpires);
    }
    if (wide.background != nullptr) {
        surface.pixels().blit(*wide.background, {0, 0});
    } else {
        draw_sprite(surface, art.background, {0, 0});
    }
    const PlanetsListLayout& layout = wide.layout;
    const std::int32_t dx = layout.extra();
    const std::int32_t down = layout.down();

    // The buttons: sort priority, restrictions, the scroll arrows and RETURN.
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        const bool on = static_cast<std::size_t>(state.sort) == i;
        draw_sprite(surface, on ? art.sort_selected[i] : art.sort_normal[i],
                    {kPlanetSortX[i] + dx, kPlanetSortY + down});
    }
    const std::array<bool, kPlanetFilterCount> filters = filters_on(state.filters);
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
        draw_sprite(surface, filters[i] ? art.filter_on[i] : art.filter_off[i],
                    {kPlanetFilterX + dx, kPlanetFilterY[i] + down});
    }
    draw_sprite(surface, art.up, up_at(art, layout));
    draw_sprite(surface, art.down, down_at(art, layout));
    draw_sprite(surface, art.return_button, placed(kPlanetReturnAt, layout));

    draw_small_map(surface, art, view, state, layout.map_box());
    draw_scan_line(surface, art, view, state, layout);
    draw_thumb(surface, art, state, layout);

    if (art.fonts) {
        draw_added_headings(surface, art, layout);
        for (std::size_t r = 0; r < layout.rows(); ++r) {
            const std::size_t at = state.first + r;
            if (at >= state.list.order.size()) {
                break;
            }
            const sim::PlanetsListPlanet& planet = view.planets[state.list.order[at]];
            const bool hover = static_cast<std::int32_t>(r) == state.hover_row;
            const bool send = state.ship_button == 0 || state.ship_button == 1;
            const bool cannot_reach = send && sim::nearest_ship(view, send_kind(state.ship_button), planet.star) < 0;
            draw_row(surface, art, planet, r, hover ? (cannot_reach ? 2 : 1) : 0, wide);
            draw_ship_icons(surface, art, view, planet, r, layout);
        }
    }

    // The SEND buttons' frames: 0 unavailable, 1 available, 2 chosen.
    const std::size_t colony = state.colony_button;
    const std::size_t outpost = state.outpost_button;
    draw_sprite(surface, art.colony_button[colony], placed(kPlanetColonyButtonAt, layout));
    draw_sprite(surface, art.outpost_button[outpost], placed(kPlanetOutpostButtonAt, layout));
    if (state.warning_open && art.warning_box && art.fonts) {
        draw_over(surface, state.boxes, [&](Surface& on) {
            in_middle(on, [&](Surface& to) {
                draw_warning_box(to, *art.warning_box, *art.fonts, state.warning,
                                 static_cast<std::size_t>(state.warning_frame));
            });
        });
    }
}

PlanetsListScreen::PlanetsListScreen(sim::PlanetsListView view, std::shared_ptr<const PlanetsListArt> art)
    : view_(std::move(view)), art_(std::move(art)), state_(planets_list_initial_state(view_)) {}

// The choices of the last visit; called before the screen is shown for the first time.
void PlanetsListScreen::keep_choices(std::shared_ptr<PlanetsListChoices> kept) {
    kept_ = std::move(kept);
    if (kept_) {
        const bool faults = state_.both_kinds_faults;
        state_ = planets_list_initial_state(view_, *kept_);
        set_both_kinds_faults(faults);
        OPENMOO2_LOG_DEBUG("ui", "planets list: opened with the last sort order {}", static_cast<int>(kept_->sort));
    }
}

// The first fields of a visit; the icons of the rows get none before a question of the list.
void PlanetsListScreen::keep_fields(std::shared_ptr<PlanetsFieldTable> fields) {
    fields_ = std::move(fields);
    if (fields_) {
        const bool either = view_.colony_ship || view_.outpost_ship;
        const bool both = view_.colony_ship && view_.outpost_ship && !state_.both_kinds_faults;
        fields_->list_made((either ? 1U : 0U) + (both ? 1U : 0U));
    }
}

void PlanetsListScreen::set_original_orders(bool on) {
    original_orders_ = on;
    if (on) {
        leave_out_ordered_ships();
    }
}

// At the opening one mark stands for ships of both kinds and it makes the field of the colony button; the field of the
// outpost button waits until the fields are made again.
void PlanetsListScreen::set_both_kinds_faults(bool on) {
    state_.both_kinds_faults = on;
    state_.colony_field = !on || view_.colony_ship || view_.outpost_ship;
    state_.outpost_field = !on;
}

// The fields of the SEND buttons, made again after a question of the list.
void PlanetsListScreen::make_button_fields() {
    if (state_.both_kinds_faults) {
        state_.colony_field = view_.colony_ship;
        state_.outpost_field = view_.outpost_ship;
    }
}

// The list looks for the nearest ships and leaves out those that have a course with an order.
void PlanetsListScreen::leave_out_ordered_ships() {
    left_out_.clear();
    for (sim::PlanetsListShip& ship : view_.ships) {
        ship.passed_over = !ship.free;
        if (ship.passed_over) {
            left_out_.push_back(ship.slot);
        }
    }
}

void PlanetsListScreen::store_choices() const {
    if (kept_) {
        *kept_ = {.filters = state_.filters, .sort = state_.sort};
    }
}

PressUse PlanetsListScreen::press_use(render::Point at, MouseButton button) const {
    render::Rect bar = kPlanetBarField;
    bar.x += layout_.extra();
    bar.h += layout_.down();
    const bool on_bar = button == MouseButton::left && bar.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

std::vector<HeldButton> PlanetsListScreen::held_buttons() const {
    if (state_.warning_open) {
        return {held_everywhere()};  // the click that closes the box presses nothing below it
    }
    const std::int32_t dx = layout_.extra();
    const std::int32_t down = layout_.down();
    std::vector<HeldButton> out{held_button(art_->return_pressed, placed(kPlanetReturnAt, layout_)),
                                held_button(art_->up_pressed, up_at(*art_, layout_)),
                                held_button(art_->down_pressed, down_at(*art_, layout_))};
    const auto chosen = static_cast<std::size_t>(state_.sort);
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        out.push_back(held_choice(art_->sort_held[i], {kPlanetSortX[i] + dx, kPlanetSortY + down},
                                  art_->sort_normal[chosen], {kPlanetSortX[chosen] + dx, kPlanetSortY + down}));
    }
    const std::array<bool, kPlanetFilterCount> on = filters_on(state_.filters);
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {  // held, a restriction shows what it would become
        out.push_back(held_button(on[i] ? art_->filter_off[i] : art_->filter_on[i],
                                  {kPlanetFilterX + dx, kPlanetFilterY[i] + down}));
    }
    return out;
}

render::Rect PlanetsListScreen::planet_place(std::size_t row) const {
    constexpr std::int32_t kRoom = 4, kLeast = 20, kBeside = 9;  // above and below; from the middle sideways
    const std::int32_t cell = kNameWidth + layout_.growth[0];
    const std::int32_t middle = kPlanetFieldLeft + cell / 2;
    // The dark field between the rails of the line: as much of it above the frame as below (#2434).
    const std::int32_t top = kPlanetFieldTop + layout_.row_delta(row);
    const std::int32_t high = kPlanetFieldBottom - kPlanetFieldTop + layout_.row_growth(row);
    std::int32_t half = kLeast;
    if (const std::size_t at = state_.first + row; art_->fonts && at < state_.list.order.size()) {
        const std::string& name = view_.planets.at(state_.list.order[at]).name;
        const render::TextStyle style = fitted_style(*art_->fonts, {}, name, 2, 2, cell, 1);
        half = std::clamp(render::text_width(*art_->fonts, style, name) / 2 + kBeside, kLeast, cell / 2);
    }
    return {middle - half, top + kRoom, 2 * half + 1, high - 2 * kRoom};
}

namespace {
constexpr std::int64_t kPlacesPerPlanet = 4;  // MarkFields::names: the planet times this, and 0 line, 1 and 2 its icons
}  // namespace

MarkFields PlanetsListScreen::mark_fields() const {
    MarkFields out;
    if (state_.warning_open) {
        return out;  // every key closes it
    }
    const auto& icon = art_->ship_icons[std::min<std::size_t>(view_.viewer_colour, art_->ship_icons.size() - 1)];
    for (std::size_t r = 0; r < layout_.rows() && state_.first + r < state_.list.order.size(); ++r) {
        const sim::PlanetsListPlanet& planet = view_.planets[state_.list.order[state_.first + r]];
        const std::int64_t name = planet.planet * kPlacesPerPlanet;
        const std::int32_t top = kPlanetFieldTop + layout_.row_delta(r);
        out.add({kPlanetFieldLeft, top, kPlanetFieldRight + layout_.extra() - kPlanetFieldLeft + 1,
                 kPlanetFieldBottom - kPlanetFieldTop + layout_.row_growth(r) + 1},
                name);
        const render::Rect& line = out.places.back();  // the field ends a column early and lies on the rail below
        out.lit_rows.push_back({line.x, line.y, line.w + 1, line.h - 2});
        for (const std::uint8_t kind : {std::uint8_t{1}, std::uint8_t{4}}) {
            if (undo_ && icon && !original_orders_ && ship_for_planet(view_, planet, kind) >= 0) {
                out.add(ship_icon_rect(icon->size, kind, r, layout_), name + (kind == 1 ? 1 : 2));
            }
        }
    }
    out.lines = static_cast<std::int32_t>(layout_.rows());
    if (!out.places.empty()) {
        out.list =
            render::Rect{kPlanetFieldLeft, kPlanetFieldTop, kPlanetFieldRight + layout_.extra() - kPlanetFieldLeft + 1,
                         layout_.row_delta(layout_.rows() - 1) + layout_.row_growth(layout_.rows() - 1) +
                             kPlanetFieldBottom - kPlanetFieldTop + 1};
    }
    const auto add = [&](const std::shared_ptr<const render::Sprite>& picture, render::Point at) {
        if (picture) {
            out.add_button({at.x, at.y, picture->size.w, picture->size.h});
        }
    };
    const std::int32_t dx = layout_.extra();
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        add(art_->sort_normal[i], {kPlanetSortX[i] + dx, kPlanetSortY + layout_.down()});
    }
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
        add(art_->filter_off[i], {kPlanetFilterX + dx, kPlanetFilterY[i] + layout_.down()});
    }
    // A chosen SEND button has an orange word. Lit like its plate it would be as pale as that, so it keeps its colour
    // (#2545).
    const auto keep_word = [&](std::uint8_t frame, const std::shared_ptr<const render::Sprite>& word,
                               render::Point at) {
        if (frame == kChosenButton && word) {
            constexpr double kAsOthers = 0.5;  // round a kept picture the light is twice as strong
            out.parts.push_back({.place = out.places.size(),
                                 .area = {at.x, at.y, word->size.w, word->size.h},
                                 .keeps = word,
                                 .keeps_at = at,
                                 .strong = kAsOthers});
        }
    };
    if (state_.colony_button != 0 && state_.colony_field) {
        keep_word(state_.colony_button, art_->colony_word, placed(kPlanetColonyButtonAt, layout_));
        add(art_->colony_button[1], placed(kPlanetColonyButtonAt, layout_));
    }
    if (state_.outpost_button != 0 && state_.outpost_field) {
        keep_word(state_.outpost_button, art_->outpost_word, placed(kPlanetOutpostButtonAt, layout_));
        add(art_->outpost_button[1], placed(kPlanetOutpostButtonAt, layout_));
    }
    add(art_->return_button, placed(kPlanetReturnAt, layout_));
    return out;
}

std::int32_t PlanetsListScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(state_.first);
    planets_list_scroll(state_, lines);
    planets_list_bar_frame(state_);
    return static_cast<std::int32_t>(state_.first) - before;
}

bool PlanetsListScreen::show_entry(std::int64_t name) {
    const auto place = std::ranges::find(state_.list.order, name / kPlacesPerPlanet, [&](std::size_t i) {
        return static_cast<std::int64_t>(view_.planets[i].planet);
    });
    if (name < 0 || place == state_.list.order.end()) {
        return false;
    }
    const auto at = static_cast<std::int32_t>(place - state_.list.order.begin());
    const auto first = static_cast<std::int32_t>(state_.first);
    const auto rows = static_cast<std::int32_t>(layout_.rows());
    if (at < first || at >= first + rows) {
        scroll_list(at - rows / 2 - first);
    }
    return true;
}

Transition PlanetsListScreen::handle(const InputEvent& event) {
    Transition next = handle_input(event);
    if (!state_.warning_open) {
        scan_hovered_row();  // another planet may be under the resting pointer now
    }
    if (state_.refiltered) {
        // The original looks for the nearest ships again and leaves out the ships that have a course with an order.
        leave_out_ordered_ships();
        state_.looked_at = -1;
        state_.refiltered = false;
    }
    return next;
}

// The row under the pointer is scanned once: the original remembers the row it scanned last, also while the pointer is
// elsewhere, and forgets it when the list is scrolled or a restriction is switched; here a sort button forgets it too.
void PlanetsListScreen::scan_hovered_row() {
    if (state_.hover_row < 0 || state_.hover_row == state_.last_row) {
        return;
    }
    const std::size_t at = state_.first + static_cast<std::size_t>(state_.hover_row);
    if (at >= state_.list.order.size()) {
        return;
    }
    const sim::PlanetsListPlanet& row = view_.planets[state_.list.order[at]];
    state_.last_row = state_.hover_row;
    state_.scanned_star = row.star;
    // With a SEND button chosen and a ship that can go, the line shows that ship's trip time.
    state_.scan_by_ship = (state_.ship_button == 0 || state_.ship_button == 1) &&
                          sim::nearest_ship(view_, send_kind(state_.ship_button), row.star) >= 0;
}

Transition PlanetsListScreen::handle_input(const InputEvent& event) {
    Transition transition = handle_event(event);
    planets_list_bar_frame(state_);  // the original's bar is drawn (and settled) once per input pass
    return transition;
}

// A list that empties and fills again chooses the colony ship, as the original; with the repair the choice stays.
void PlanetsListScreen::toggle_filter(PlanetsFilter filter) {
    const std::int8_t chosen = state_.ship_button;
    const bool was_empty = state_.list.order.empty();
    // A list that has never had a row holds no choice yet, not one that was taken back: its first rows choose.
    const bool never_chosen = was_empty && !had_rows_ && chosen < 0;
    planets_list_toggle_filter(state_, view_, filter);
    had_rows_ = had_rows_ || !was_empty || !state_.list.order.empty();
    if (keep_send_choice_ && !never_chosen && was_empty != state_.list.order.empty()) {
        planets_list_keep_choice(state_, view_, chosen);
    }
}

// A question or notice of the list takes Escape alone; C and O sound while their buttons have a field.
ClickSound PlanetsListScreen::key_sound(const InputEvent& event) const {
    const char key = field_key(event);
    if (state_.warning_open) {
        return key == kEscapeKey ? ClickSound::field : ClickSound::none;
    }
    if ((key == 'c' && !(state_.colony_field && state_.colony_button != 0)) ||
        (key == 'o' && !(state_.outpost_field && state_.outpost_button != 0))) {
        return ClickSound::none;
    }
    return Screen::key_sound(event);
}

// A click or key on a SEND button: 0 unavailable, 1 available, 2 chosen.
void PlanetsListScreen::press_send(bool outpost) {
    std::uint8_t& button = outpost ? state_.outpost_button : state_.colony_button;
    std::uint8_t& other = outpost ? state_.colony_button : state_.outpost_button;
    if (!(outpost ? state_.outpost_field : state_.colony_field)) {
        OPENMOO2_LOG_DEBUG("ui", "planets list: the {} button has no field", outpost ? "outpost" : "colony");
        return;
    }
    if (button == 0) {
        OPENMOO2_LOG_DEBUG("ui", "planets list: {} button is unavailable", outpost ? "outpost" : "colony");
        return;
    }
    if (button == 2) {  // the chosen one: no choice any more
        button = 1;
        state_.ship_button = -1;
        OPENMOO2_LOG_DEBUG("ui", "planets list: SEND choice taken back");
        return;
    }
    button = 2;
    // The original lights the other one also without such a ship; with the repair only with one that is free.
    other = !keep_send_choice_ || (outpost ? view_.colony_ship : view_.outpost_ship) ? 1 : 0;
    state_.ship_button = outpost ? 1 : 0;
    OPENMOO2_LOG_DEBUG("ui", "planets list: SEND choice is now {}", state_.ship_button);
}

void PlanetsListScreen::hover_at(render::Point at) {
    pointer_ = at;
    state_.hover_row = row_at(at);
}

// The listed row at a place, -1 = none.
std::int32_t PlanetsListScreen::row_at(render::Point at) const {
    std::int32_t row = -1;
    if (at.x < kPlanetFieldLeft || at.x > kPlanetFieldRight + layout_.extra()) {
        return row;
    }
    for (std::size_t r = 0; r < layout_.rows() && state_.first + r < state_.list.order.size(); ++r) {
        const std::int32_t delta = layout_.row_delta(r);
        if (at.y >= kPlanetFieldTop + delta && at.y <= kPlanetFieldBottom + delta + layout_.row_growth(r)) {
            row = static_cast<std::int32_t>(r);
        }
    }
    return row;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RETURN and the arrows are buttons; the sort choices, the restrictions, SEND, the rows and the stars fields.
ClickSound PlanetsListScreen::click_sound(render::Point at) const {
    if (state_.warning_open) {
        return ClickSound::field;  // any click closes the box
    }
    const std::int32_t dx = layout_.extra();
    const std::int32_t down = layout_.down();
    const auto on = [&](const std::shared_ptr<const render::Sprite>& s, render::Point corner) {
        return held_button(s, corner).field.contains(at);
    };
    if (on(art_->return_button, placed(kPlanetReturnAt, layout_)) || on(art_->up, up_at(*art_, layout_)) ||
        on(art_->down, down_at(*art_, layout_))) {
        return ClickSound::button;
    }
    bool field = row_at(at) >= 0 ||
                 (state_.colony_field && state_.colony_button != 0 &&
                  on(art_->colony_button[1], placed(kPlanetColonyButtonAt, layout_))) ||
                 (state_.outpost_field && state_.outpost_button != 0 &&
                  on(art_->outpost_button[1], placed(kPlanetOutpostButtonAt, layout_)));
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        field = field || on(art_->sort_normal[i], {kPlanetSortX[i] + dx, kPlanetSortY + down});
    }
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
        field = field || on(art_->filter_off[i], {kPlanetFilterX + dx, kPlanetFilterY[i] + down});
    }
    for (std::size_t i = 0; i < view_.stars.size(); ++i) {
        field = field || map_star_field(view_, i, layout_.map_box()).contains(at);
    }
    return field ? ClickSound::field : ClickSound::none;
}

// Every field of the original sounds here but the bar's.
bool PlanetsListScreen::has_field_at(render::Point at) const {
    return click_sound(at) != ClickSound::none || press_use(at, MouseButton::left) == PressUse::follows;
}

// The list's own warning box; its field goes into the same table as those of the notices.
void PlanetsListScreen::open_warning(std::string text) {
    state_.warning_open = true;
    state_.warning = std::move(text);
    warning_deaf_ = fields_ && fields_->lost_key() == PlanetsFieldTable::kEscape;
    if (fields_) {
        fields_->box_opens(false);
    }
}

// One input event: warning box, wheel, keys, scroll bar, row hover, then clicks.
Transition PlanetsListScreen::handle_event(const InputEvent& event) {
    const std::int32_t dx = layout_.extra();
    const std::int32_t down = layout_.down();
    if (state_.warning_open) {
        // The warning box is modal: a key or a click closes it and presses nothing below it (seen in the original with
        // a sort button, a restriction and RETURN under the pointer). The list then looks where the pointer is: a star
        // of the map is scanned (#231) and a row, too. With "Larger boxes" nobody sees what lies under the box.
        if (warning_deaf_ && event.type == InputEvent::Type::key_down && event.key == Key::escape) {
            OPENMOO2_LOG_DEBUG("ui", "planets list: the warning box does not hear Escape");
            return Transition::stay();
        }
        const bool click = event.type == InputEvent::Type::mouse_down;
        if (event.type == InputEvent::Type::key_down || click) {
            OPENMOO2_LOG_DEBUG("ui", "planets list: warning box closed");
            state_.warning_open = false;
            state_.warning.clear();
            state_.warning_frame = 0;
            state_.warning_step = 1;
        }
        if (click && !access_look().large_boxes) {
            hover_at(event.pos);
            for (std::size_t i = 0; i < view_.stars.size(); ++i) {
                if (map_star_field(view_, i, layout_.map_box()).contains(event.pos)) {
                    state_.scanned_star = static_cast<std::int32_t>(i);
                    state_.scan_by_ship = false;
                    break;
                }
            }
        }
        return Transition::stay();
    }
    // The wheel scrolls.
    if (event.type == InputEvent::Type::mouse_wheel) {
        planets_list_scroll(state_, -event.wheel);
        InputEvent move = event;  // another planet is under the pointer now
        move.type = InputEvent::Type::mouse_move;
        return handle_event(move);
    }
    // Keys.
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            OPENMOO2_LOG_DEBUG("ui", "planets list: closed with Escape");
            return Transition::pop();
        }
        if (event.key == Key::up || event.key == Key::down || event.key == Key::page_up ||
            event.key == Key::page_down) {
            const std::int32_t step = event.key == Key::up        ? -1
                                      : event.key == Key::down    ? 1
                                      : event.key == Key::page_up ? -state_.visible
                                                                  : state_.visible;
            planets_list_scroll(state_, step);
            OPENMOO2_LOG_DEBUG("ui", "planets list: scrolled by {} rows, first row {}", step, state_.first);
        }
        // The digits 1..5 switch the restrictions (the keys of the original; verified), '-' and '+' scroll up and down.
        if (event.key == Key::character && event.character >= '1' && event.character <= '5') {
            toggle_filter(static_cast<PlanetsFilter>(static_cast<std::size_t>(event.character - '1')));
            list_sorted();
            store_choices();
        }
        if (event.key == Key::character && (event.character == '-' || event.character == '+')) {
            planets_list_scroll(state_, event.character == '+' ? 1 : -1);
        }
        if (event.key == Key::character && (event.character == 'c' || event.character == 'o')) {
            press_send(event.character == 'o');
        }
        return Transition::stay();
    }
    // Dragging the scroll bar.
    render::Rect bar_field = kPlanetBarField;
    bar_field.h += down;
    if (bar_hold_.takes(event, bar_field, dx)) {
        const std::size_t first = state_.first;
        with_bar(state_, [&](ScrollBar& bar) { bar.hold(event.pos.y - kPlanetBarField.y); });
        if (state_.first != first) {
            state_.last_row = -1;
        }
    }
    if (bar_hold_.held()) {
        state_.hover_row = -1;
        return Transition::stay();  // no row reacts to a pointer that holds the bar
    }
    // The row under the pointer.
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        hover_at(event.pos);
        scan_hovered_row();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const auto rect_of = [](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
            return s ? render::Rect{at.x, at.y, s->size.w, s->size.h} : render::Rect{};
        };
        if (rect_of(art_->return_button, placed(kPlanetReturnAt, layout_)).contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "planets list: closed with RETURN");
            return Transition::pop();
        }
        if (rect_of(art_->up, up_at(*art_, layout_)).contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "planets list: arrow up");
            planets_list_scroll(state_, -1);
        } else if (rect_of(art_->down, down_at(*art_, layout_)).contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "planets list: arrow down");
            planets_list_scroll(state_, 1);
        }
        for (std::size_t i = 0; i < view_.stars.size(); ++i) {
            if (map_star_field(view_, i, layout_.map_box()).contains(event.pos)) {
                state_.scanned_star = static_cast<std::int32_t>(i);  // a click on a star scans it ...
                state_.scan_by_ship = false;
                OPENMOO2_LOG_DEBUG("ui", "planets list: star {} clicked on the small map", i);
                if (state_.list.order.size() > layout_.rows() &&
                    !planets_list_show_star(state_, view_, i, !original_orders_)) {
                    // ... and scrolls the list to it; a star without listed planets opens the warning box instead
                    OPENMOO2_LOG_DEBUG("ui", "planets list: star {} has no listed planet, warning box", i);
                    open_warning(
                        !view_.stars[i].explored && !unexplored_text_[0].empty()
                            ? unexplored_text_.at(access_language() == Language::german ? 1 : 0)
                            : format_game_text(art_->texts.h_string(kHNoPlanetsInStar),
                                               std::array<FormatArg, 1>{std::string_view{view_.stars[i].name}}));
                }
                break;
            }
        }
        // The SEND buttons choose which kind of ship the trip times and the nearest-ship line refer to.
        if (state_.colony_button != 0 &&
            rect_of(art_->colony_button[1], placed(kPlanetColonyButtonAt, layout_)).contains(event.pos)) {
            press_send(false);
        } else if (state_.outpost_button != 0 &&
                   rect_of(art_->outpost_button[1], placed(kPlanetOutpostButtonAt, layout_)).contains(event.pos)) {
            press_send(true);
        }
        if (undo_) {
            if (auto next = icon_clicked(event.pos)) {
                return std::move(*next);
            }
        }
        if (send_ && (state_.ship_button == 0 || state_.ship_button == 1) && state_.hover_row >= 0) {
            // A row click with a SEND button chosen orders the nearest ship of that kind to the row's planet.
            const sim::PlanetsListPlanet& row =
                view_.planets[state_.list.order[state_.first + static_cast<std::size_t>(state_.hover_row)]];
            const std::int32_t ship = sim::nearest_ship(view_, send_kind(state_.ship_button), row.star, row.planet);
            if (ship >= 0) {
                check_buttons_ = true;  // also when the player says NO
                OPENMOO2_LOG_DEBUG("ui", "planets list: ship {} is asked to go to planet {} of star {}",
                                   view_.ships[static_cast<std::size_t>(ship)].slot, row.planet, row.star);
                Transition next = send_(view_.ships[static_cast<std::size_t>(ship)].slot, row.star, row.planet);
                if (next.kind != Transition::Kind::stay) {
                    state_.hover_row = -1;  // no row is lit under a box (seen 2026-12-24)
                    return next;
                }
            }
        }
        for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
            if (rect_of(art_->sort_normal[i], {kPlanetSortX[i] + dx, kPlanetSortY + down}).contains(event.pos)) {
                planets_list_set_sort(state_, view_, static_cast<sim::PlanetsSort>(i));
                store_choices();
            }
        }
        for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
            if (rect_of(art_->filter_off[i], {kPlanetFilterX + dx, kPlanetFilterY[i] + down}).contains(event.pos)) {
                toggle_filter(static_cast<PlanetsFilter>(i));
                store_choices();
            }
        }
    }
    return Transition::stay();
}

// The original makes the mouse fields of the icons only together with the others after a question of the list, for the
// rows that show an icon then; they stay at their place when the list scrolls.
void PlanetsListScreen::register_icon_fields() {
    icon_fields_.assign(layout_.rows(), {});
    for (std::size_t r = 0; r < icon_fields_.size(); ++r) {
        const std::size_t at = state_.first + r;
        for (std::size_t k = 0; k < 2; ++k) {
            icon_fields_[r][k] = at < state_.list.order.size() &&
                                 ship_for_planet(view_, view_.planets[state_.list.order[at]], k == 0 ? 1 : 4) >= 0;
        }
    }
}

std::optional<Transition> PlanetsListScreen::icon_clicked(render::Point at) {
    const auto& icon = art_->ship_icons[std::min<std::size_t>(view_.viewer_colour, art_->ship_icons.size() - 1)];
    if (!icon) {
        return std::nullopt;
    }
    for (std::size_t r = 0; r < layout_.rows() && state_.first + r < state_.list.order.size(); ++r) {
        const sim::PlanetsListPlanet& planet = view_.planets[state_.list.order[state_.first + r]];
        for (std::size_t k = 0; k < 2; ++k) {
            const std::uint8_t kind = k == 0 ? 1 : 4;
            std::int32_t ship = -1;
            if (original_orders_) {
                const std::int32_t left = k == 0 ? 100 - icon->size.w : 102;
                const std::int32_t bottom = layout_.row_delta(r) + layout_.row_growth(r) + (k == 0 ? 82 : 84);
                const render::Rect field{left, bottom - icon->size.h, icon->size.w + 1, icon->size.h + 1};
                if (r >= icon_fields_.size() || !icon_fields_[r][k] || !field.contains(at)) {
                    continue;
                }
                ship = sim::nearest_ship(view_, kind, planet.star, planet.planet);
            } else if (ship_icon_rect(icon->size, kind, r, layout_).contains(at)) {
                ship = ship_for_planet(view_, planet, kind);
                if (ship < 0) {
                    continue;
                }
            } else {
                continue;
            }
            if (ship < 0) {
                // The original's field takes the click and finds no ship: the order is one of an earlier visit.
                OPENMOO2_LOG_DEBUG("ui", "planets list: the icon's field finds no ship for planet {}", planet.planet);
                open_warning(format_game_text(art_->texts.h_string(k == 0 ? kHNoUndoColony : kHNoUndoOutpost),
                                              std::array<FormatArg, 1>{std::string_view{planet.name}}));
                check_buttons_ = true;
                state_.hover_row = -1;
                return Transition::stay();
            }
            OPENMOO2_LOG_DEBUG("ui", "planets list: ship icon clicked, ship {} on the way to planet {}",
                               view_.ships[static_cast<std::size_t>(ship)].slot, planet.planet);
            check_buttons_ = true;
            state_.hover_row = -1;
            return undo_(view_.ships[static_cast<std::size_t>(ship)], planet);
        }
    }
    return std::nullopt;
}

// Animation passes, then a changed view and the button check after a question.
Transition PlanetsListScreen::tick() {
    if (passes_.tick()) {
        // One pass: the route line moves on, the letters of the ships glow up and down and the scanned star twinkles.
        state_.route_phase = (state_.route_phase + 1) % 8;
        state_.star_frame = (state_.star_frame + 1) % kPlanetsMapStarFrames;
        state_.letter_phase += 2 * state_.letter_step;
        if (state_.letter_phase > 2 || state_.letter_phase < 1) {
            state_.letter_step = -state_.letter_step;
        }
    }
    if (box_passes_.tick() && state_.warning_open) {
        // The lights of the warning box run to and fro between 0 and 6.
        if (state_.warning_frame == 0) {
            state_.warning_step = 1;
        } else if (state_.warning_frame == static_cast<std::int32_t>(kWarningBoxFrames) - 1) {
            state_.warning_step = -1;
        }
        state_.warning_frame += state_.warning_step;
    }
    // Only the screen on top ticks: while a question or a message is open the list stays as it was, as in the original.
    if (refresh_) {
        if (auto fresh = refresh_()) {
            planets_list_view_changed(state_, view_, fresh->view);
            view_ = std::move(fresh->view);
            art_ = std::move(fresh->art);
            if (!fresh->parsecs.empty()) {
                parsecs_ = std::move(fresh->parsecs);
            }
            check_buttons_ = true;
            state_.refiltered = false;
            for (sim::PlanetsListShip& ship : view_.ships) {
                ship.passed_over =
                    original_orders_ && !ship.free && std::ranges::find(left_out_, ship.slot) != left_out_.end();
            }
        }
    }
    if (check_buttons_ && !state_.warning_open) {
        const std::int8_t chosen = state_.ship_button;
        planets_list_reset_buttons(state_, view_);
        if (keep_send_choice_) {
            planets_list_keep_choice(state_, view_, chosen);
        }
        // After a question the original looks at all ships of the chosen kind again, also at those with an order.
        state_.looked_at = state_.ship_button == 0 ? 0 : 1;
        for (sim::PlanetsListShip& ship : view_.ships) {
            if (original_orders_ && ship.passed_over && ship.kind == send_kind(state_.looked_at)) {
                ship.passed_over = false;
                std::erase(left_out_, ship.slot);
            }
        }
        make_button_fields();
        register_icon_fields();
        if (fields_) {
            std::size_t made = (view_.colony_ship ? 1U : 0U) + (view_.outpost_ship ? 1U : 0U);
            for (const std::array<bool, 2>& row : icon_fields_) {
                made += (row[0] ? 1U : 0U) + (row[1] ? 1U : 0U);
            }
            fields_->list_made(made);
        }
        state_.shown_turns = -1;
        hover_at(pointer_);  // a key closed the box: the row under the pointer is lit again
        check_buttons_ = false;
    }
    return Transition::stay();
}

// Another canvas: more or fewer lines, the list keeps its place.
void PlanetsListScreen::canvas_changed() {
    layout_ = PlanetsListLayout::for_canvas({canvas_width(), canvas_height()});
    planets_list_resize(state_, static_cast<std::int32_t>(layout_.rows()), layout_.track());
    icon_fields_.clear();
    OPENMOO2_LOG_DEBUG("ui", "planets list: canvas {}x{}, {} rows", layout_.width, layout_.height, layout_.rows());
}

// The open warning, for "Larger boxes".
std::function<void(Surface&)> PlanetsListScreen::inner_box() const {
    if (!state_.warning_open || !art_->warning_box || !art_->fonts) {
        return {};
    }
    return [this](Surface& to) {
        draw_warning_box(to, *art_->warning_box, *art_->fonts, state_.warning,
                         static_cast<std::size_t>(state_.warning_frame));
    };
}

// Draws, on a larger canvas with the background made for it and distance labels.
void PlanetsListScreen::draw(Surface& surface) {
    state_.boxes = box_scale();
    state_.bar_held = bar_hold_.held();
    const render::Size size{layout_.width, layout_.height};
    const bool wide = !layout_.original_size() && surface.pixels().size() == size;
    if (wide && wide_background_.size() != size && art_->background) {
        wide_background_ = make_planets_picture(*art_->background, layout_);
    }
    draw_planets_list(surface, *art_, view_, state_,
                      {.layout = layout_, .background = wide ? &wide_background_ : nullptr, .parsecs = &parsecs_});
    if (overlays_ != nullptr && overlays_->distances && art_->fonts && !state_.warning_open &&
        layout_.column(PlanetColumn::distance) == nullptr) {
        draw_distances(surface, *art_->fonts, view_, state_, parsecs_, layout_);
    }
}

}  // namespace openmoo2::ui
