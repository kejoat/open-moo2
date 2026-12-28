// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen's pictures: loading, the small map with fleets and lines, and drawing.
#include "openmoo2/ui/fleets_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kFleetArchive = "FLEET.LBX";
constexpr std::string_view kShipArchive = "SHIPS.LBX";
// Archive entries of the screen's pictures.
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntryThumb = 1;
constexpr std::size_t kEntryRelocate = 7;
constexpr std::size_t kEntrySupport = 9;
constexpr std::size_t kEntryCombat = 10;
constexpr std::size_t kEntryDimAll = 13;
constexpr std::size_t kEntryDimRelocate = 14;
constexpr std::size_t kEntryDimScrap = 15;
constexpr std::size_t kEntryDimLeaders = 16;
constexpr std::size_t kEntrySelectedBox = 17;
constexpr std::size_t kEntryScannedBox = 18;
constexpr std::size_t kEntrySmallIcons = 19;  // 19 + picture
constexpr std::size_t kEntryStars = 34;       // 34 + marker class
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kShipPaletteEntry = 49;  // inside a colour block: the picture that carries its palette part
constexpr std::size_t kFontPalette = 0;
constexpr std::int32_t kMapDivisorX = 506000 / 305;  // the original's scale of the small map: 506000 / width
constexpr std::int32_t kMapDivisorY = 400000 / 182;
constexpr std::size_t kEntryPortrait = 45;  // + picture number of the leader; not the ones of the leaders screen

// The patterns of the lines (docs/re/fleets-screen.md "Lines"): a trip that works and the own fleets, a trip that does
// not and the foreign fleets, the relocations.
constexpr render::LinePattern kGreenLine = {110, 111, 114, 116, 116, 114, 111, 110};
constexpr render::LinePattern kRedLine = {73, 74, 77, 79, 79, 77, 74, 73};
constexpr render::LinePattern kRelocationLine = {6, 7, 7, 8, 8, 9, 9, 10};
constexpr std::uint8_t kScannedStarColour = 0x71;

// Draws the sprite if it was loaded.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// The ship's SHIPS.LBX entry: the owner's colour block, then the picture number; every other owner uses block 8.
std::size_t ship_entry(const sim::FleetsShip& s) {
    return ship_block(s.colour) * kShipsPerColour + s.picture;
}

// The star's position on a small map before the marker offset: x0 + (x * 1000 / S) * 10 / divisor.
render::Point star_anchor(const sim::FleetsView& view, std::size_t index, std::int32_t divisor_x,
                          std::int32_t divisor_y, const render::Rect& box = kFleetsMapBox) {
    const sim::PlanetsMapStar& star = view.stars[index];
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    return {box.x + (star.x * 1000 / scale) * 10 / divisor_x, box.y + (star.y * 1000 / scale) * 10 / divisor_y};
}

// The thumb of the scroll bar: twelve vertical lines (x 606..617) whose colour steps 166, 165, 165, 164 ... down to
// 160, over the track picture's frame (docs/re/fleets-screen.md "Scroll bar").
void draw_thumb(Surface& surface, const FleetsArt& art, const ScrollBar& bar, const FleetsLayout& layout) {
    const std::int32_t dx = layout.extra();
    const std::int32_t h = bar.height();
    const std::int32_t top = kFleetsThumbAt.y + bar.top();
    surface.set_clip({606 + dx, kFleetsThumbAt.y, 618 + dx, kFleetsThumbAt.y + bar.track});
    std::int32_t colour = 166;
    for (std::int32_t k = 0; k < 12; ++k) {
        for (std::int32_t y = top + 1; y <= top + h; ++y) {
            if (y <= kFleetsThumbAt.y + bar.track) {
                surface.pixels().put({606 + dx + k, y}, static_cast<std::uint8_t>(colour));
            }
        }
        if (k % 2 == 0) {
            --colour;
        }
    }
    surface.clear_clip();
    if (art.thumb) {
        const RowInsert longer{.before = 120, .first = 100, .last = 120, .count = layout.grid_down()};
        draw_tall_sprite(surface, *art.thumb, {kFleetsThumbAt.x + dx, kFleetsThumbAt.y}, longer);
    }
}

// Ships of the shown fleet, 0 without one.
std::size_t ships_in(const sim::FleetsView& view, const FleetsState& state) {
    return state.icon >= 0 ? view.ships[static_cast<std::size_t>(state.icon)].size() : 0;
}

// The relocations, the trip of the selected ships and the courses of the fleets, in the original's order.
void draw_lines(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, const FleetsState& state) {
    const auto phase = static_cast<std::int32_t>(state.line_phase);
    const auto line = [&](render::Point from, render::Point to, const render::LinePattern& pattern) {
        render::movement_line(surface.pixels(), from, to, pattern, phase, nullptr);  // not clipped to the map either
    };
    const auto star_end = [&view](std::size_t star) {
        return star_anchor(view, star, kMapDivisorX + 1, kMapDivisorY + 1);
    };
    const auto icon_end = [&](std::size_t icon) {
        const render::Point at = fleets_icon_at(view, art, icon);
        return render::Point{at.x + 4, at.y + 4};
    };
    for (std::size_t s = 0; s < view.star_facts.size(); ++s) {
        if (const std::int32_t goal = view.star_facts[s].relocate_to; goal >= 0) {
            line(star_end(s), star_end(static_cast<std::size_t>(goal)), kRelocationLine);
        }
    }
    if (state.plan && state.hover_star >= 0 && state.icon >= 0) {
        const auto star = static_cast<std::size_t>(state.hover_star);
        line(icon_end(static_cast<std::size_t>(state.icon)), star_end(star),
             state.plan->ok && !view.stars[star].black_hole ? access_line(surface, true, kGreenLine)
                                                            : access_line(surface, false, kRedLine));
    }
    fleets_draw_courses(surface, art, view, kFleetsMapLayout, state.line_phase);
}

}  // namespace

// The hit point bar under a damaged combat ship.
void draw_damage_bar(Surface& surface, const sim::FleetsShip& ship, render::Point at, std::int32_t width) {
    if (ship.kind != 0 || ship.max_hits <= 0 || ship.hits == ship.max_hits) {
        return;
    }
    const std::int32_t span = width - 2;
    const std::int32_t x = at.x;
    const std::int32_t top = at.y;
    const std::int32_t bottom = top + 4;
    std::int32_t green = std::max(2, span * ship.hits / ship.max_hits);
    std::int32_t red = span - green;
    if (red == 1) {
        green = span - 2;
        red = 2;
    }
    auto& fb = surface.pixels();
    const auto box = [&](std::int32_t left, std::int32_t right, std::uint8_t light, std::uint8_t fill,
                         std::uint8_t dark) {
        fb.fill_rect({left, top, right - left + 1, 1}, light);
        fb.fill_rect({left, top, 1, bottom - top + 1}, light);
        fb.fill_rect({right, top + 1, 1, bottom - top}, dark);
        fb.fill_rect({left + 1, bottom, right - left, 1}, dark);
        if (right - left > 1) {
            fb.fill_rect({left + 1, top + 1, right - left - 1, bottom - top - 1}, fill);
        }
    };
    box(x, x + green, 0x70, 0x71, 0x72);
    if (red > 1) {
        box(x + green + 1, x + green + 1 + red, 0x4B, 0x4D, 0x4E);
        draw_lost_bar(surface, {x + green + 1, top, x + green + 1 + red, bottom});
    }
}

// True when the shown fleet is the viewer's.
bool fleets_shows_own(const sim::FleetsView& view, const FleetsState& state) {
    return state.icon >= 0 && view.icons[static_cast<std::size_t>(state.icon)].owner == view.viewer;
}

// Places of the grid cells and of a star's mouse field.
render::Point fleets_cell_at(std::int32_t cell) {
    return FleetsLayout{}.cell_at(cell);
}

render::Rect small_map_star_field(const FleetsMapLayout& map, std::int32_t map_scale, std::int32_t x, std::int32_t y) {
    const std::int32_t scale = std::max(map_scale, 1);
    return {map.box.x + (x * 1000 / scale) * 10 / (map.divisor_x + 1) - 6,
            map.box.y + (y * 1000 / scale) * 10 / (map.divisor_y + 1) - 6, 12, 13};
}

std::int32_t star_field_at(std::span<const render::Rect> fields, render::Point at, bool first_counts) {
    std::int32_t best = -1;
    std::int32_t best_distance = 0;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const render::Rect& f = fields[i];
        if (!f.contains(at)) {
            continue;
        }
        if (first_counts) {
            return static_cast<std::int32_t>(i);
        }
        const std::int32_t dx = f.x + f.w / 2 - at.x;
        const std::int32_t dy = f.y + f.h / 2 - at.y;
        if (const std::int32_t distance = dx * dx + dy * dy; best < 0 || distance < best_distance) {
            best = static_cast<std::int32_t>(i);
            best_distance = distance;
        }
    }
    return best;
}

render::Rect fleets_star_field(const sim::FleetsView& view, std::size_t index) {
    return small_map_star_field(kFleetsMapLayout, view.map_scale, view.stars[index].x, view.stars[index].y);
}

// Indices of the shown fleet's ships that pass the filters.
std::vector<std::size_t> fleets_listed(const sim::FleetsView& view, const FleetsState& state) {
    std::vector<std::size_t> out;
    if (state.icon >= 0) {
        const auto& ships = view.ships[static_cast<std::size_t>(state.icon)];
        for (std::size_t k = 0; k < ships.size(); ++k) {
            if (ships[k].kind == 0 ? state.combat : state.support) {
                out.push_back(k);
            }
        }
    }
    return out;
}

// Opens on the first own fleet with nothing marked.
FleetsState fleets_initial_state(const sim::FleetsView& view) {
    FleetsState s;
    s.icon = view.first_own_icon();
    s.selected.assign(ships_in(view, s), false);
    return s;
}

// Places of a star and of a fleet icon on the small map.
render::Point fleets_star_at(const sim::FleetsView& view, std::size_t index) {
    return star_anchor(view, index, kMapDivisorX, kMapDivisorY);
}

render::Point fleets_icon_at(const sim::FleetsView& view, const FleetsArt& art, std::size_t icon,
                             const FleetsMapLayout& layout) {
    const sim::FleetSight& f = view.icons[icon];
    const auto& sprite = art.small_icons[std::min<std::size_t>(f.picture, kFleetsSmallPictures - 1)][0];
    const std::int32_t w = sprite ? sprite->size.w : 0;
    const std::int32_t h = sprite ? sprite->size.h : 0;
    if (f.spot == sim::FleetSpot::in_transit) {
        // Between two stars: the ship's own position on the map (value * 10 / scale, then * 1000 / divisor).
        const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
        return {layout.box.x + (f.x * 10 / scale) * 1000 / layout.divisor_x - w / 2,
                layout.box.y + (f.y * 10 / scale) * 1000 / layout.divisor_y - h / 2};
    }
    // The star's anchor: its position on the map minus 3 (the scale of the stars' mouse fields).
    const sim::PlanetsMapStar& star = view.stars[f.star];
    const std::int32_t star_scale = std::max<std::int32_t>(view.map_scale, 1);
    const render::Point base{layout.box.x + (star.x * 1000 / star_scale) * 10 / (layout.divisor_x + 1),
                             layout.box.y + (star.y * 1000 / star_scale) * 10 / (layout.divisor_y + 1)};
    const std::int32_t ax = base.x - 3;
    const std::int32_t ay = base.y - 3;
    switch (f.spot) {
        case sim::FleetSpot::star_primary:
            return {ax + 4, ay - 3 - h / 2};
        case sim::FleetSpot::star_ordered:
            return {ax - w / 2, ay - 3 - h / 2};
        case sim::FleetSpot::star_second:
            return {ax - w, ay - 5};
        default:
            return {ax - w, ay - 5 + h};
    }
}

render::Rect fleets_icon_field(const sim::FleetsView& view, const FleetsArt& art, std::size_t icon,
                               const FleetsMapLayout& layout) {
    const auto& sprite = art.small_icons[std::min<std::size_t>(view.icons[icon].picture, kFleetsSmallPictures - 1)][0];
    if (!sprite) {
        return {};
    }
    const render::Point at = fleets_icon_at(view, art, icon, layout);
    return {at.x, at.y, sprite->size.w + 1, sprite->size.h + 1};
}

// The course lines of fleets on their way.
void fleets_draw_courses(Surface& surface, const FleetsArt& art, const sim::FleetsView& view,
                         const FleetsMapLayout& layout, std::uint32_t phase) {
    // Not clipped to the map: the line of an icon that stands over its edge starts there (captured).
    for (std::size_t i = 0; i < view.icons.size(); ++i) {
        const sim::FleetSight& f = view.icons[i];
        const bool own = f.owner == view.viewer;
        const std::uint16_t goal = own ? f.route_to : f.line_to;
        if (goal >= view.stars.size()) {
            continue;
        }
        const render::Point from = fleets_icon_at(view, art, i, layout);
        const render::Point to = star_anchor(view, goal, layout.divisor_x + 1, layout.divisor_y + 1, layout.box);
        render::movement_line(surface.pixels(), {from.x + 4, from.y + 4}, to,
                              access_line(surface, own, own ? kGreenLine : kRedLine), static_cast<std::int32_t>(phase),
                              nullptr);
    }
}

// With `access_signs`: the owner's shape at a fleet icon, on the side away from its star (as on the galaxy map).
void fleets_draw_sign(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, std::size_t icon,
                      const FleetsMapLayout& layout) {
    const sim::FleetSight& f = view.icons[icon];
    const auto& sprite = art.small_icons[std::min<std::size_t>(f.picture, kFleetsSmallPictures - 1)][0];
    if (!sprite) {
        return;
    }
    const render::Point at = fleets_icon_at(view, art, icon, layout);
    const std::int32_t middle = at.y + sprite->size.h / 2;
    const bool right = f.spot == sim::FleetSpot::star_primary;
    draw_picture_sign(surface, {right ? at.x + sprite->size.w + kSignBox / 2 - 1 : at.x - kSignBox / 2, middle},
                      f.picture);
}

// The fleet icons, with the shown one blinking.
void fleets_draw_small_icons(Surface& surface, const FleetsArt& art, const sim::FleetsView& view,
                             const FleetsMapLayout& layout, std::int32_t shown, std::uint32_t flash_frame,
                             bool icons_first) {
    if (icons_first) {
        for (std::size_t i = view.icons.size(); i-- > 0;) {
            const auto& pics = art.small_icons[std::min<std::size_t>(view.icons[i].picture, kFleetsSmallPictures - 1)];
            draw_sprite(surface, pics[0], fleets_icon_at(view, art, i, layout));
            fleets_draw_sign(surface, art, view, i, layout);
        }
    }
    if (shown >= 0 && static_cast<std::size_t>(shown) < view.icons.size()) {
        const auto& pics = art.small_icons[std::min<std::size_t>(view.icons[static_cast<std::size_t>(shown)].picture,
                                                                 kFleetsSmallPictures - 1)];
        const std::size_t frame = std::min<std::size_t>(flash_frame, kFleetsSmallFrames - 1);
        const render::Point at = fleets_icon_at(view, art, static_cast<std::size_t>(shown), layout);
        draw_sprite(surface, pics[pics[frame] ? frame : 0], at);
        if (pics[0]) {
            draw_held_mark(surface, {at.x, at.y, pics[0]->size.w, pics[0]->size.h});
        }
    }
}

// One ship's picture centred in its cell; the owner's palette.
void fleets_draw_ship(Surface& surface, const FleetsArt& art, const sim::FleetsShip& ship, render::Point cell) {
    const auto it = art.ships.find(ship_entry(ship));
    if (it != art.ships.end() && it->second) {
        const render::Size sz = it->second->size;
        surface.draw(*it->second,
                     {cell.x + (kFleetsCellSize - sz.w) / 2 + 1, cell.y + (kFleetsCellSize - sz.h) / 2 + 2});
    }
}

void fleets_apply_ship_palette(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, std::int32_t icon) {
    if (icon < 0 || static_cast<std::size_t>(icon) >= view.icons.size() ||
        view.icons[static_cast<std::size_t>(icon)].owner != view.viewer) {
        return;
    }
    const std::uint8_t colour = view.icons[static_cast<std::size_t>(icon)].picture;
    if (colour < art.ship_palettes.size() && art.ship_palettes[colour]) {
        surface.apply(*art.ship_palettes[colour]);
    }
}

bool fleets_show_new_colours(const sim::FleetsView& view) noexcept {
    return std::ranges::any_of(view.stars, [](const auto& s) { return s.marker >= sim::kFirstNewPicture; }) ||
           std::ranges::any_of(view.icons, [](const auto& f) { return f.picture >= sim::kFirstNewPicture; });
}

// Loads the pictures and texts for the fleets in view; the first failure is the error.
Expected<std::shared_ptr<const FleetsArt>, std::string> load_fleets_art(Assets& assets, const sim::FleetsView& view) {
    auto art = std::make_shared<FleetsArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "fleets screen: not loaded: {}", what);
            error = std::format("fleets screen: {}", what);
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    if (auto palette = assets.font_palette(kFontPalette)) {
        art->base_palette = (*palette)->colours;
        art->pointer_images = *palette;
        art->new_colours = fleets_show_new_colours(view);
        if (art->new_colours) {
            add_empire_colours(art->base_palette, kMapEmpires);
        }
    } else {
        fail(palette.error());
    }
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->background = load(kFleetArchive, kEntryBackground);
    art->thumb = load(kFleetArchive, kEntryThumb);
    for (std::size_t frame = 0; frame < 2; ++frame) {
        art->support[frame] = load(kFleetArchive, kEntrySupport, frame);
        art->combat[frame] = load(kFleetArchive, kEntryCombat, frame);
    }
    for (std::size_t k = 0; k < art->pressed.size(); ++k) {
        art->pressed[k] = pressed_picture(assets, kFleetArchive, 2 + k);
    }
    art->relocate_on = load(kFleetArchive, kEntryRelocate, 1);
    art->dim_relocate = load(kFleetArchive, kEntryDimRelocate);
    art->dim_all = load(kFleetArchive, kEntryDimAll);
    art->dim_scrap = load(kFleetArchive, kEntryDimScrap);
    art->dim_leaders = load(kFleetArchive, kEntryDimLeaders);
    art->selected_box = load(kFleetArchive, kEntrySelectedBox);
    art->scanned_box = load(kFleetArchive, kEntryScannedBox);
    for (std::size_t i = 0; i < art->map_stars.size(); ++i) {
        if (has_marker(i, art->new_colours)) {
            auto s = marker_sprite(assets, kFleetArchive, kEntryStars, i, 0, art->base_palette, kMapEmpires);
            s ? static_cast<void>(art->map_stars[i] = *s) : fail(s.error());
        }
    }
    std::array<bool, kFleetsSmallPictures> used{};
    for (const sim::FleetSight& f : view.icons) {
        used[std::min<std::size_t>(f.picture, kFleetsSmallPictures - 1)] = true;
    }
    for (std::size_t p = 0; p < kFleetsSmallPictures; ++p) {
        if (!used[p]) {
            continue;
        }
        for (std::size_t frame = 0; frame < kFleetsSmallFrames; ++frame) {
            auto s = marker_sprite(assets, kFleetArchive, kEntrySmallIcons, p, frame, art->base_palette, kMapEmpires);
            if (s) {
                art->small_icons[p][frame] = *s;
            } else if (frame == 0) {
                fail(s.error());  // the animation may have fewer frames (the monster icons have seven)
            }
        }
    }
    for (const auto& stack : view.ships) {
        for (const sim::FleetsShip& ship : stack) {
            if (ship.details && ship.details->officer >= 0) {
                const std::uint8_t number = ship.details->officer_portrait;
                art->portraits[number] = load(kFleetArchive, std::size_t{kEntryPortrait} + number);
            }
            const std::size_t entry = ship_entry(ship);
            if (!art->ships.contains(entry)) {
                art->ships[entry] = load(kShipArchive, entry);
            }
        }
    }
    for (const sim::FleetSight& icon : view.icons) {  // the owner's colours, also for ships others built
        const std::size_t colour = icon.picture;
        const auto empire = sim::picture_colour(icon.picture);
        if (empire && !art->ship_palettes[colour]) {
            if (auto p = ship_colours(assets, kShipArchive, kShipsPerColour, kShipPaletteEntry, *empire)) {
                art->ship_palettes[colour] = std::move(*p);
            } else {
                fail(p.error());
            }
        }
    }
    if (auto texts = load_fleets_texts(assets)) {
        art->texts = std::move(*texts);
    } else {
        fail(texts.error());
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    OPENMOO2_LOG_TRACE("ui", "fleets screen art: {} fleet icons", view.icons.size());
    return std::shared_ptr<const FleetsArt>{std::move(art)};
}

// The whole screen at this state.
void draw_fleets(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, const FleetsState& state,
                 const FleetsLayout& layout, const render::Framebuffer8* wide_background) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    const bool own = fleets_shows_own(view, state);
    const std::vector<std::size_t> listed = fleets_listed(view, state);
    const std::size_t count = listed.size();
    if (own && state.icon >= 0) {
        const std::uint8_t colour = view.icons[static_cast<std::size_t>(state.icon)].picture;
        if (colour < art.ship_palettes.size() && art.ship_palettes[colour]) {
            surface.apply(*art.ship_palettes[colour]);
        }
    }
    if (wide_background != nullptr) {
        surface.pixels().blit(*wide_background, {0, 0});
    } else {
        draw_sprite(surface, art.background, {0, 0});
    }

    // The small map: the fleet icons (last of the list first), then the stars over them, then the blinking icon of the
    // fleet the grid shows.
    for (std::size_t i = view.icons.size(); i-- > 0;) {
        const auto& pics = art.small_icons[std::min<std::size_t>(view.icons[i].picture, kFleetsSmallPictures - 1)];
        draw_sprite(surface, pics[0], fleets_icon_at(view, art, i));
        fleets_draw_sign(surface, art, view, i, kFleetsMapLayout);
    }
    // What the pointer is on: the star's line and the ship's data.
    if (state.hover_star >= 0) {
        draw_fleets_star_line(surface, art.texts, view, static_cast<std::size_t>(state.hover_star), state.plan,
                              state.original_words);
    }
    if (own && state.hover_ship >= 0 && static_cast<std::size_t>(state.hover_ship) < ships_in(view, state)) {
        const sim::FleetsShip& ship =
            view.ships[static_cast<std::size_t>(state.icon)][static_cast<std::size_t>(state.hover_ship)];
        const auto face = ship.details ? art.portraits.find(ship.details->officer_portrait) : art.portraits.end();
        draw_fleets_ship_panel(surface, art.texts, view, ship,
                               face != art.portraits.end() ? face->second.get() : nullptr, layout.down());
    }
    draw_lines(surface, art, view, state);
    surface.set_clip({kFleetsMapBox.x, kFleetsMapBox.y, kFleetsMapBox.x + kFleetsMapBox.w - 1,
                      kFleetsMapBox.y + kFleetsMapBox.h - 1});
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const render::Point c = fleets_star_at(view, i);
        draw_sprite(surface, art.map_stars[std::min<std::size_t>(view.stars[i].marker, art.map_stars.size() - 1)],
                    {c.x - 2, c.y - 2});
        if (static_cast<std::int32_t>(i) == state.hover_star) {
            for (std::int32_t d = -5; d <= 6; ++d) {  // 11 columns, 12 rows
                const std::int32_t dx = std::min(d, 5);
                for (const render::Point p : {render::Point{c.x + dx, c.y - 5}, render::Point{c.x + dx, c.y + 6},
                                              render::Point{c.x - 5, c.y + d}, render::Point{c.x + 5, c.y + d}}) {
                    if (kFleetsMapBox.contains(p)) {
                        surface.pixels().put(p, kScannedStarColour);
                    }
                }
            }
        }
    }
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        draw_star_sign(surface, fleets_star_at(view, i), view.stars[i].marker);
    }
    surface.clear_clip();
    if (state.hover_icon >= 0) {
        draw_fleets_icon_line(surface, art.texts, view, static_cast<std::size_t>(state.hover_icon));
    }
    if (state.icon >= 0) {
        const auto& pics = art.small_icons[std::min<std::size_t>(
            view.icons[static_cast<std::size_t>(state.icon)].picture, kFleetsSmallPictures - 1)];
        const std::size_t frame = std::min<std::size_t>(state.flash_frame, kFleetsSmallFrames - 1);
        const render::Point at = fleets_icon_at(view, art, static_cast<std::size_t>(state.icon));
        draw_sprite(surface, pics[pics[frame] ? frame : 0], at);
        if (pics[0]) {
            draw_held_mark(surface, {at.x, at.y, pics[0]->size.w, pics[0]->size.h});
        }
    }

    // The grid of the shown fleet's ships.
    if (count > 0) {
        ScrollBar bar = state.bar;
        bar.visible = layout.grid_rows();
        bar.track = layout.track();
        bar.follow(layout.rows_of(count), state.first_row);
        draw_thumb(surface, art, bar, layout);
    }
    const auto first = static_cast<std::size_t>(state.first_row * layout.columns);
    for (std::size_t at = first; at < count && at < first + static_cast<std::size_t>(layout.ships()); ++at) {
        const std::size_t k = listed[at];
        const render::Point o = layout.cell_at(static_cast<std::int32_t>(at - first));
        const sim::FleetsShip& ship = view.ships[static_cast<std::size_t>(state.icon)][k];
        if (static_cast<std::int32_t>(k) == state.hover_ship) {
            draw_sprite(surface, art.scanned_box, {o.x - 3, o.y - 1});
        }
        if (k < state.selected.size() && state.selected[k]) {
            draw_sprite(surface, art.selected_box, {o.x - 2, o.y + 1});
        }
        fleets_draw_ship(surface, art, ship, o);
        draw_damage_bar(surface, ship, {o.x + 1, o.y + kFleetsCellSize - 5}, 54);
    }

    // The buttons that are dimmed: ALL without ships to take, SCRAP without a selected ship, LEADERS without officers,
    // and what a relocation mode switches off.
    // All stand in the two rows of buttons at the bottom.
    const auto moved = [&layout](render::Point at, std::int32_t dx) {
        return render::Point{at.x + dx, at.y + layout.down()};
    };
    const bool any_selected = std::ranges::find(state.selected, true) != state.selected.end();
    if (state.mode == FleetsMode::relocate) {
        draw_sprite(surface, art.relocate_on, moved(kFleetsRelocateAt, layout.middle()));
    } else if (state.mode == FleetsMode::relocate_all) {
        draw_sprite(surface, art.dim_relocate, moved(kFleetsRelocateAt, layout.middle()));
    }
    if (!(own && count > 0 && any_selected && state.mode != FleetsMode::relocate)) {
        draw_sprite(surface, art.dim_scrap, moved(kFleetsScrapAt, layout.extra()));
    }
    if (!(own && count > 0 && state.mode == FleetsMode::orders)) {
        draw_sprite(surface, art.dim_all, moved(kFleetsAllAt, 0));
    }
    if (!view.officers) {
        draw_sprite(surface, art.dim_leaders, moved(kFleetsLeadersAt, 0));
    }
    if (view.own_ships > 0) {
        draw_sprite(surface, art.support[state.support ? 1 : 0], moved(kFleetsSupportAt, layout.middle()));
        draw_sprite(surface, art.combat[state.combat ? 1 : 0], moved(kFleetsCombatAt, layout.middle()));
    }
}

}  // namespace openmoo2::ui
