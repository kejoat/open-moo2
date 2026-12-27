// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "map_star_names.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/map_growth.hpp"
#include "openmoo2/ui/map_names.hpp"

namespace openmoo2::ui {
namespace {

// Outline, spacing and colour limits of the names on the map.
constexpr std::uint8_t kNameOutline = 2;
constexpr std::uint8_t kNameOutlineSlot0 = 1;  // outline of the text's colour-slot-0 pixels
constexpr unsigned kNameOutlineStyle = 4;
constexpr std::int32_t kNameSpacing = 1;
constexpr int kBrightestPlain = 16;  // a glowing plain name ends at this colour
// A glowing name in an empire's colour is at most this far above its colour.
constexpr int kEmpireShades = 8;         // not an empire: shades
constexpr int kNewShades = 3;            // the same for a new colour: the green ramp has only three more
constexpr std::size_t kWhiteEmpire = 3;  // two empire colours have their own rules
constexpr std::size_t kPurpleEmpire = 5;
constexpr int kPromiseBody = 0x78, kPromiseSecond = 0x79;  // the line of an empire with a new colour: made from green
constexpr std::uint8_t kPromiseLine[8] = {0x80, 0x7B, 0x78, 0x2C, 0x86, 0x9F, 0x83, 0x7E};
constexpr std::int32_t kGateGap = 4;
constexpr double kHalfPixel = 0.5;   // a place counts from the middle of a pixel, a picture from its corner
constexpr std::int32_t kMiddle = 4;  // a star's bright middle reaches this far: no sign of another star lies on it

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The colours of a plain name, or of an empire's, at a step of the glow.
Colours plain_colours(int shine) {
    Colours out;
    const int text =
        shine > 0 ? std::clamp(kPlainText[1] + shine * 9 / 5, int{kPlainText[0]}, kBrightestPlain) : kPlainText[1];
    out.fill(static_cast<std::uint8_t>(text));
    out[0] = kPlainText[0];
    return out;
}

// `darker`: the name of a star with outposts only, of an empire with a new colour (the others are darkened there).
Colours empire_colours(const Surface& surface, std::size_t colour, int shine, int darker = 0) {
    Colours out;
    const EmpireInk ink(surface.palette(), kMapEmpires, colour);
    const std::uint8_t* base = kEmpireText[ink.row()];
    const int more = colour == kWhiteEmpire ? shine * 7 / 4 : shine * 3 / 2;
    const int most = is_new_colour(colour) ? kNewShades : kEmpireShades;
    out.fill(ink(std::min(base[1] + more, base[1] + most) - darker));
    out[0] = ink(base[0]);
    return out;
}

// The name as shown: in brackets when unexplored, small letters for outposts only.
std::string shown_name(const sim::StarSight& s) {
    std::string name = s.foreign_unexplored ? "(" + s.name + ")" : s.name;
    if (s.outposts_only) {
        std::ranges::transform(name, name.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    }
    return name;
}

// The style of the names, without colours.
render::TextStyle name_style(std::uint16_t scale) noexcept {
    render::TextStyle style;
    style.font = name_font(scale);
    style.outline_style = kNameOutlineStyle;
    style.outline_colour = kNameOutline;
    style.outline_slot0 = kNameOutlineSlot0;
    style.hspace = kNameSpacing;
    return style;
}

// Where a star's name stands.
struct NamePlace {
    std::string text{};
    render::Point centre{};  // of the star
    render::Rect box{};
    bool at_border = false;  // moved in from the window's left or right edge
};

// The row where a star's picture ends. Rounded once, place and size together, so that a name under a growing star moves
// evenly.
std::int32_t below_star(const MapViewport& viewport, const sim::GalaxyView& view, std::size_t star) noexcept {
    const sim::StarSight& s = view.stars[star];
    if (!viewport.fine) {
        return viewport.to_screen(s.x, s.y).y + shown_star_side(viewport, view, star) / 2;
    }
    return static_cast<std::int32_t>(
        std::floor(growing_place(viewport, s.x, s.y).y + exact_star_side(viewport, view, star) / 2.0 - kHalfPixel));
}

NamePlace name_place(render::Size screen, const GalaxyMapArt& art, const sim::GalaxyView& view, std::size_t star,
                     const MapViewport& viewport) {
    const sim::StarSight& s = view.stars[star];
    const render::TextStyle style = name_style(viewport.scale);
    NamePlace out{.text = shown_name(s), .centre = viewport.to_screen(s.x, s.y)};
    const std::int32_t width = render::text_width(*art.fonts, style, out.text);
    const std::int32_t top = below_star(viewport, view, star) - s.size;
    std::int32_t left = out.centre.x + 1 - width / 2;
    // In the whole galaxy view a name that would leave the window sticks to its left or right border. There the
    // original skips the spacing of zero-width glyphs (issue #92; inside it does not). A shared name does so in a wide
    // galaxy only, whose outermost stars stand nearer to the border than half a name (#1683). On the way out of that
    // view the seamless zoom lets it slide under its star.
    const bool moves = s.shares.size() <= 1 || sim::wide_galaxy(view.width, view.height);
    if (const double inside = viewport.names_inside(); moves && inside > 0.0) {
        const std::int32_t usual = left;
        const render::ClipRect area = MapLayout::for_canvas(screen).area();
        if (left < area.x1) {
            left = area.x1;
            out.at_border = true;
        } else if (left + width > area.x2) {
            left = area.x2 + 1 - width;
            out.at_border = true;
        }
        if (viewport.fine) {
            left = usual + static_cast<std::int32_t>(std::lround((left - usual) * inside));
        }
    }
    out.box = {left, top, width, art.fonts->faces[style.font].height};
    return out;
}

// The box a shape or a row of shapes takes, around its first centre.
render::Rect shape_box(render::Point centre, std::int32_t count = 1) noexcept {
    return {centre.x - kSignBox / 2, centre.y - kSignBox / 2, count * kSignBox, kSignBox};
}

constexpr std::size_t kBesideName = 3;  // the first places of a shape stand beside the name

// The places of a shape (or a row of `count`) at a named star, the original spot `usual` first: beside the name, below
// it, close above the star.
std::vector<render::Rect> shape_places(const NamePlace& name, render::Point usual, std::int32_t count) {
    const std::int32_t width = count * kSignBox;
    const std::int32_t middle = name.box.y + name.box.h / 2;
    const std::int32_t below = name.box.y + name.box.h + kSignBox / 2 + 1;
    const std::int32_t above = name.centre.y - kMiddle - kSignBox / 2 - 2;
    const std::int32_t level = name.centre.y - kMiddle - 1;  // a little above the star, at its left or right
    const auto row = [&](std::int32_t left, std::int32_t y) {
        return render::Rect{left, y - kSignBox / 2, width, kSignBox};
    };
    return {shape_box(usual, count),
            row(name.box.x - width - 1, middle),
            row(name.box.x + name.box.w + 1, middle),
            row(name.centre.x - width / 2, below),
            row(name.centre.x - width / 2, above),
            row(name.centre.x - kMiddle - 2 - width, level),
            row(name.centre.x + kMiddle + 3, level)};
}

// More places for a shape whose usual one reaches out of the map's window (#549), so that it need not cover its own
// name or star: all around the two, the nearest first.
void add_edge_places(std::vector<render::Rect>& places, const NamePlace& name, std::int32_t count) {
    constexpr std::int32_t kStep = 2;
    constexpr std::int32_t kBeyond = kSignBox + 1;  // how far past the name's ends and below it
    const std::int32_t width = count * kSignBox;
    const render::Rect star{name.centre.x - kMiddle, name.centre.y - kMiddle, 2 * kMiddle + 1, 2 * kMiddle + 1};
    const std::size_t first = places.size();
    for (std::int32_t y = star.y - kSignBox - 1; y <= name.box.y + name.box.h + kBeyond; y += kStep) {
        for (std::int32_t x = name.box.x - kBeyond; x <= name.box.x + name.box.w + 1; x += kStep) {
            const render::Rect r{x, y, width, kSignBox};
            if (!overlaps(r, name.box) && !overlaps(r, star)) {
                places.push_back(r);
            }
        }
    }
    std::ranges::stable_sort(std::ranges::subrange(places.begin() + static_cast<std::ptrdiff_t>(first), places.end()),
                             {}, [&](const render::Rect& r) {
                                 return std::abs(2 * r.x + r.w - 2 * name.centre.x) +
                                        std::abs(2 * r.y + r.h - 2 * name.centre.y);
                             });
}

// The centre of the shape at the left end of a placed row.
render::Point first_centre(const render::Rect& r) noexcept {
    return {r.x + kSignBox / 2, r.y + kSignBox / 2};
}

// A name in the colours of every empire that has a colony at the star: each gets columns for its colonies, in the order
// of the empires. It has no outline.
void draw_shared_name(Surface& surface, const GalaxyMapArt& art, render::TextStyle style, const sim::StarSight& s,
                      const std::string& name, render::Point at, std::int32_t width,
                      const std::optional<MapMarks::Shine>& shine) {
    std::int32_t colonies = 0;
    for (const sim::StarShare& share : s.shares) {
        colonies += share.colonies;
    }
    const render::ClipRect area = *surface.clip();
    style.outline_style = 0;
    const std::int32_t unit = (width * 10 / colonies + 9) / 10;
    const int more = shine ? shine->glow : 0;
    std::int32_t from = at.x;
    for (const sim::StarShare& share : s.shares) {
        const std::int32_t to = from + std::min(width, share.colonies * unit);
        style.colours = empire_colours(surface, share.colour, 0);
        if (is_new_colour(share.colour)) {
            style.colours = empire_colours(surface, share.colour, more);
        } else {
            for (std::uint8_t& c : style.colours) {
                c = static_cast<std::uint8_t>(c + more);
            }
        }
        render::ClipRect part = area;
        part.x1 = std::max(part.x1, from);
        part.x2 = std::min(part.x2, to - 1);
        if (part.x1 <= part.x2) {
            render::draw_text(surface.pixels(), *art.fonts, style, at, name, &part);
        }
        from = to;
    }
}

}  // namespace

// The glow step for this name; with several owners it moves on.
MapMarks::Shine MapMarks::take_name(bool several) noexcept {
    if (access_look().calm) {
        return {.name = 2, .glow = 0};
    }
    const Shine out{.name = name, .glow = glow};
    if (several) {
        glow = static_cast<std::int8_t>(glow + glow_step);
        if (glow == 0 || glow == 3) {
            glow_step = static_cast<std::int8_t>(-glow_step);
        }
    }
    name = static_cast<std::int8_t>(name + name_step);
    if (name == 3 || name == -1) {
        name_step = static_cast<std::int8_t>(-name_step);
    }
    return out;
}

// The animation frame of a fleet icon.
std::uint8_t MapMarks::take_icon(std::uint8_t picture, bool marked) noexcept {
    if (picture >= icon_frame.size()) {
        return 0;
    }
    if (access_look().calm) {
        return 0;  // draw_fleets marks it
    }
    const std::uint8_t frame = marked ? icon_frame[picture] : std::uint8_t{0};
    icon_frame[picture] = static_cast<std::uint8_t>((frame + 1U) % kIconFrames);
    return frame;
}

// One pass of the map's animations for the pointed star and the fleets.
void MapMarks::pass(const sim::GalaxyView& view, std::optional<std::size_t> trip_star) noexcept {
    for (const auto& star : {trip_star, hover_star, box_star}) {
        if (star && has_map_name(view, *star)) {
            take_name(view.stars[*star].shares.size() > 1);
        }
    }
    for (std::size_t i = view.fleets.size(); i-- > 0;) {
        if (!view.fleets[i].selected && hover_fleet != i) {
            take_icon(view.fleets[i].picture, false);
        }
    }
    for (const sim::FleetSight& f : view.fleets) {
        if (f.selected) {
            take_icon(f.picture, true);
        }
    }
    if (hover_fleet && *hover_fleet < view.fleets.size()) {
        take_icon(view.fleets[*hover_fleet].picture, true);
    }
}

// Whether a star has a name on the map.
bool has_map_name(const sim::GalaxyView& view, std::size_t star) noexcept {
    return star < view.stars.size() && view.stars[star].spectral != sim::StarClass::black_hole &&
           view.stars[star].name_tone != sim::NameTone::hidden;
}

render::Rect map_name_box(render::Size screen, const GalaxyMapArt& art, const sim::GalaxyView& view,
                          const MapViewport& viewport, std::size_t star) {
    const sim::StarSight& s = view.stars[star];
    if (art.fonts && has_map_name(view, star)) {
        return name_place(screen, art, view, star, viewport).box;
    }
    const render::Point c = viewport.to_screen(s.x, s.y);
    return {c.x + 1, c.y + shown_star_side(viewport, view, star) / 2 - s.size, 0, 0};
}

std::size_t name_font(std::uint16_t scale) noexcept {
    // Between the original's four scales (10, 15, 20, 30: larger and wide galaxies): the font of the nearest.
    return scale <= 10 ? 3 : (scale >= 25 ? 1 : 2);
}

std::int32_t map_name_width(const GalaxyMapArt& art, const MapViewport& viewport, const sim::StarSight& star) {
    return art.fonts ? render::text_width(*art.fonts, name_style(viewport.scale), shown_name(star)) : 0;
}

std::string_view class_letter(sim::StarClass spectral) noexcept {
    static constexpr std::array<std::string_view, 6> kEnglish{"B", "W", "Y", "O", "R", "N"};
    static constexpr std::array<std::string_view, 6> kGerman{"B", "W", "G", "O", "R", "N"};
    const auto cls = static_cast<std::size_t>(spectral);
    if (cls >= kEnglish.size()) {
        return {};
    }
    return access_language() == Language::german ? kGerman[cls] : kEnglish[cls];
}

std::vector<StarSigns> layout_map_signs(render::Size screen, const GalaxyMapArt& art, const sim::GalaxyView& view,
                                        const MapViewport& viewport, std::span<const render::Rect> rather_not) {
    std::vector<StarSigns> out;
    if (!access_signs() || !art.fonts) {
        return out;
    }
    const std::size_t stars = view.stars.size();
    out.resize(stars);
    std::vector<NamePlace> places(stars);
    std::vector<render::Rect> names(stars), middles(stars);
    for (std::size_t i = 0; i < stars; ++i) {
        const sim::StarSight& s = view.stars[i];
        const render::Point c = viewport.to_screen(s.x, s.y);
        middles[i] = {c.x - kMiddle, c.y - kMiddle, 2 * kMiddle + 1, 2 * kMiddle + 1};
        if (has_map_name(view, i)) {
            places[i] = name_place(screen, art, view, i, viewport);
            names[i] = {places[i].box.x - 1, places[i].box.y, places[i].box.w + 2, places[i].box.h};
        }
    }
    // The owners' shapes first, since they stay; then the promises and the letters.
    std::vector<MapSignWish> wishes;
    struct Take {
        std::size_t star = 0;
        std::vector<std::uint8_t> colours{};  // empty: the class letter
    };
    std::vector<Take> takes;
    const render::ClipRect area = MapLayout::for_canvas(screen).area();
    const auto in_window = [&](std::size_t star) {
        const render::Point c = viewport.to_screen(view.stars[star].x, view.stars[star].y);
        return c.x >= area.x1 && c.x < area.x2 && c.y >= area.y1 && c.y < area.y2;
    };
    const auto wish = [&](std::size_t star, std::vector<render::Rect> rects, bool stays,
                          std::vector<std::uint8_t> colours) {
        const bool seen = in_window(star);
        const render::Rect usual = rects.front();
        if (!seen) {
            // Only beside a name that reaches at least a sign's width into the window: no lone sign of a star that is
            // not shown.
            const render::Rect well_inside{area.x1 + kSignBox, area.y1 + kSignBox / 2,
                                           area.x2 - area.x1 + 1 - 2 * kSignBox, area.y2 - area.y1 + 1 - kSignBox};
            rects.resize(overlaps(places[star].box, well_inside) ? std::min(rects.size(), kBesideName) : 0);
        } else if (stays && (usual.x < area.x1 || usual.y < area.y1 || usual.x + usual.w - 1 > area.x2 ||
                             usual.y + usual.h - 1 > area.y2)) {
            add_edge_places(rects, places[star], usual.w / kSignBox);
        }
        wishes.push_back({.own = star, .places = std::move(rects), .stays = stays, .seen = seen});
        takes.push_back({star, std::move(colours)});
    };
    const auto half_of = [&](std::size_t i) { return shown_star_side(viewport, view, i) / 2; };
    for (const bool promise : {false, true}) {
        for (std::size_t i = 0; i < stars; ++i) {
            const sim::StarSight& s = view.stars[i];
            if (!has_map_name(view, i)) {
                continue;
            }
            const NamePlace& n = places[i];
            const std::int32_t middle = n.box.y + n.box.h / 2;
            if (promise) {
                if (s.shares.size() <= 1 && s.promised_to_colour < kAllColours) {
                    const std::int32_t after = n.centre.x - n.box.w / 2 + n.box.w + kSignBox / 2 + 1;
                    wish(i, shape_places(n, {after, n.box.y + n.box.h}, 1), true, {s.promised_to_colour});
                }
            } else if (s.shares.size() > 1) {
                const auto count = static_cast<std::int32_t>(s.shares.size());
                std::vector<std::uint8_t> colours;
                for (const sim::StarShare& share : s.shares) {
                    colours.push_back(share.colour);
                }
                const render::Point usual{n.box.x - kSignBox / 2 - 1 - (count - 1) * kSignBox, middle};
                wish(i, shape_places(n, usual, count), true, std::move(colours));
            } else if (s.name_tone == sim::NameTone::owner) {
                wish(i, shape_places(n, {n.box.x - kSignBox / 2 - 1, middle}, 1), true, {s.owner_colour});
            }
        }
    }
    const std::int32_t height = art.fonts->faces[0].height;
    for (std::size_t i = 0; i < stars; ++i) {
        const sim::StarSight& s = view.stars[i];
        const std::string_view letter = class_letter(s.spectral);
        const render::Point c = viewport.to_screen(s.x, s.y);
        if (letter.empty() || !in_window(i)) {
            continue;
        }
        render::TextStyle style;
        style.font = 0;
        const std::int32_t w = render::text_width(*art.fonts, style, letter);
        const std::int32_t half = half_of(i);
        const auto at = [&](std::int32_t x, std::int32_t y) { return render::Rect{x - 1, y - 1, w + 2, height + 2}; };
        wish(i,
             {at(c.x - half, c.y + 2), at(c.x + half - w, c.y + 2), at(c.x - half, c.y - 2 - height),
              at(c.x + half - w, c.y - 2 - height), at(c.x - half - w, c.y - height / 2),
              at(c.x + half, c.y - height / 2)},
             false, {});
    }
    const render::Rect window{area.x1, area.y1, area.x2 - area.x1 + 1, area.y2 - area.y1 + 1};
    const auto chosen = place_map_signs(wishes, names, middles, rather_not, window);
    for (std::size_t k = 0; k < wishes.size(); ++k) {
        if (!chosen[k]) {
            continue;
        }
        const render::Rect& r = *chosen[k];
        StarSigns& star = out[takes[k].star];
        if (takes[k].colours.empty()) {
            star.letter = render::Point{r.x + 1, r.y + 1};
            continue;
        }
        render::Point centre = first_centre(r);
        for (const std::uint8_t colour : takes[k].colours) {
            star.shapes.emplace_back(centre, colour);
            centre.x += kSignBox;
        }
    }
    return out;
}

// A star's name below it, with the signs of its owners and of a promise.
void draw_star_name(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, const MapViewport& viewport,
                    std::size_t star, std::span<const StarSigns> signs, const std::optional<MapMarks::Shine>& shine) {
    if (!art.fonts || !has_map_name(view, star)) {
        return;
    }
    const sim::StarSight& s = view.stars[star];
    render::TextStyle style = name_style(viewport.scale);
    const int bright = shine ? shine->name : 0;
    const bool owned = s.name_tone == sim::NameTone::owner;
    const bool new_colour = owned && is_new_colour(s.owner_colour);
    style.colours = owned ? empire_colours(surface, s.owner_colour, bright, new_colour && s.outposts_only ? 1 : 0)
                          : plain_colours(bright);
    if (s.outposts_only && !new_colour) {
        const int darker = owned || s.foreign_unexplored ? 1 : 2;
        for (std::size_t k = 1; k < style.colours.size(); ++k) {
            style.colours[k] = static_cast<std::uint8_t>(std::max(style.colours[k] - darker, 0));
        }
    }
    const NamePlace place = name_place(surface.pixels().size(), art, view, star, viewport);
    const std::int32_t left = place.box.x;
    const std::int32_t top = place.box.y;
    const std::int32_t width = place.box.w;
    const auto draw_shapes = [&] {
        if (star < signs.size()) {
            for (const auto& [centre, colour] : signs[star].shapes) {
                draw_empire_sign(surface, centre, colour);
            }
        }
    };
    if (s.shares.size() > 1) {
        draw_shared_name(surface, art, style, s, place.text, {left, top}, width, shine);
        draw_shapes();
        return;
    }
    style.zero_width_no_advance = place.at_border;
    render::draw_text(surface.pixels(), *art.fonts, style, {left, top}, place.text, &*surface.clip());
    draw_shapes();
    if (s.promised_to_colour < kAllColours) {
        // Where the name would stand without the border.
        const EmpireInk ink(surface.palette(), kMapEmpires, s.promised_to_colour);
        const bool new_line = is_new_colour(s.promised_to_colour);
        const std::uint8_t colour = new_line ? ink(kPromiseBody) : kPromiseLine[ink.row()];
        const bool lighter_above = s.promised_to_colour == kWhiteEmpire || s.promised_to_colour == kPurpleEmpire;
        const std::uint8_t second =
            new_line ? ink(kPromiseSecond) : static_cast<std::uint8_t>(lighter_above ? colour - 3 : colour + 1);
        const render::Point from{place.centre.x - width / 2, top + art.fonts->faces[style.font].height};
        const auto line = [&](std::int32_t y, std::uint8_t index) {
            render::LinePattern pattern;
            pattern.fill(index);
            render::draw_pattern_line(surface.pixels(), {from.x, y}, {from.x + width, y}, pattern, 0, &*surface.clip());
        };
        line(from.y, colour);
        if (viewport.scale < 30) {
            line(from.y + 1, second);
        }
    }
}

// The warning of the hyperspace flux at the top of the map.
void draw_flux_label(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, std::uint8_t pulse) {
    if (!view.hyperspace_flux || !art.fonts || art.flux_text.empty()) {
        return;
    }
    constexpr std::uint8_t kDark = 73;
    constexpr std::uint8_t kRed = 76;
    constexpr std::int32_t kTextTop = 24;
    const std::int32_t right = MapLayout::for_canvas(surface.pixels().size()).area().x2 - 1;
    const auto glow = static_cast<std::uint8_t>(pulse * 5 / 9);
    render::TextStyle style;
    style.font = 3;
    style.colours.fill(static_cast<std::uint8_t>(kRed + glow));
    style.colours[0] = kDark;
    style.colours[2] = static_cast<std::uint8_t>(kDark + 1 + glow);
    const std::int32_t width = render::text_width(*art.fonts, style, art.flux_text);
    const auto line = [&](std::int32_t y, std::uint8_t colour) {
        render::LinePattern pattern;
        pattern.fill(colour);
        render::draw_pattern_line(surface.pixels(), {right - width, y}, {right, y}, pattern, 0, nullptr);
    };
    line(kTextTop - 3, kDark);
    line(kTextTop - 2, kRed);
    render::draw_text(surface.pixels(), *art.fonts, style, {right + 1 - width, kTextTop}, art.flux_text, nullptr);
    const std::int32_t below = kTextTop + art.fonts->faces[style.font].height + 1;
    line(below, kRed);
    line(below + 1, kDark);
}

// The marks of jump gates at their stars.
void draw_gate_marks(Surface& surface, render::SmoothPainter* painter, const GalaxyMapArt& art,
                     const sim::GalaxyView& view, const MapViewport& viewport) {
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const sim::StarSight& s = view.stars[i];
        if (!s.gate_first && !s.gate_second) {
            continue;
        }
        // The two marks from the star's middle at one of the original's steps; no width = not there.
        const auto original = [&](std::size_t step) {
            const std::size_t small = step != 0 ? 1 : 0;
            const render::Sprite* left = s.gate_second ? art.gate_marks[0][small].get() : nullptr;
            const render::Sprite* right = s.gate_first ? art.gate_marks[1][small].get() : nullptr;
            const std::int32_t height =
                std::max(left != nullptr ? left->size.h : 0, right != nullptr ? right->size.h : 0);
            const std::int32_t y = star_sprite_width(step, s.size) / 2 - height;
            struct Mark {
                const render::Sprite* picture;
                render::Point at;
            };
            return std::array<Mark, 2>{
                {{left, {left != nullptr ? -left->size.w - kGateGap : 0, y + 2}},
                 {right, {left != nullptr ? kGateGap : (right != nullptr ? -right->size.w - kGateGap : 0), y}}}};
        };
        if (painter == nullptr) {
            const render::Point c = viewport.to_screen(s.x, s.y);
            for (const auto& mark : original(viewport.sprite_step())) {
                if (mark.picture != nullptr) {
                    surface.draw(*mark.picture, {c.x + mark.at.x, c.y + mark.at.y});
                }
            }
            continue;
        }
        const double growth = map_growth(viewport);
        const double most = star_limit(viewport, i);
        const auto way = [&](double a, double b) { return grown(a, b * most, growth); };
        const FinePoint c = growing_place(viewport, s.x, s.y);
        const auto from = original(whole_step(viewport));
        const auto to = original(0);
        for (std::size_t k = 0; k < from.size(); ++k) {
            const render::Sprite* small = from[k].picture;
            const render::Sprite* large = to[k].picture;
            if (small == nullptr || large == nullptr) {
                continue;
            }
            painter->picture(surface.pixels(), *surface.clip(), *small, large, detail_share(growth),
                             {c.x + way(from[k].at.x - kHalfPixel, to[k].at.x - kHalfPixel),
                              c.y + way(from[k].at.y - kHalfPixel, to[k].at.y - kHalfPixel),
                              way(small->size.w, large->size.w), way(small->size.h, large->size.h)});
        }
    }
}

}  // namespace openmoo2::ui
