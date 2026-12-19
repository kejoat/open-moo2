// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/fleets_screen.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::ui {
namespace {

constexpr std::string_view kFleetArchive = "FLEET.LBX";
constexpr std::string_view kShipArchive = "SHIPS.LBX";
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntryThumb = 1;
constexpr std::size_t kEntrySupport = 9;
constexpr std::size_t kEntryCombat = 10;
constexpr std::size_t kEntryDimAll = 13;
constexpr std::size_t kEntryDimScrap = 15;
constexpr std::size_t kEntryDimLeaders = 16;
constexpr std::size_t kEntrySelectedBox = 17;
constexpr std::size_t kEntryScannedBox = 18;
constexpr std::size_t kEntrySmallIcons = 19;  // 19 + picture
constexpr std::size_t kEntryStars = 34;       // 34 + marker class
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kShipPaletteEntry = 49;  // inside a colour block: the picture that carries its palette part
constexpr std::size_t kFontPalette = 0;
constexpr std::int32_t kFleetsTrack = 234;           // the scroll track's length
constexpr std::int32_t kMapDivisorX = 506000 / 305;  // the original's scale of the small map: 506000 / width
constexpr std::int32_t kMapDivisorY = 400000 / 182;

void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// The ship's SHIPS.LBX entry: the owner's colour block, then the picture number; every other owner uses block 8.
std::size_t ship_entry(const sim::FleetsShip& s) {
    return static_cast<std::size_t>(s.colour) * kShipsPerColour + s.picture;
}

// The star's position on the small map before the marker offset: x0 + (x * 1000 / S) * 10 / divisor.
render::Point star_anchor(const sim::FleetsView& view, std::size_t index, std::int32_t divisor_x,
                          std::int32_t divisor_y) {
    const sim::PlanetsMapStar& star = view.stars[index];
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    return {kFleetsMapBox.x + (star.x * 1000 / scale) * 10 / divisor_x,
            kFleetsMapBox.y + (star.y * 1000 / scale) * 10 / divisor_y};
}

render::Point cell_origin(std::int32_t cell) {
    return {kFleetsCellLeft + (cell % kFleetsGridColumns) * kFleetsCellStepX,
            kFleetsCellTop + (cell / kFleetsGridColumns) * kFleetsCellStepY};
}

// The thumb of the scroll bar: twelve vertical lines (x 606..617) whose colour steps 166, 165, 165, 164 ... down to
// 160, over the track picture's frame (docs/re/fleets-screen.md "Scroll bar").
void draw_thumb(Surface& surface, const FleetsArt& art, std::int32_t rows, std::int32_t first_row) {
    const std::int32_t h =
        rows <= kFleetsGridRows ? kFleetsTrack : (kFleetsGridRows - 1 + kFleetsTrack * kFleetsGridRows) / rows;
    // The top of the thumb below the track's top; scrolled by the first row's share of the free track (hypothesis).
    const std::int32_t offset = rows > kFleetsGridRows ? first_row * (kFleetsTrack - h) / (rows - kFleetsGridRows) : 0;
    const std::int32_t top = kFleetsThumbAt.y + offset;
    surface.set_clip({606, kFleetsThumbAt.y, 618, kFleetsThumbAt.y + kFleetsTrack});
    std::int32_t colour = 166;
    for (std::int32_t k = 0; k < 12; ++k) {
        for (std::int32_t y = top + 1; y <= top + h; ++y) {
            if (y <= kFleetsThumbAt.y + kFleetsTrack) {
                surface.pixels().put({606 + k, y}, static_cast<std::uint8_t>(colour));
            }
        }
        if (k % 2 == 0) {
            --colour;
        }
    }
    surface.clear_clip();
    draw_sprite(surface, art.thumb, kFleetsThumbAt);
}

std::size_t ships_in(const sim::FleetsView& view, const FleetsState& state) {
    return state.icon >= 0 ? view.ships[static_cast<std::size_t>(state.icon)].size() : 0;
}

bool shows_own_fleet(const sim::FleetsView& view, const FleetsState& state) {
    return state.icon >= 0 && view.icons[static_cast<std::size_t>(state.icon)].owner == view.viewer;
}

}  // namespace

FleetsState fleets_initial_state(const sim::FleetsView& view) {
    FleetsState s;
    s.icon = view.first_own_icon();
    s.selected.assign(ships_in(view, s), false);
    return s;
}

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
    // The star's anchor: its position on the map minus 3 (the original's 6 x 6 star field).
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

void fleets_draw_small_icons(Surface& surface, const FleetsArt& art, const sim::FleetsView& view,
                             const FleetsMapLayout& layout, std::int32_t shown, std::uint32_t flash_frame,
                             bool icons_first) {
    if (icons_first) {
        for (std::size_t i = view.icons.size(); i-- > 0;) {
            const auto& pics = art.small_icons[std::min<std::size_t>(view.icons[i].picture, kFleetsSmallPictures - 1)];
            draw_sprite(surface, pics[0], fleets_icon_at(view, art, i, layout));
        }
    }
    if (shown >= 0 && static_cast<std::size_t>(shown) < view.icons.size()) {
        const auto& pics = art.small_icons[std::min<std::size_t>(view.icons[static_cast<std::size_t>(shown)].picture,
                                                                 kFleetsSmallPictures - 1)];
        const std::size_t frame = std::min<std::size_t>(flash_frame, kFleetsSmallFrames - 1);
        draw_sprite(surface, pics[pics[frame] ? frame : 0],
                    fleets_icon_at(view, art, static_cast<std::size_t>(shown), layout));
    }
}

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

Expected<std::shared_ptr<const FleetsArt>, std::string> load_fleets_art(Assets& assets, const sim::FleetsView& view) {
    auto art = std::make_shared<FleetsArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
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
    art->support = load(kFleetArchive, kEntrySupport, 1);
    art->combat = load(kFleetArchive, kEntryCombat, 1);
    art->dim_all = load(kFleetArchive, kEntryDimAll);
    art->dim_scrap = load(kFleetArchive, kEntryDimScrap);
    art->dim_leaders = load(kFleetArchive, kEntryDimLeaders);
    art->selected_box = load(kFleetArchive, kEntrySelectedBox);
    art->scanned_box = load(kFleetArchive, kEntryScannedBox);
    for (std::size_t i = 0; i < art->map_stars.size(); ++i) {
        art->map_stars[i] = load(kFleetArchive, kEntryStars + i);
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
            auto s = assets.sprite(kFleetArchive, kEntrySmallIcons + p, frame);
            if (s) {
                art->small_icons[p][frame] = *s;
            } else if (frame == 0) {
                fail(s.error());  // the animation may have fewer frames (the monster icons have seven)
            }
        }
    }
    for (const auto& stack : view.ships) {
        for (const sim::FleetsShip& ship : stack) {
            const std::size_t entry = ship_entry(ship);
            if (!art->ships.contains(entry)) {
                art->ships[entry] = load(kShipArchive, entry);
            }
            if (ship.colour < art->ship_palettes.size() && !art->ship_palettes[ship.colour]) {
                if (auto p = assets.picture(kShipArchive, ship.colour * kShipsPerColour + kShipPaletteEntry)) {
                    art->ship_palettes[ship.colour] = (*p)->palette;
                } else {
                    fail(p.error());
                }
            }
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const FleetsArt>{std::move(art)};
}

void draw_fleets(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, const FleetsState& state) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    const bool own = shows_own_fleet(view, state);
    const std::size_t count = ships_in(view, state);
    if (own && state.icon >= 0) {
        const std::uint8_t colour = view.icons[static_cast<std::size_t>(state.icon)].picture;
        if (colour < art.ship_palettes.size() && art.ship_palettes[colour]) {
            surface.apply(*art.ship_palettes[colour]);
        }
    }
    draw_sprite(surface, art.background, {0, 0});

    // The small map: the fleet icons (last of the list first), then the stars over them, then the blinking icon of the
    // fleet the grid shows.
    for (std::size_t i = view.icons.size(); i-- > 0;) {
        const auto& pics = art.small_icons[std::min<std::size_t>(view.icons[i].picture, kFleetsSmallPictures - 1)];
        draw_sprite(surface, pics[0], fleets_icon_at(view, art, i));
    }
    surface.set_clip({kFleetsMapBox.x, kFleetsMapBox.y, kFleetsMapBox.x + kFleetsMapBox.w - 1,
                      kFleetsMapBox.y + kFleetsMapBox.h - 1});
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const render::Point c = fleets_star_at(view, i);
        draw_sprite(surface, art.map_stars[std::min<std::size_t>(view.stars[i].marker, art.map_stars.size() - 1)],
                    {c.x - 2, c.y - 2});
    }
    surface.clear_clip();
    if (state.icon >= 0) {
        const auto& pics = art.small_icons[std::min<std::size_t>(
            view.icons[static_cast<std::size_t>(state.icon)].picture, kFleetsSmallPictures - 1)];
        const std::size_t frame = std::min<std::size_t>(state.flash_frame, kFleetsSmallFrames - 1);
        draw_sprite(surface, pics[pics[frame] ? frame : 0],
                    fleets_icon_at(view, art, static_cast<std::size_t>(state.icon)));
    }

    // The grid of the shown fleet's ships.
    const std::int32_t rows = static_cast<std::int32_t>((count + kFleetsGridColumns - 1) / kFleetsGridColumns);
    if (count > 0) {
        draw_thumb(surface, art, rows, state.first_row);
    }
    if (state.icon >= 0) {
        const auto& ships = view.ships[static_cast<std::size_t>(state.icon)];
        const std::size_t first = static_cast<std::size_t>(state.first_row * kFleetsGridColumns);
        for (std::size_t k = first; k < ships.size() && k < first + kFleetsGridColumns * kFleetsGridRows; ++k) {
            const std::int32_t cell = static_cast<std::int32_t>(k - first);
            const render::Point o = cell_origin(cell);
            if (static_cast<std::int32_t>(k) == state.hover_ship) {
                draw_sprite(surface, art.scanned_box, {o.x - 3, o.y - 1});
            }
            if (k < state.selected.size() && state.selected[k]) {
                draw_sprite(surface, art.selected_box, {o.x - 2, o.y + 1});
            }
            const auto it = art.ships.find(ship_entry(ships[k]));
            if (it != art.ships.end() && it->second) {
                const render::Size sz = it->second->size;
                surface.draw(*it->second,
                             {o.x + (kFleetsCellSize - sz.w) / 2 + 1, o.y + (kFleetsCellSize - sz.h) / 2 + 2});
            }
        }
    }

    // The buttons that are dimmed: ALL without ships to take, SCRAP without a selected ship, LEADERS without officers.
    const bool any_selected = std::any_of(state.selected.begin(), state.selected.end(), [](bool b) { return b; });
    if (!(own && count > 0 && any_selected)) {
        draw_sprite(surface, art.dim_scrap, kFleetsScrapAt);
    }
    if (!(own && count > 0)) {
        draw_sprite(surface, art.dim_all, kFleetsAllAt);
    }
    if (!view.officers) {
        draw_sprite(surface, art.dim_leaders, kFleetsLeadersAt);
    }
    if (view.own_ships > 0) {
        draw_sprite(surface, art.support, kFleetsSupportAt);
        draw_sprite(surface, art.combat, kFleetsCombatAt);
    }
}

FleetsScreen::FleetsScreen(sim::FleetsView view, std::shared_ptr<const FleetsArt> art)
    : view_(std::move(view)), art_(std::move(art)), state_(fleets_initial_state(view_)) {}

ScreenHelp FleetsScreen::help() const {
    const auto first = static_cast<std::size_t>(state_.first_row * kFleetsGridColumns);
    return help::fleets(ships_in(view_, state_) - std::min(first, ships_in(view_, state_)));
}

Transition FleetsScreen::tick() {
    state_.flash_frame = (state_.flash_frame + 1) % kFleetsSmallFrames;
    return Transition::stay();
}

Transition FleetsScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_wheel) {
        const auto ships = static_cast<std::int32_t>(ships_in(view_, state_));
        const std::int32_t rows = (ships + kFleetsGridColumns - 1) / kFleetsGridColumns;
        state_.first_row = std::clamp(state_.first_row - event.wheel, 0, std::max(rows - kFleetsGridRows, 0));
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape || event.key == Key::enter) {
            return Transition::pop();
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        // The scanned ship stays until the pointer is over another ship of the grid (the original keeps it).
        if (shows_own_fleet(view_, state_)) {
            const std::size_t count = ships_in(view_, state_);
            for (std::int32_t cell = 0; cell < kFleetsGridColumns * kFleetsGridRows; ++cell) {
                const render::Point o = cell_origin(cell);
                const std::size_t k = static_cast<std::size_t>(state_.first_row * kFleetsGridColumns + cell);
                if (k < count && event.pos.x >= o.x && event.pos.x < o.x + kFleetsCellSize + 1 && event.pos.y >= o.y &&
                    event.pos.y < o.y + kFleetsCellSize + 1) {
                    state_.hover_ship = static_cast<std::int32_t>(k);
                    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left &&
                        k < state_.selected.size()) {
                        state_.selected[k] = !state_.selected[k];
                    }
                }
            }
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const render::Rect ret{kFleetsReturnAt.x, kFleetsReturnAt.y, 73, 27};
        if (ret.contains(event.pos)) {
            return Transition::pop();
        }
        // ALL selects every ship of the shown fleet (lit only for the viewer's own).
        const render::Rect all{kFleetsAllAt.x, kFleetsAllAt.y, 74, 28};
        if (all.contains(event.pos) && shows_own_fleet(view_, state_)) {
            state_.selected.assign(ships_in(view_, state_), true);
        }
    }
    return Transition::stay();
}

void FleetsScreen::draw(Surface& surface) {
    draw_fleets(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
