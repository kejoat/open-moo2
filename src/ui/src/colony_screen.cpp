// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/colony_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <map>

namespace openmoo2::ui {
namespace {

constexpr std::string_view kColonyArchive = "COLONY.LBX";
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kPlanets = "PLANETS.LBX";
constexpr std::string_view kPanels = "COLPUPS.LBX";
constexpr std::string_view kRoads = "COLROADS.LBX";
constexpr std::string_view kPlants = "COLVEGGI.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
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
constexpr std::int32_t kPopRowY = 62;
constexpr std::int32_t kPopRowPitch = 30;
constexpr std::int32_t kProductionPitch = 20;
constexpr std::size_t kRaceIconStride = 13;

// Satellite picture offset (COLONY.LBX 9 + n) by building id; -1 = none.
int satellite_anim(std::uint8_t id) {
    switch (id) {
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
            return -1;
    }
}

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

}  // namespace

ProductionIcons production_icons(const sim::ColonyView& view, std::size_t kind) {
    const sim::ProductionRow& row = view.production[kind];
    const int gross = static_cast<std::int16_t>(row.total);
    const int net = row.net;
    const int upkeep_industry = view.production[1].spent;
    const bool industry = kind == 1;
    // The original tests the low byte of the net value (signed): negative = a left-over part is recorded.
    const bool low_negative = static_cast<std::int8_t>(static_cast<std::uint8_t>(net & 0xFF)) < 0;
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

Expected<std::shared_ptr<const ColonyScreenArt>, std::string> load_colony_screen_art(Assets& assets,
                                                                                     const sim::ColonyView& view) {
    auto art = std::make_shared<ColonyScreenArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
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
        return Unexpected<std::string>{std::format("colony screen: {}", palette.error())};
    }
    art->base_palette = (*palette)->colours;
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->stars_palette = palette_part(kColony2, kStarsEntry);
    art->stars = load(kColony2, kStarsEntry);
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
    art->layout = build_colony_layout(view, [&](std::size_t entry) -> std::pair<int, int> {
        const auto sprite = plant_sprite(entry);
        return sprite ? std::pair<int, int>{sprite->size.w, sprite->size.h} : std::pair<int, int>{1, 1};
    });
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
    for (std::size_t s = 0; s < art->layout.satellites.size(); ++s) {
        const int anim = satellite_anim(art->layout.satellites[s]);
        if (anim < 0) {
            continue;
        }
        const std::int32_t offset = static_cast<std::int32_t>(s) * kSatellitePitch;
        art->satellites.push_back({load(kColonyArchive, kSatelliteEntry + static_cast<std::size_t>(anim)),
                                   {kSatelliteCentreX + (s % 2 == 0 ? offset : -offset), kSatelliteY}});
    }

    // Population rows: one row per job, the employed pops in order.
    for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
        std::vector<const sim::PopSight*> row;
        for (const sim::PopSight& p : view.pops) {
            if (p.job == job && p.employed) {
                row.push_back(&p);
            }
        }
        const std::int32_t pitch = squeezed_pitch(kPopRowPitch, kPopRowWidth, static_cast<std::int32_t>(row.size()));
        for (std::size_t i = 0; i < row.size(); ++i) {
            const std::size_t entry = static_cast<std::size_t>(row[i]->race) * kRaceIconStride +
                                      (row[i]->conquered ? 12U : static_cast<std::size_t>(2 * job + 1));
            art->pops.push_back({load(kRaceIcons, entry),
                                 {kPopRowX + pitch * static_cast<std::int32_t>(i), kPopRowY + kPopRowPitch * job}});
        }
    }
    // Production rows.
    for (std::size_t r = 0; r < sim::kProductionKinds; ++r) {
        const ProductionIcons icons = production_icons(view, kProductionRowKind[r]);
        const std::int32_t pitch = squeezed_pitch(kProductionPitch, kProductionRowWidth, icons.squeeze_count);
        for (std::size_t i = 0; i < icons.slots.size(); ++i) {
            const IconSlot& slot = icons.slots[i];
            if (slot.style == IconStyle::gap) {
                continue;
            }
            const std::size_t first = slot.style == IconStyle::produced ? kFirstUnitIcon : kFirstImportIcon;
            const std::size_t entry = first + (slot.ten ? kTenIconStep : 0) + slot.kind;
            render::Point at{kProductionRowX + pitch * static_cast<std::int32_t>(i), kProductionRowY[r]};
            std::shared_ptr<const render::Sprite> sprite = load(kColony2, entry);
            if (slot.style == IconStyle::shortage && sprite) {
                // The shortage picture: the shipped-in icon at (1,1) of a 30 x 30 bitmap, outlined in colour 0xED.
                sprite = std::make_shared<const render::Sprite>(render::make_outlined_sprite(
                    *sprite, {1, 1}, {kShortageCanvas, kShortageCanvas}, kShortageOutline));
            }
            art->production.push_back({std::move(sprite), at});
        }
    }
    art->government = {load(kColony2, kGovernmentEntry + view.government), kGovernmentIconAt};
    art->change_button = {load(kPanels, kChangeEntry), kChangeButtonAt};
    art->return_button = {load(kPanels, kReturnEntry), kReturnButtonAt};
    if (!view.officer_assigned) {
        art->leaders_button = {load(kPanels, kLeadersEntry), kLeadersButtonAt};
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ColonyScreenArt>{std::move(art)};
}

void draw_colony_backdrop(Surface& surface, const ColonyScreenArt& art) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_palette(art.base_palette);
    surface.set_blend_colours(art.blend_colours);
    // The palette parts of the pictures apply when they are drawn: the stars give colour 0, the landscape 0..79.
    if (art.stars_palette) {
        surface.apply(*art.stars_palette);
    }
    if (art.stars) {
        surface.draw(*art.stars, {0, 0});
    }
    if (art.backdrop_palette) {
        surface.apply(*art.backdrop_palette);
    }
    if (art.backdrop) {
        surface.draw(*art.backdrop, {0, 0});
    }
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

// The plants of one cell: the original draws them twice while no building is under the pointer, first with the
// translucent shadows, then once more without them, so a shadow darkens the ground but not the cell's other plant.
void draw_plants(Surface& surface, const std::vector<PlacedSprite>& plants) {
    for (const PlacedSprite& plant : plants) {
        surface.draw(*plant.sprite, plant.at);
    }
    const render::ClipRect* clip = surface.clip() ? &*surface.clip() : nullptr;
    for (const PlacedSprite& plant : plants) {
        render::draw_sprite(surface.pixels(), *plant.sprite, plant.at, clip, &skip_blend_table());
    }
}

}  // namespace

void draw_colony_roads(Surface& surface, const ColonyScreenArt& art) {
    surface.set_clip(kWholeScreen);
    for (const auto& road : art.roads) {
        if (road) {
            surface.draw(*road, {0, 0});
        }
    }
}

void draw_colony_panel(Surface& surface, const ColonyScreenArt& art) {
    surface.clear_clip();
    // Hook: the original first darkens the panel area (kColonyPanel) to 50 % with its blend table; the table is not
    // read yet, so the area stays as the backdrop left it.
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.frame) {
        surface.draw(*art.frame, {0, 0});
    }
}

void draw_colony_buildings(Surface& surface, const ColonyScreenArt& art) {
    surface.set_clip(kWholeScreen);
    for (const auto& [a, b] : cell_draw_order()) {
        draw_plants(surface, art.plants[a][b]);
        const auto& sprite = art.buildings[a][b];
        if (sprite) {
            surface.draw(*sprite, {0, 0});
        }
    }
}

void draw_colony_satellites(Surface& surface, const ColonyScreenArt& art) {
    surface.set_clip(kWholeScreen);
    for (const PlacedSprite& s : art.satellites) {
        if (s.sprite) {
            surface.draw(*s.sprite, s.at);
        }
    }
}

void draw_colony_readouts(Surface& surface, const ColonyScreenArt& art) {
    surface.clear_clip();
    for (const PlacedSprite& s : art.pops) {
        if (s.sprite) {
            surface.draw(*s.sprite, s.at);
        }
    }
    for (const PlacedSprite& s : art.production) {
        if (s.sprite) {
            surface.draw(*s.sprite, s.at);
        }
    }
    if (art.government.sprite) {
        surface.draw(*art.government.sprite, art.government.at);
    }
    // Hook for #74 (text drawing): the title (centred at x 320, y 0), the population text (right-aligned at x 638,
    // y 3), the colony's texts of the production panel. Not drawn yet (text drawing exists since #74; nothing calls it
    // here). Hook (no RE or art yet): military icons, officer portrait, morale faces, current-production panel, system
    // panel.
}

void draw_colony_buttons(Surface& surface, const ColonyScreenArt& art) {
    surface.clear_clip();
    for (const PlacedSprite* b : {&art.change_button, &art.leaders_button, &art.return_button}) {
        if (b->sprite) {
            surface.draw(*b->sprite, b->at);
        }
    }
}

void draw_colony_screen(Surface& surface, const ColonyScreenArt& art) {
    draw_colony_backdrop(surface, art);
    draw_colony_roads(surface, art);
    draw_colony_panel(surface, art);
    draw_colony_buildings(surface, art);
    draw_colony_satellites(surface, art);
    draw_colony_readouts(surface, art);
    draw_colony_buttons(surface, art);
}

ColonyScreen::ColonyScreen(sim::ColonyView view, std::shared_ptr<const ColonyScreenArt> art, Buy buy, Change change)
    : view_(std::move(view)), art_(std::move(art)), buy_(std::move(buy)), change_(std::move(change)) {}

Transition ColonyScreen::close() {
    if (closed_) {
        closed_(view_.colony);
    }
    return Transition::pop();
}

Transition ColonyScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && (event.key == Key::escape || event.key == Key::enter)) {
        return close();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && art_ &&
        art_->return_button.sprite) {
        const render::Size s = art_->return_button.sprite->size;
        if (render::Rect{art_->return_button.at.x, art_->return_button.at.y, s.w, s.h}.contains(event.pos)) {
            return close();
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && buy_ &&
        kColonyBuyField.contains(event.pos)) {
        return buy_(view_.colony);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && leaders_ && art_) {
        // The LEADERS button, or the panel of the leader who serves here in its place.
        render::Rect field = kOfficerField;
        if (art_->leaders_button.sprite) {
            const render::Size s = art_->leaders_button.sprite->size;
            field = {art_->leaders_button.at.x, art_->leaders_button.at.y, s.w, s.h};
        }
        if ((art_->leaders_button.sprite || view_.officer_assigned) && field.contains(event.pos)) {
            return leaders_(view_.star);
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && change_ && art_ &&
        art_->change_button.sprite) {
        const render::Size s = art_->change_button.sprite->size;
        if (render::Rect{art_->change_button.at.x, art_->change_button.at.y, s.w, s.h}.contains(event.pos)) {
            return change_(view_.colony);
        }
    }
    if (event.type == InputEvent::Type::mouse_down && jobs_) {
        if (event.button == MouseButton::right) {
            carried_.reset();  // the colonists were never taken off their work here: nothing to undo
        } else if (event.button == MouseButton::left) {
            // The three population rows are click fields (x 310..509, 30 high from y 62).
            const std::int32_t row = (event.pos.y - kPopRowY) / kPopRowPitch;
            if (event.pos.x >= kPopRowX && event.pos.x < kPopRowX + 200 && event.pos.y >= kPopRowY && row < 3) {
                const auto job = static_cast<std::uint8_t>(row);
                if (carried_) {
                    jobs_(view_.colony, *carried_, job);
                    carried_.reset();
                } else {
                    // The icon whose slot ends right of the pointer, the last one when the pointer is right of all.
                    std::vector<std::uint8_t> in_row;
                    for (std::size_t k = 0; k < view_.pops.size(); ++k) {
                        if (view_.pops[k].job == job && view_.pops[k].employed) {
                            in_row.push_back(static_cast<std::uint8_t>(k));
                        }
                    }
                    if (!in_row.empty()) {
                        const std::int32_t pitch =
                            squeezed_pitch(kPopRowPitch, kPopRowWidth, static_cast<std::int32_t>(in_row.size()));
                        const auto slot = std::min<std::size_t>(
                            in_row.size() - 1, static_cast<std::size_t>((event.pos.x - kPopRowX) / pitch));
                        carried_ = in_row[slot];
                    }
                }
            }
        }
    }
    return Transition::stay();
}

Transition ColonyScreen::tick() {
    if (!opening_) {
        return Transition::stay();
    }
    const Opening opening = std::move(opening_);
    opening_ = nullptr;
    return opening();
}

void ColonyScreen::draw(Surface& surface) {
    if (refresh_) {
        if (auto fresh = refresh_()) {
            view_ = std::move(fresh->view);
            art_ = std::move(fresh->art);
        }
    }
    if (art_) {
        draw_colony_screen(surface, *art_);
    }
}

}  // namespace openmoo2::ui
