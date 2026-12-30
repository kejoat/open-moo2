// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony screen: loading and placing its pictures, drawing the landscape, panel and readouts, and its input.
#include "openmoo2/ui/colony_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <format>
#include <map>
#include <mutex>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/pop_icons.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kColonyArchive = "COLONY.LBX";
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kPlanets = "PLANETS.LBX";
constexpr std::string_view kPanels = "COLPUPS.LBX";
constexpr std::string_view kRoads = "COLROADS.LBX";
constexpr std::string_view kPlants = "COLVEGGI.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
// Archive entries of the screen's pictures.
constexpr std::size_t kColonyPalette = 1;  // FONTS.LBX palette 1 (the galaxy map uses 0)
constexpr std::size_t kStarsEntry = 49;
constexpr std::size_t kFrameEntry = 5;
constexpr std::size_t kFrameUnemployedEntry = 6;
constexpr std::size_t kChangeEntry = 1;
constexpr std::size_t kReturnEntry = 4;
constexpr std::size_t kLeadersEntry = 0x15;
// COLONY2.LBX: unit icons 0..3 = food, industry, research, BC; tens icons 4..7; the dim "shipped in" pictures 8..11
// (units) and 12..15 (tens) in the same order.
constexpr std::size_t kFirstUnitIcon = 0;
constexpr std::size_t kFirstImportIcon = 8;
constexpr std::size_t kTenIconStep = 4;
constexpr std::int32_t kShortageCanvas = 30;
constexpr std::uint8_t kShortageOutline = 0xED;
constexpr std::size_t kGovernmentEntry = 19;
constexpr std::size_t kSatelliteEntry = 9;
constexpr std::size_t kSceneryCount = 3;
// Rows of the population icons (the first at y 62) and the step of the production icons.
constexpr std::int32_t kPopRowY = 62;
constexpr std::int32_t kPopRowPitch = 30;
constexpr std::int32_t kProductionPitch = 20;
constexpr std::size_t kLeadersHotKey = 0x158;  // E string
constexpr std::uint8_t kCapitalBuildingId = 9;

// Picture of a cell: BLDG<n>.LBX with ten buildings per archive, 36 per-cell sprites per building (cells in a snake
// order: odd columns run backwards).
std::pair<std::string, std::size_t> building_entry(std::uint8_t id, int a, int b) {
    const std::size_t idv = static_cast<std::size_t>(id) - 1;
    const std::size_t frame = static_cast<std::size_t>(b) * 6 + static_cast<std::size_t>(b % 2 == 0 ? a : 5 - a);
    return {std::format("BLDG{}.LBX", idv / 10), frame + (idv % 10) * 36};
}

// Icons of a row are placed from the row's first x with `pitch`; a row of `count` icons that needs more than `width`
// pixels is squeezed to width / count (production rows: the original's step 301 - 128 - 20 / 3 = 167 pixels over the
// count; verified for 9 icons = pitch 18, 8 icons keep 20). Population rows: the same function with start 310, limit
// 510 and pitch 30, so 190 pixels over the count (verified for 8 icons = pitch 23).
std::int32_t squeezed_pitch(std::int32_t pitch, std::int32_t width, std::int32_t count) {
    return std::min(pitch, std::max(1, width / std::max(1, count)));
}

// Step of the colonists of a job row that holds `in_row` of them.
std::int32_t pop_pitch(const ColonyPlaces& places, std::size_t in_row) {
    return squeezed_pitch(kPopRowPitch, kPopRowWidth + places.colonists, static_cast<std::int32_t>(in_row));
}

// The field of a part of the panel that moves by `left` and is `growth` wider.
render::Rect moved(const render::Rect& field, std::int32_t left, std::int32_t growth = 0) {
    return {field.x + left, field.y, field.w + growth, field.h};
}

// The colonists at work in one job, in drawing order.
std::vector<std::uint8_t> population_row(const sim::ColonyView& view, std::uint8_t job) {
    std::vector<std::uint8_t> row;
    for (const std::size_t k : colonist_order(view.pops)) {
        if (view.pops[k].job == job && view.pops[k].employed) {
            row.push_back(static_cast<std::uint8_t>(k));
        }
    }
    return row;
}

}  // namespace

// COLONY.LBX picture of a satellite building's id (the order of those pictures), or none.
std::optional<std::size_t> colony_satellite_picture(std::uint8_t building) noexcept {
    switch (building) {
        case 41:
            return 0;
        case 8:
            return 1;
        case 40:
            return 2;
        case 14:
            return 3;
        case 3:
            return 7;
        default:
            return std::nullopt;
    }
}

// The icons of one production row: what is made, what is used up, what is shipped in or missing.
ProductionIcons production_icons(const sim::ColonyView& view, std::size_t kind) {
    const sim::ProductionRow& row = view.production[kind];
    const int gross = static_cast<std::int16_t>(row.total);
    const int net = row.net;
    const int upkeep_industry = view.production[1].spent;
    const bool industry = kind == 1;
    // The original tests the low byte of the net value (signed): negative = a left-over part is recorded. A surplus of
    // 129 to 256 then shows twice; with view.whole_net the whole value counts.
    const bool low_negative =
        view.whole_net ? net < 0 : static_cast<std::int8_t>(static_cast<std::uint8_t>(net & 0xFF)) < 0;
    int spent = 0;
    if (!low_negative && (upkeep_industry == 0 || !industry)) {
        spent = gross;  // nothing to split: the whole output as spent icons
    } else if (!industry) {
        spent = gross - std::abs(net);
    } else {
        spent = std::max(0, gross - upkeep_industry);
    }
    // Pollution (industry row, shown with the "shipped in" picture of industry) or the industry used up by the upkeep
    // of the food groups (food row, industry icons).
    int other = 0;
    if (industry) {
        other = view.pollution;
    } else if (kind == 0) {
        other = std::abs(static_cast<int>(view.production[1].net));
    }
    const int left = industry ? 0 : std::abs(net);
    // What the shipped-in food does not cover of the upkeep.
    const int short_by =
        std::max(0, static_cast<int>(static_cast<std::int16_t>(row.spent - static_cast<std::int16_t>(net + gross))));

    ProductionIcons out;
    const auto k8 = static_cast<std::uint8_t>(kind);
    const auto add = [&](IconStyle style, std::uint8_t pic_kind, int tens, int units) {
        out.slots.insert(out.slots.end(), static_cast<std::size_t>(std::max(0, tens)), IconSlot{style, pic_kind, true});
        out.slots.insert(out.slots.end(), static_cast<std::size_t>(std::max(0, units)),
                         IconSlot{style, pic_kind, false});
    };
    add(IconStyle::produced, k8, spent / 10, spent % 10);
    const bool has_other = other / 10 != 0 || other % 10 != 0;
    if (has_other && industry) {
        add(IconStyle::imported, 1, other / 10, other % 10);
    } else if (has_other && kind == 0) {
        add(IconStyle::produced, 1, other / 10, other % 10);
    }
    if (has_other && (industry || kind == 0)) {
        out.slots.push_back({});
    }
    out.slots.push_back({});
    if (net > 0 && !industry) {
        add(IconStyle::imported, k8, left / 10, left % 10);
        add(IconStyle::shortage, k8, short_by / 10, short_by % 10);
    } else {
        add(IconStyle::produced, k8, left / 10, left % 10);
    }
    // The count the original squeezes for: the same tens and units, plus one per gap it counts (a non-zero net value
    // outside industry, and any pollution / industry icons), but not the gap it always draws.
    out.squeeze_count = (spent / 10 + spent % 10) + (other / 10 + other % 10) + (left / 10 + left % 10) +
                        (short_by / 10 + short_by % 10) + (net != 0 && !industry ? 1 : 0) +
                        (other / 10 != 0 || other % 10 != 0 ? 1 : 0);
    return out;
}

// The pictures of the buildings of the grid, one per occupied cell.
Expected<BuildingSprites, std::string> load_building_sprites(Assets& assets, const ColonyLayout& layout) {
    BuildingSprites out;
    for (int a = 0; a < kGridSide; ++a) {
        for (int b = 0; b < kGridSide; ++b) {
            const std::uint8_t id = layout.cell[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
            if (id == 0 || id > sim::kBuildingFlagCount) {
                continue;
            }
            const auto [archive, entry] = building_entry(id, a, b);
            auto sprite = assets.sprite(archive, entry);
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            out[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)] = std::move(*sprite);
        }
    }
    return out;
}

// The two cells beside the original's 640 columns that a wider canvas shows.
Expected<std::array<ColonyScreenArt::EdgePart, 2>, std::string> load_edge_buildings(Assets& assets,
                                                                                    const ColonyLayout& layout) {
    std::array<ColonyScreenArt::EdgePart, 2> out;
    for (std::size_t k = 0; k < out.size(); ++k) {
        const EdgeCell cell = colony_edge_cells()[k];
        const std::uint8_t id = layout.cell[cell.a][cell.b];
        if (id == 0 || id > sim::kBuildingFlagCount) {
            continue;
        }
        const auto [archive, entry] = building_entry(id, cell.from_a, cell.from_b);
        auto sprite = assets.sprite(archive, entry);
        if (!sprite) {
            return Unexpected<std::string>{sprite.error()};
        }
        out[k] = {{std::move(*sprite), {cell.x, cell.y}}, k == 1};
    }
    return out;
}

// Loads everything the screen draws for one colony; the first missing picture is the error.
Expected<std::shared_ptr<const ColonyScreenArt>, std::string> load_colony_screen_art(Assets& assets,
                                                                                     const sim::ColonyView& view,
                                                                                     const sim::ColonyPanelView* panel,
                                                                                     const ColonyLayout* layout) {
    auto art = std::make_shared<ColonyScreenArt>();
    // Read from the field tables of the five language programs (2026-12-27, #1560).
    const auto language = static_cast<formats::Language>(assets.language());
    art->auto_build_key = language == formats::Language::spanish || language == formats::Language::italian ? 'u' : 'a';
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "colony screen: not loaded: {}", what);
            error = std::format("colony screen: {}", what);
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    // A picture's palette part.
    const auto palette_part = [&](std::string_view archive, std::size_t entry) -> std::optional<formats::PalettePart> {
        auto p = assets.picture(archive, entry);
        if (!p) {
            fail(p.error());
            return std::nullopt;
        }
        return (*p)->palette;
    };
    auto palette = assets.font_palette(kColonyPalette);
    if (!palette) {
        OPENMOO2_LOG_WARN("ui", "colony screen: palette {} missing: {}", kColonyPalette, palette.error());
        return Unexpected<std::string>{std::format("colony screen: {}", palette.error())};
    }
    art->base_palette = (*palette)->colours;
    if (panel != nullptr &&
        std::ranges::any_of(panel->planets, [](const auto& p) { return is_new_colour(p.owner_colour); })) {
        add_empire_colours(art->base_palette, kColonyEmpires);
    }
    art->pointer_images = *palette;
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->stars_palette = palette_part(kColony2, kStarsEntry);
    art->stars = load(kColony2, kStarsEntry);
    // The landscape of the planet's type and scenery, and the panel frame.
    const std::size_t backdrop = static_cast<std::size_t>(view.planet_type) * kSceneryCount + view.scenery;
    art->backdrop_palette = palette_part(kPlanets, backdrop);
    art->backdrop = load(kPlanets, backdrop);
    const bool unemployed = std::ranges::any_of(view.pops, [](const sim::PopSight& p) { return !p.employed; });
    const std::size_t frame = unemployed ? kFrameUnemployedEntry : kFrameEntry;
    art->frame_palette = palette_part(kPanels, frame);
    art->frame = load(kPanels, frame);

    std::map<std::size_t, std::shared_ptr<const render::Sprite>> plant_sprites;
    const auto plant_sprite = [&](std::size_t entry) {
        auto [it, added] = plant_sprites.try_emplace(entry);
        if (added) {
            it->second = load(kPlants, entry);
        }
        return it->second;
    };
    if (layout != nullptr) {
        art->layout = *layout;
    } else {
        art->layout = build_colony_layout(view, [&](std::size_t entry) -> std::pair<int, int> {
            const auto sprite = plant_sprite(entry);
            return sprite ? std::pair<int, int>{sprite->size.w, sprite->size.h} : std::pair<int, int>{1, 1};
        });
    }
    // Roads, plants, buildings and satellites from the layout.
    for (const std::uint16_t road : art->layout.roads) {
        art->roads.push_back(load(kRoads, road));
    }
    for (int a = 0; a < kGridSide; ++a) {
        for (int b = 0; b < kGridSide; ++b) {
            for (const Plant& plant : art->layout.plants[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)]) {
                if (auto sprite = plant_sprite(plant.entry)) {
                    const render::Point at{plant.x - sprite->size.w / 2, plant.y - sprite->size.h};
                    art->plants[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)].push_back(
                        {std::move(sprite), at});
                }
            }
        }
    }
    if (auto buildings = load_building_sprites(assets, art->layout)) {
        art->buildings = std::move(*buildings);
    } else {
        fail(buildings.error());
    }
    for (const EdgeRoad& end : colony_edge_roads(art->layout)) {
        art->edge_roads.push_back({{load(kRoads, end.entry), {end.x, end.y}}, end.right});
    }
    if (auto edges = load_edge_buildings(assets, art->layout)) {
        art->edge_buildings = std::move(*edges);
    } else {
        fail(edges.error());
    }
    for (std::size_t s = 0; s < art->layout.satellites.size(); ++s) {
        const auto picture = colony_satellite_picture(art->layout.satellites[s]);
        if (!picture) {
            continue;
        }
        const std::int32_t offset = static_cast<std::int32_t>(s) * kSatellitePitch;
        art->satellites.push_back({load(kColonyArchive, kSatelliteEntry + *picture),
                                   {kSatelliteCentreX + (s % 2 == 0 ? offset : -offset), kSatelliteY}});
        art->satellite_slot.push_back(static_cast<std::uint8_t>(s));
    }

    // Population rows: one row per job, the employed pops in the original's order.
    for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
        const std::vector<std::uint8_t> row = population_row(view, job);
        for (std::size_t i = 0; i < row.size(); ++i) {
            art->pop_index.push_back(row[i]);
            art->pops.push_back(
                {load(kRaceIcons, colonist_picture(view.pops[row[i]])), {kPopRowX, kPopRowY + kPopRowPitch * job}});
        }
    }
    // Production rows.
    for (std::size_t r = 0; r < sim::kProductionKinds; ++r) {
        const ProductionIcons icons = production_icons(view, kProductionRowKind[r]);
        art->production_count[r] = icons.squeeze_count;
        for (std::size_t i = 0; i < icons.slots.size(); ++i) {
            const IconSlot& slot = icons.slots[i];
            if (slot.style == IconStyle::gap) {
                continue;
            }
            const std::size_t first = slot.style == IconStyle::produced ? kFirstUnitIcon : kFirstImportIcon;
            const std::size_t entry = first + (slot.ten ? kTenIconStep : 0) + slot.kind;
            std::shared_ptr<const render::Sprite> sprite = load(kColony2, entry);
            if (slot.style == IconStyle::shortage && sprite) {
                // The shortage picture: the shipped-in icon at (1,1) of a 30 x 30 bitmap, outlined in colour 0xED.
                sprite = std::make_shared<const render::Sprite>(render::make_outlined_sprite(
                    *sprite, {1, 1}, {kShortageCanvas, kShortageCanvas}, kShortageOutline));
            }
            art->production.push_back({std::move(sprite), {kProductionRowX, kProductionRowY[r]}});
            art->production_slot.push_back({static_cast<std::uint8_t>(r), static_cast<std::int32_t>(i)});
        }
    }
    art->government = {load(kColony2, kGovernmentEntry + view.government), kGovernmentIconAt};
    art->change_button = {load(kPanels, kChangeEntry), kChangeButtonAt, pressed_picture(assets, kPanels, kChangeEntry)};
    art->return_button = {load(kPanels, kReturnEntry), kReturnButtonAt, pressed_picture(assets, kPanels, kReturnEntry)};
    if (!view.officer_assigned) {
        art->leaders_button = {load(kPanels, kLeadersEntry), kLeadersButtonAt,
                               pressed_picture(assets, kPanels, kLeadersEntry)};
    }
    if (panel != nullptr) {
        if (auto loaded = load_colony_panel_art(assets, view, *panel)) {
            art->panel = std::move(*loaded);
        } else if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "colony screen: panel not loaded: {}", loaded.error());
            error = loaded.error();
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    place_colony_art(*art, {});
    OPENMOO2_LOG_TRACE("ui", "colony screen art of colony: {} colonists, {} satellites, {} roads", view.pops.size(),
                       art->satellites.size(), art->roads.size());
    return std::shared_ptr<const ColonyScreenArt>{std::move(art)};
}

// Moves everything to the places of a larger canvas (the difference to where it stands now).
void place_colony_art(ColonyScreenArt& art, const ColonyPlaces& places) {
    for (PlacedSprite& s : art.satellites) {
        s.at.x += places.landscape_x() - art.places.landscape_x();
        s.at.y += places.rows - art.places.rows;
    }
    for (PlacedSprite* s : {&art.change_button, &art.return_button, &art.leaders_button}) {
        s->at.x += places.right_x() - art.places.right_x();
    }
    for (PlacedSprite* s : {&art.return_button, &art.leaders_button}) {
        s->at.y += places.bottom_y() - art.places.bottom_y();
    }
    art.government.at.x += places.colonists_x() - art.places.colonists_x();
    for (std::size_t k = 0; k < art.pops.size();) {
        const std::int32_t y = art.pops[k].at.y;
        const auto in_row = static_cast<std::size_t>(
            std::ranges::count_if(art.pops, [y](const PlacedSprite& s) { return s.at.y == y; }));
        const std::int32_t pitch = pop_pitch(places, in_row);
        for (std::size_t i = 0; i < in_row; ++i, ++k) {
            art.pops[k].at.x = kPopRowX + places.colonists_x() + pitch * static_cast<std::int32_t>(i);
        }
    }
    for (std::size_t k = 0; k < art.production.size(); ++k) {
        const auto& [row, slot] = art.production_slot[k];
        const std::int32_t pitch =
            squeezed_pitch(kProductionPitch, kProductionRowWidth + places.production, art.production_count[row]);
        art.production[k].at.x = kProductionRowX + places.production_x() + pitch * slot;
    }
    if (art.panel) {
        auto panel = std::make_shared<ColonyPanelArt>(*art.panel);
        place_colony_panel(*panel, places);
        art.panel = std::move(panel);
    }
    art.places = places;
}

namespace {

// True when two sprites hold the same pixels.
bool same_picture(const render::Sprite& a, const render::Sprite& b) {
    const auto same_run = [](const render::SpriteRun& x, const render::SpriteRun& y) {
        return x.row == y.row && x.skip_from == y.skip_from && x.column == y.column && x.offset == y.offset &&
               x.count == y.count;
    };
    return a.size == b.size && a.coding == b.coding && a.bytes == b.bytes &&
           std::ranges::equal(a.runs, b.runs, same_run);
}

// The pictures made from a landscape.
enum class Continued : std::uint8_t { wide, sky, wide_sky };

// One of them; the last few are kept, as making one is slow.
std::shared_ptr<const render::Sprite> continued(const ColonyScreenArt& art, Continued what) {
    if (!art.backdrop) {
        return {};
    }
    const std::array<const formats::PalettePart*, 2> parts{art.stars_palette ? &*art.stars_palette : nullptr,
                                                           art.backdrop_palette ? &*art.backdrop_palette : nullptr};
    const formats::Vga6Palette palette = formats::compose_palette(art.base_palette, parts);
    struct Kept {
        std::shared_ptr<const render::Sprite> from{};
        formats::Vga6Palette palette{};
        Continued what = Continued::wide;
        std::shared_ptr<const render::Sprite> picture{};
    };
    constexpr std::size_t kKept = 8;
    static std::mutex lock;
    static std::deque<Kept> kept;
    const std::scoped_lock hold(lock);
    for (auto it = kept.begin(); it != kept.end(); ++it) {
        if (it->what == what && it->palette == palette &&
            (it->from == art.backdrop || same_picture(*it->from, *art.backdrop))) {
            std::rotate(kept.begin(), it, it + 1);  // the newest first
            return kept.front().picture;
        }
    }
    kept.push_front({art.backdrop, palette, what,
                     what == Continued::wide
                         ? std::make_shared<const render::Sprite>(continue_landscape(*art.backdrop, palette))
                         : continue_sky(*art.backdrop, palette, what == Continued::wide_sky)});
    if (kept.size() > kKept) {
        kept.pop_back();
    }
    return kept.front().picture;
}

}  // namespace

// See the header.
std::shared_ptr<const render::Sprite> wide_colony_backdrop(const ColonyScreenArt& art) {
    return continued(art, Continued::wide);
}

std::shared_ptr<const render::Sprite> high_colony_sky(const ColonyScreenArt& art, bool wide) {
    return continued(art, wide ? Continued::wide_sky : Continued::sky);
}

// The art with the landscape placed at `corner`, for another screen that shows it.
std::shared_ptr<const ColonyScreenArt> colony_landscape_art(const ColonyScreenArt& art, render::Point corner) {
    auto placed = std::make_shared<ColonyScreenArt>(art);
    placed->places = ColonyPlaces::landscape_at(corner);
    placed->wide_backdrop = corner.x > 0 ? wide_colony_backdrop(art) : nullptr;
    placed->high_sky = corner.y > 0 ? high_colony_sky(art, corner.x > 0) : nullptr;
    return placed;
}

// Stars and landscape with their palette parts.
void draw_colony_backdrop(Surface& surface, const ColonyScreenArt& art) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    surface.set_blend_colours(art.blend_colours);
    // The palette parts of the pictures apply when they are drawn: the stars give colour 0, the landscape 0..79.
    if (art.stars_palette) {
        surface.apply(*art.stars_palette);
    }
    if (art.stars) {
        draw_landscape_stars(surface, *art.stars, art.places.landscape());
    }
    if (art.backdrop_palette) {
        surface.apply(*art.backdrop_palette);
    }
    draw_landscape_pictures(surface, {art.backdrop.get(), art.wide_backdrop.get(), art.high_sky.get()},
                            art.places.landscape());
}

namespace {

// A blend table that leaves the pixel as it is: drawing with it skips the translucent values (the original's "no
// glass" draw).
const render::BlendTable& skip_blend_table() {
    static const render::BlendTable table = [] {
        render::BlendTable t;
        for (std::size_t c = 0; c < render::kBlendClasses; ++c) {
            for (std::size_t i = 0; i < 256; ++i) {
                t.map[c * 256 + i] = static_cast<std::uint8_t>(i);
            }
        }
        return t;
    }();
    return table;
}

// The thing under the pointer: its ground pad as ever, its own pixels darkened.
void draw_hoverable(Surface& surface, const PlacedSprite& s, bool darkened) {
    surface.draw(*s.sprite, s.at);
    if (darkened) {
        draw_darkened(surface, *s.sprite, s.at);
    }
}

// Draws the part of a road or building that lies beside the original's 640 columns.
void draw_edge_part(Surface& surface, const ColonyScreenArt& art, const ColonyScreenArt::EdgePart& edge,
                    bool darkened) {
    const std::int32_t left = art.places.landscape_x();
    if (left == 0 || !edge.part.sprite) {
        return;
    }
    const std::int32_t bottom = surface.height() - 1;
    surface.set_clip(edge.right ? render::ClipRect{left + kScreenSize.w, 0, surface.width() - 1, bottom}
                                : render::ClipRect{0, 0, left - 1, bottom});
    draw_hoverable(surface, {edge.part.sprite, {edge.part.at.x + left, edge.part.at.y + art.places.rows}}, darkened);
    surface.set_clip(whole_surface(surface));
}

// The plants of one cell: the original draws them twice while no building is under the pointer, first with the
// translucent shadows, then once more without them, so a shadow darkens the ground but not the cell's other plant.
void draw_plants(Surface& surface, const std::vector<PlacedSprite>& plants, render::Point corner) {
    for (const PlacedSprite& plant : plants) {
        surface.draw(*plant.sprite, {plant.at.x + corner.x, plant.at.y + corner.y});
    }
    const render::ClipRect* clip = surface.clip() ? &*surface.clip() : nullptr;
    for (const PlacedSprite& plant : plants) {
        render::draw_sprite(surface.pixels(), *plant.sprite, {plant.at.x + corner.x, plant.at.y + corner.y}, clip,
                            &skip_blend_table());
    }
}

}  // namespace

// The roads of the colony, with their parts beside the 640 columns.
void draw_colony_roads(Surface& surface, const ColonyScreenArt& art) {
    surface.set_clip(whole_surface(surface));
    for (const auto& road : art.roads) {
        if (road) {
            surface.draw(*road, art.places.landscape());
        }
    }
    for (const ColonyScreenArt::EdgePart& end : art.edge_roads) {
        draw_edge_part(surface, art, end, false);
    }
}

// The panel at the bottom with its frame.
void draw_colony_panel(Surface& surface, const ColonyScreenArt& art) {
    surface.clear_clip();
    // The frame's holes show the landscape darkened to half its brightness.
    darken_area(surface, {kColonyPanel.x, kColonyPanel.y, surface.width(), kColonyPanel.h});
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.frame) {
        surface.draw(*art.frame, {0, 0});
    }
}

// Plants and buildings in the cells' drawing order.
void draw_colony_buildings(Surface& surface, const ColonyScreenArt& art, const ColonyHover& darkened) {
    surface.set_clip(whole_surface(surface));
    for (const auto& [a, b] : cell_draw_order()) {
        draw_plants(surface, art.plants[a][b], art.places.landscape());
        const auto& sprite = art.buildings[a][b];
        if (sprite) {
            const bool dark = darkened == ColonyHover{ColonyHover::Kind::building, a, b};
            draw_hoverable(surface, {sprite, art.places.landscape()}, dark);
            if (a == 0 && b == kGridSide - 1) {
                draw_edge_part(surface, art, art.edge_buildings[0], dark);
            } else if (a == kGridSide - 1 && b == 0) {
                draw_edge_part(surface, art, art.edge_buildings[1], dark);
            }
        }
    }
}

// The satellites in orbit.
void draw_colony_satellites(Surface& surface, const ColonyScreenArt& art, const ColonyHover& darkened) {
    surface.set_clip(whole_surface(surface));
    for (std::size_t k = 0; k < art.satellites.size(); ++k) {
        if (const PlacedSprite& s = art.satellites[k]; s.sprite) {
            draw_hoverable(surface, s, darkened == ColonyHover{ColonyHover::Kind::satellite, art.satellite_slot[k], 0});
        }
    }
}

// The name the panel shows for the thing under the pointer.
std::string colony_hover_text(const ColonyScreenArt& art, const ColonyHover& hover) {
    if (!art.panel) {
        return {};
    }
    const ColonyPanelTexts& texts = art.panel->texts;
    switch (hover.kind) {
        case ColonyHover::Kind::building:
            return texts.cell_name(art.layout.cell[hover.a][hover.b]);
        case ColonyHover::Kind::satellite:
            return texts.building_name(art.layout.satellites[hover.a]);
        case ColonyHover::Kind::garrison:
            return texts.garrison(art.panel->view, hover.a);
        case ColonyHover::Kind::pop:
            return hover.a < art.panel->pops.size() ? texts.colonist(art.panel->view, art.panel->pops[hover.a])
                                                    : std::string{};
        case ColonyHover::Kind::none:
            break;
    }
    return {};
}

// What is under a point: a colonist, a garrison group, a satellite or a building.
ColonyHover colony_hover_at(const ColonyScreenArt& art, render::Point at) {
    for (std::size_t k = 0; k < art.pops.size() && art.panel; ++k) {
        // The icons of a row overlap when it is squeezed: the first one whose slot ends at or right of the pointer, as
        // the click on it (pop_under).
        const PlacedSprite& s = art.pops[k];
        if (at.y < s.at.y || at.y >= s.at.y + kPopRowPitch || at.x < s.at.x ||
            at.x >= kPopRowX + art.places.colonists_x() + kPopFieldWidth + art.places.colonists) {
            continue;
        }
        const bool last = k + 1 == art.pops.size() || art.pops[k + 1].at.y != s.at.y;
        if (last || at.x <= art.pops[k + 1].at.x) {
            return {ColonyHover::Kind::pop, art.pop_index[k], 0};
        }
    }
    if (art.panel) {
        for (const GarrisonGroup& g : art.panel->garrison) {
            if (g.field().contains(at)) {
                return {ColonyHover::Kind::garrison, g.kind, 0};
            }
        }
    }
    for (std::size_t k = 0; k < art.satellites.size(); ++k) {
        const PlacedSprite& s = art.satellites[k];
        if (s.sprite && render::Rect{s.at.x, s.at.y, s.sprite->size.w, s.sprite->size.h}.contains(at)) {
            return {ColonyHover::Kind::satellite, art.satellite_slot[k], 0};
        }
    }
    if (const auto cell = building_cell_at(art.layout, at.x - art.places.landscape_x(), at.y - art.places.rows)) {
        return {ColonyHover::Kind::building, cell->first, cell->second};
    }
    return {};
}

// Production icons, colonists, officer, morale, title, product and the name under the pointer.
void draw_colony_readouts(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state) {
    const ColonyPanelArt* panel = art.panel.get();
    if (panel != nullptr) {
        draw_colony_garrison(surface, *panel);
        draw_colony_officer(surface, *panel);
    }
    surface.clear_clip();
    for (const PlacedSprite& s : art.production) {
        if (s.sprite) {
            surface.draw(*s.sprite, s.at);
        }
    }
    if (art.government.sprite) {
        surface.draw(*art.government.sprite, art.government.at);
    }
    if (panel != nullptr) {
        draw_colony_no_farming(surface, *panel);
    }
    surface.clear_clip();
    for (std::size_t k = 0; k < art.pops.size(); ++k) {
        if (const PlacedSprite& s = art.pops[k]; s.sprite) {
            draw_hoverable(surface, s,
                           state.hover.kind == ColonyHover::Kind::pop && state.hover.a == art.pop_index[k] &&
                               (access_look().calm || colony_cycle(state.clock, kColonyBlink, 2) != 0));
        }
    }
    if (panel != nullptr) {
        draw_colony_morale(surface, *panel);
        draw_colony_title(surface, *panel, state.clock);
        draw_colony_product(surface, *panel);
        draw_colony_own_mark(surface, *panel, state.clock);
        if (const std::string text = colony_hover_text(art, state.hover); !text.empty()) {
            draw_colony_hover_text(surface, *panel, text);
        }
    }
}

// CHANGE, LEADERS, RETURN, BUY and TRANSPORT.
void draw_colony_buttons(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state) {
    surface.clear_clip();
    for (const PlacedSprite* b : {&art.change_button, &art.leaders_button, &art.return_button}) {
        if (b->sprite && !(state.choosing && b == &art.change_button)) {
            surface.draw(*b->sprite, b->at);
        }
    }
    if (art.panel) {
        for (const ColonyPanelSprite* b : {&art.panel->buy_button, &art.panel->transport_button}) {
            if (b->sprite && !(state.choosing && b == &art.panel->buy_button)) {
                surface.draw(*b->sprite, b->at);
            }
        }
    }
}

// The whole screen in the original's order.
void draw_colony_screen(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state) {
    draw_colony_backdrop(surface, art);
    draw_colony_roads(surface, art);
    draw_colony_panel(surface, art);
    if (art.panel) {
        draw_colony_system_panel(surface, *art.panel);
    }
    const bool blink = access_look().calm || colony_cycle(state.clock, kColonyBlink, 2) != 0;
    const ColonyHover under = blink ? state.hover : ColonyHover{};
    draw_colony_buildings(surface, art, under);
    draw_colony_satellites(surface, art, under);
    draw_colony_readouts(surface, art, state);
    draw_colony_buttons(surface, art, state);
    if (art.panel && state.carrying && state.pointer && !art.panel->carried.empty()) {
        draw_colony_carried(surface, *art.panel, *state.pointer);
    }
}

// See the header.
ColonyScreen::ColonyScreen(sim::ColonyView view, std::shared_ptr<const ColonyScreenArt> art, Buy buy, Change change)
    : view_(std::move(view)), buy_(std::move(buy)), change_(std::move(change)) {
    take(std::move(art));
    OPENMOO2_LOG_DEBUG("ui", "colony screen opens: colony {}, {} colonists, planet type {}", view_.colony,
                       view_.pops.size(), view_.planet_type);
}

// Places the art anew for the canvas.
void ColonyScreen::canvas_changed() {
    places_ = ColonyPlaces::for_canvas({canvas_width(), canvas_height()});
    take(given_);
}

// Takes new art; on a larger canvas a copy is made with the parts moved and larger pictures.
void ColonyScreen::take(std::shared_ptr<const ColonyScreenArt> art) {
    given_ = std::move(art);
    if (!given_ || places_.original()) {
        art_ = given_;
        find_buildings();
        return;
    }
    auto placed = std::make_shared<ColonyScreenArt>(*given_);
    place_colony_art(*placed, places_);
    if (placed->frame) {
        const render::Size size{places_.width, places_.rows};
        if (wide_frame_.from != given_->frame || wide_frame_.size != size) {
            wide_frame_ = {given_->frame, size,
                           std::make_shared<const render::Sprite>(make_wide_colony_frame(*given_->frame, places_))};
        }
        placed->frame = wide_frame_.picture;
    }
    const bool wide = places_.extra() > 0;
    if (placed->backdrop && wide) {
        if (wide_backdrop_.from != given_->backdrop) {  // one picture for every width: resizing changes no hill
            wide_backdrop_ = {given_->backdrop, {}, wide_colony_backdrop(*given_)};
        }
        placed->wide_backdrop = wide_backdrop_.picture;
    }
    if (placed->backdrop && places_.rows > 0) {
        const render::Size size{wide ? 1 : 0, 0};
        if (high_sky_.from != given_->backdrop || high_sky_.size != size) {
            high_sky_ = {given_->backdrop, size, high_colony_sky(*given_, wide)};
        }
        placed->high_sky = high_sky_.picture;
    }
    art_ = std::move(placed);
    find_buildings();
}

// Looks at every fourth pixel below the panel once; of the points of a building the one nearest to their middle counts.
void ColonyScreen::find_buildings() {
    standing_.clear();
    if (!art_) {
        return;
    }
    constexpr std::int32_t kStep = 4;
    struct Seen {
        ColonyHover what{};
        std::vector<render::Point> points{};
    };
    std::vector<Seen> seen;
    render::Rect portrait = moved(kOfficerField, places_.right_x());  // a click there is the officer's first
    portrait.y += places_.bottom_y();
    for (std::int32_t y = kColonyPanel.h + kStep; y < places_.rows + kScreenSize.h; y += kStep) {
        for (std::int32_t x = kStep / 2; x < places_.width; x += kStep) {
            if (view_.officer_assigned && portrait.contains(render::Point{x, y})) {
                continue;
            }
            const ColonyHover on = colony_hover_at(*art_, {x, y});
            if (on.kind == ColonyHover::Kind::building) {
                const std::uint8_t id = art_->layout.cell[on.a][on.b];
                if (id == kGridFiller || std::ranges::find(kHouseIds, id) != kHouseIds.end()) {
                    continue;  // ground and houses: a click does nothing
                }
            } else if (on.kind != ColonyHover::Kind::satellite) {
                continue;
            }
            auto it = std::ranges::find(seen, on, &Seen::what);
            it = it == seen.end() ? seen.insert(seen.end(), Seen{.what = on}) : it;
            it->points.push_back({x, y});
        }
    }
    for (const Seen& s : seen) {
        std::int64_t sum_x = 0;
        std::int64_t sum_y = 0;
        for (const render::Point& p : s.points) {
            sum_x += p.x;
            sum_y += p.y;
        }
        const auto count = static_cast<std::int64_t>(s.points.size());
        const render::Point middle{static_cast<std::int32_t>(sum_x / count), static_cast<std::int32_t>(sum_y / count)};
        const auto best = std::ranges::min_element(s.points, {}, [middle](const render::Point& p) {
            return std::abs(p.x - middle.x) + std::abs(p.y - middle.y);
        });
        standing_.push_back({s.what, *best});
    }
}

// True while colonists are taken off work (in hand).
bool ColonyScreen::idle() const noexcept {
    return std::ranges::any_of(view_.pops, [](const sim::PopSight& p) { return !p.employed; });
}

// No pointer while colonists are carried.
int ColonyScreen::pointer_cursor(render::Point /*at*/) const noexcept {
    return frame_.carrying && !covered_ ? kPointerNone : kPointerNormal;
}

// Tells the app the screen is left.
void ColonyScreen::leave() {
    if (closed_) {
        closed_(view_.colony);
    }
    frame_.carrying = false;
    OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {} is left", view_.colony);
}

Transition ColonyScreen::close() {
    leave();
    return Transition::pop();
}

// Notes that a window covers the screen after `next`, and takes the new state.
Transition ColonyScreen::covered(Transition next) {
    covered_ = next.kind == Transition::Kind::push;
    renew();
    return next;
}

// New view and art from the app when the game changed.
void ColonyScreen::renew() {
    if (refresh_) {
        if (auto fresh = refresh_()) {
            view_ = std::move(fresh->view);
            take(std::move(fresh->art));
        }
    }
    frame_.carrying = frame_.carrying && idle();
}

// Keys: Escape and Enter close, '<' '>' other colony, 'b' BUY, 'a' AUTO BUILD, the LEADERS letter.
Transition ColonyScreen::key(const InputEvent& event) {
    if (event.key == Key::enter && enter_clicks_) {
        return frame_.pointer ? press(*frame_.pointer) : Transition::stay();
    }
    if (event.key == Key::escape && frame_.carrying && !enter_clicks_ && actions_.drop) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: carried colonists go back to their job", view_.colony);
        Transition next = covered(actions_.drop(view_.colony, sim::kKeepJob));
        frame_.carrying = false;
        mark_row(carried_from_);
        return next;
    }
    if (event.key == Key::escape || event.key == Key::enter) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: closed by key", view_.colony);
        return close();
    }
    if (event.key != Key::character) {
        return Transition::stay();
    }
    const std::string leaders = art_ && art_->panel ? art_->panel->texts.e_string(kLeadersHotKey) : std::string{};
    if ((event.character == '<' || event.character == '>') && actions_.next) {
        // As on the build screen: '<' steps to the next colony and '>' to the previous one.
        leave();
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: to the other colony, key '{}'", view_.colony,
                           event.character);
        return actions_.next(view_.colony, event.character == '<');
    }
    // The letter on the CHANGE button does nothing in 1.31: a hidden field with the same key comes first.
    if (event.character == 'b' && buy_) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: key 'b': BUY", view_.colony);
        return covered(buy_(view_.colony));
    }
    if (event.character == (enter_clicks_ && art_ ? art_->auto_build_key : 'a')) {
        return click({kAutobuildField.x + places_.right_x(), kAutobuildField.y});
    }
    if (leaders.size() == 1 && event.character == leaders[0]) {
        return click({kLeadersButtonAt.x + places_.right_x(), kLeadersButtonAt.y + places_.bottom_y()});
    }
    return Transition::stay();
}

// Keys and the two mouse buttons.
Transition ColonyScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        return key(event);
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        frame_.pointer = event.pos;
    }
    if (event.type != InputEvent::Type::mouse_down || !art_) {
        return Transition::stay();
    }
    return event.button == MouseButton::left ? press(event.pos) : right_click(event.pos);
}

// The buttons react on release.
std::vector<HeldButton> ColonyScreen::held_buttons() const {
    std::vector<HeldButton> out;
    if (!art_) {
        return out;
    }
    for (const PlacedSprite* b : {&art_->return_button, &art_->change_button, &art_->leaders_button}) {
        out.push_back(held_button(b->pressed, b->at));
    }
    if (art_->panel) {
        for (const ColonyPanelSprite* b : {&art_->panel->transport_button, &art_->panel->buy_button}) {
            out.push_back(held_button(b->pressed, b->at));
        }
    }
    // BUY that cannot buy has no button drawn; its field still counts on release.
    if (buy_) {
        out.push_back({moved(kColonyBuyField, places_.right_x()), nullptr, {}});
    }
    return out;
}

namespace {

// Names of the marked places (MarkFields::names), each kind with a range of its own.
constexpr std::int64_t kRowName = 1000, kPlanetName = 2000, kStandingName = 10000, kColonistName = 100000;
constexpr std::int64_t kColonistsOfRow = 1000;

}  // namespace

MarkFields ColonyScreen::mark_fields() const {
    MarkFields out;
    const ColonyPanelArt* panel = art_ ? art_->panel.get() : nullptr;
    if (panel == nullptr) {
        return out;
    }
    constexpr std::int32_t kRowHigh = 25;  // without the line between two rows of the panel
    const std::int32_t rows_x = kPopRowX + places_.colonists_x();
    const auto button = [&out](const auto& b) {
        if (b.sprite) {
            out.add_button({b.at.x, b.at.y, b.sprite->size.w, b.sprite->size.h});
        }
    };
    const auto planets = [&] {
        for (std::size_t s = 0; s < sim::kOrbitSlots; ++s) {
            const sim::PanelPlanet& p = panel->view.planets[s];
            const bool goes = frame_.carrying ? static_cast<bool>(actions_.send) : static_cast<bool>(actions_.go_to);
            if (goes && p.colony != sim::kNoColony && p.own && !p.outpost && p.colony != view_.colony &&
                !panel->planet_field[s].empty()) {
                out.add(panel->planet_field[s], kPlanetName + static_cast<std::int64_t>(s));
            }
        }
    };
    if (frame_.carrying) {
        for (std::int32_t row = 0; row < 3; ++row) {
            const render::Rect line{rows_x, kPopRowY + row * kPopRowPitch, kPopFieldWidth + places_.colonists,
                                    kRowHigh};
            out.add(line, kRowName + row);
            out.lit_rows.push_back(line);
        }
        out.first = carried_from_;
        planets();
        button(panel->transport_button);
        return out;
    }
    if (!panel->view.settled && actions_.conquered) {
        out.add_button(moved(kColonyTitleField, 0, places_.extra()));
    }
    planets();
    for (std::size_t n = 0; n < kColonyNumberFields.size() && actions_.number; ++n) {
        const bool morale = static_cast<ColonyNumber>(n) == ColonyNumber::morale;
        render::Rect number = moved(kColonyNumberFields[n], morale ? places_.colonists_x() : places_.production_x(),
                                    morale ? places_.colonists : places_.production);
        number.h = kRowHigh;
        out.add_button(number);
    }
    bool begun = false;
    for (std::uint8_t row = 0; row < 3 && actions_.pick_up; ++row) {
        const std::size_t count = population_row(view_, row).size();
        const std::int32_t pitch = pop_pitch(places_, count);
        if (count > 0 && !begun) {
            out.first = out.places.size();
            begun = true;
        }
        for (std::size_t k = 0; k < count; ++k) {
            out.add({rows_x + pitch * static_cast<std::int32_t>(k), kPopRowY + row * kPopRowPitch, pitch, kRowHigh},
                    kColonistName + kColonistsOfRow * row + static_cast<std::int64_t>(k));
        }
    }
    button(panel->transport_button);
    if (actions_.autobuild) {
        out.add_button(moved(kAutobuildField, places_.right_x()));
    }
    if (change_) {
        button(art_->change_button);
    }
    if (buy_) {
        out.add_button(moved(kColonyBuyField, places_.right_x()));
    }
    for (std::size_t k = 0; k < standing_.size() && (actions_.sell || actions_.describe); ++k) {
        constexpr std::int32_t kPlace = 25;
        const Standing& s = standing_[k];
        out.add({s.at.x - kPlace / 2, s.at.y - kPlace / 2, kPlace, kPlace},
                kStandingName + (s.what.kind == ColonyHover::Kind::satellite ? 1000 : 0) + s.what.a * 10 + s.what.b);
    }
    for (std::size_t g = 0; g < panel->garrison.size() && actions_.garrison; ++g) {
        const render::Rect field = panel->garrison[g].field();
        if (colony_hover_at(*art_, {field.x + field.w / 2, field.y + field.h / 2}).kind ==
            ColonyHover::Kind::garrison) {
            out.add_button(field);
        }
    }
    if (actions_.leaders && view_.officer_assigned) {
        const render::Rect portrait = moved(kOfficerField, places_.right_x());
        out.add_button({portrait.x, portrait.y + places_.bottom_y(), portrait.w, portrait.h});
    } else if (actions_.leaders) {
        button(art_->leaders_button);
    }
    button(art_->return_button);
    return out;
}

void ColonyScreen::mark_row(std::uint8_t job) {
    const std::size_t count = population_row(view_, job).size();
    forget_mark();
    if (count > 0) {
        set_marked(0, kColonistName + kColonistsOfRow * job + static_cast<std::int64_t>(count) - 1);
    }
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RETURN, LEADERS, CHANGE and BUY are buttons, the switch of the auto build a field; everything else is silent.
ClickSound ColonyScreen::click_sound(render::Point at) const {
    for (const HeldButton& b : held_buttons()) {
        if (b.field.contains(at)) {
            return ClickSound::button;
        }
    }
    return moved(kAutobuildField, places_.right_x()).contains(at) ? ClickSound::field : ClickSound::none;
}

HeldButton ColonyScreen::change_button() const {
    return art_ ? held_button(art_->change_button.pressed, art_->change_button.at) : HeldButton{};
}

std::vector<render::Rect> ColonyScreen::colonist_places() const {
    std::vector<render::Rect> out;
    for (const PlacedSprite& p : art_ ? art_->pops : std::vector<PlacedSprite>{}) {
        if (p.sprite) {
            constexpr std::int32_t kFirstRow = 62, kPitch = 30, kHigh = 25;  // without the line between two rows
            const std::int32_t end = kFirstRow + std::max(p.at.y - kFirstRow, 0) / kPitch * kPitch + kHigh;
            out.push_back({p.at.x, p.at.y, p.sprite->size.w, std::min(p.sprite->size.h, end - p.at.y)});
        }
    }
    return out;
}

// A left click on the state as it is now.
Transition ColonyScreen::press(render::Point at) {
    covered_ = false;
    renew();
    return click(at);
}

// A building or satellite is described; the colonists in hand stay there.
Transition ColonyScreen::right_click(render::Point at) {
    if (!art_ || !actions_.describe) {
        return Transition::stay();
    }
    const ColonyHover under = colony_hover_at(*art_, at);
    if (under.kind == ColonyHover::Kind::satellite) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: describes satellite {}", view_.colony,
                           art_->layout.satellites[under.a]);
        return covered(actions_.describe(view_.colony, art_->layout.satellites[under.a]));
    }
    if (under.kind == ColonyHover::Kind::building) {
        const std::uint8_t id = art_->layout.cell[under.a][under.b];
        if (id != kGridFiller && std::ranges::find(kHouseIds, id) == kHouseIds.end()) {
            OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: describes building {}", view_.colony, id);
            return covered(actions_.describe(view_.colony, id));
        }
    }
    return Transition::stay();
}

// The fields in the original's order: the title, the system panel, the buttons, the numbers, the population rows, the
// garrison, the satellites, the grid.
Transition ColonyScreen::click(render::Point at) {
    const std::uint16_t colony = view_.colony;
    const auto on = [&at](const auto& button) {
        return button.sprite &&
               render::Rect{button.at.x, button.at.y, button.sprite->size.w, button.sprite->size.h}.contains(at);
    };
    const ColonyPanelArt* panel = art_ ? art_->panel.get() : nullptr;
    if (!art_) {
        return Transition::stay();
    }
    if (panel != nullptr && !panel->view.settled && actions_.conquered &&
        moved(kColonyTitleField, 0, places_.extra()).contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: conquered colony, its title asks", colony);
        return covered(actions_.conquered(colony));
    }
    for (std::size_t s = 0; panel != nullptr && s < sim::kOrbitSlots; ++s) {
        if (!panel->planet_field[s].contains(at)) {
            continue;
        }
        const sim::PanelPlanet& planet = panel->view.planets[s];
        const bool settled = planet.colony != sim::kNoColony;
        if (frame_.carrying) {
            OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: carried colonists go to planet slot {}, settled {}",
                               colony, s, settled);
            return actions_.send ? covered(actions_.send(colony, settled ? std::optional{planet.colony} : std::nullopt))
                                 : Transition::stay();
        }
        if (settled && planet.own && !planet.outpost && planet.colony != colony && actions_.go_to) {
            leave();
            OPENMOO2_LOG_DEBUG("ui", "colony screen: from colony {} to colony {} of the system", colony, planet.colony);
            return actions_.go_to(colony, planet.colony);
        }
        return Transition::stay();
    }
    if (on(art_->return_button)) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: RETURN", colony);
        return close();
    }
    if (panel != nullptr && on(panel->transport_button) && actions_.transport) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: TRANSPORT", colony);
        frame_.choosing = true;
        return covered(actions_.transport(colony, at));
    }
    if (buy_ && moved(kColonyBuyField, places_.right_x()).contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: BUY", colony);
        return covered(buy_(colony));
    }
    if (change_ && on(art_->change_button)) {
        if (idle() && actions_.drop) {
            (void)actions_.drop(colony, sim::kKeepJob);
        }
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: CHANGE", colony);
        return covered(change_(colony));
    }
    if (panel != nullptr && moved(kAutobuildField, places_.right_x()).contains(at) && actions_.autobuild) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: AUTO BUILD to {}", colony, !panel->view.autobuild);
        return covered(actions_.autobuild(colony, !panel->view.autobuild));
    }
    const bool portrait =
        view_.officer_assigned && moved(kOfficerField, places_.right_x()).contains({at.x, at.y - places_.bottom_y()});
    if ((on(art_->leaders_button) || portrait) && actions_.leaders) {
        leave();
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: LEADERS", colony);
        return covered(actions_.leaders(colony));
    }
    for (std::size_t n = 0; n < kColonyNumberFields.size() && actions_.number; ++n) {
        const bool morale = static_cast<ColonyNumber>(n) == ColonyNumber::morale;
        if (moved(kColonyNumberFields[n], morale ? places_.colonists_x() : places_.production_x(),
                  morale ? places_.colonists : places_.production)
                .contains(at)) {
            OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: number {} clicked", colony, n);
            return covered(actions_.number(colony, static_cast<ColonyNumber>(n)));
        }
    }
    // The three population rows are click fields (x 310..509, 30 high from y 62).
    const std::int32_t pops_x = kPopRowX + places_.colonists_x();
    if (const std::int32_t row = (at.y - kPopRowY) / kPopRowPitch;
        at.x >= pops_x && at.x < pops_x + kPopFieldWidth + places_.colonists && at.y >= kPopRowY && row < 3) {
        if (frame_.carrying) {
            OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: carried colonists to row {}", colony, row);
            if (!actions_.drop) {
                return Transition::stay();
            }
            Transition next = covered(actions_.drop(colony, static_cast<std::int8_t>(row)));
            if (!frame_.carrying) {
                mark_row(static_cast<std::uint8_t>(row));
            }
            return next;
        }
        const std::vector<std::uint8_t> in_row = population_row(view_, static_cast<std::uint8_t>(row));
        if (in_row.empty() || !actions_.pick_up) {
            return Transition::stay();
        }
        const std::uint8_t pop = pop_under(in_row, pops_x, pop_pitch(places_, in_row.size()), at.x).value();
        Actions::Picked picked = actions_.pick_up(colony, pop);
        frame_.carrying = picked.carrying;
        carried_from_ = static_cast<std::uint8_t>(row);
        if (picked.carrying) {
            forget_mark();  // the places are others now
        }
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: colonist {} of row {} picked up: {}", colony, pop, row,
                           picked.carrying);
        return covered(std::move(picked.next));
    }
    const ColonyHover under = colony_hover_at(*art_, at);
    if (under.kind == ColonyHover::Kind::garrison && actions_.garrison) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: garrison box", colony);
        Transition next = actions_.garrison(colony);
        if (next.next) {
            const render::Point shift = places_.garrison_box_shift();
            next.next->set_frame_shift(shift.x, shift.y);
            next.next->set_frame_place(
                [](render::Size below) { return ColonyPlaces::for_canvas(below).garrison_box_shift(); },
                largest_canvas());
        }
        return covered(std::move(next));
    }
    if (!actions_.sell) {
        return Transition::stay();
    }
    if (under.kind == ColonyHover::Kind::satellite) {
        OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: sell satellite {}?", colony,
                           art_->layout.satellites[under.a]);
        return covered(actions_.sell(colony, art_->layout.satellites[under.a], true));
    }
    if (under.kind == ColonyHover::Kind::building) {
        // Houses, ruins and the capital are not for sale.
        const std::uint8_t id = art_->layout.cell[under.a][under.b];
        if (id != kGridFiller && id != kCapitalBuildingId && std::ranges::find(kHouseIds, id) == kHouseIds.end()) {
            OPENMOO2_LOG_DEBUG("ui", "colony screen: colony {}: sell building {}?", colony, id);
            return covered(actions_.sell(colony, id, false));
        }
    }
    return Transition::stay();
}

// Runs the clock of the blinking marks and opens a window that waits for the screen.
Transition ColonyScreen::tick() {
    covered_ = false;
    frame_.choosing = false;
    ++ticks_;
    frame_.clock = static_cast<std::uint32_t>(ticks_ * 100 / static_cast<std::uint64_t>(ScreenStack::kTicksPerSecond));
    if (!opening_) {
        return Transition::stay();
    }
    const Opening opening = std::move(opening_);
    opening_ = nullptr;
    return covered(opening());
}

// Draws with the hover under the pointer.
void ColonyScreen::draw(Surface& surface) {
    renew();
    if (art_) {
        ColonyFrameState frame = frame_;
        if (covered_) {
            frame.pointer.reset();
        }
        frame.hover = frame.pointer ? colony_hover_at(*art_, *frame.pointer) : ColonyHover{};
        if (frame.carrying && frame.hover.kind == ColonyHover::Kind::pop) {
            frame.hover = {};  // the rows do not name a colonist while others are carried
        }
        draw_colony_screen(surface, *art_, frame);
    }
}

void ColonyScreen::draw_over_held(Surface& surface) {
    if (art_ && art_->panel && frame_.carrying && frame_.pointer && !covered_ && !art_->panel->carried.empty()) {
        draw_colony_carried(surface, *art_->panel, *frame_.pointer);
    }
}

}  // namespace openmoo2::ui
