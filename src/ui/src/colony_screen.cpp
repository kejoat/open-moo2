#include "openmoo2/ui/colony_screen.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::ui {
namespace {

constexpr std::string_view kColonyArchive = "COLONY.LBX";
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kPlanets = "PLANETS.LBX";
constexpr std::string_view kPanels = "COLPUPS.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
constexpr std::size_t kColonyPalette = 1;  // FONTS.LBX palette 1 (the galaxy map uses 0)
constexpr std::size_t kStarsEntry = 49;
constexpr std::size_t kFrameEntry = 5;
constexpr std::size_t kFrameUnemployedEntry = 6;
constexpr std::size_t kChangeEntry = 1;
constexpr std::size_t kReturnEntry = 4;
constexpr std::size_t kLeadersEntry = 0x15;
constexpr std::size_t kFirstUnitIcon = 0;  // COLONY2.LBX: unit icons 0..3 = food, industry, research, BC
constexpr std::size_t kFirstTenIcon = 4;   // tens icons 4..7 in the same order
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
// pixels is squeezed to width / count. Verified once: 9 research icons give pitch 18 = 162 / 9 (8 food icons keep 20);
// the rule for other counts and for the population rows (width 200) is a hypothesis.
std::int32_t squeezed_pitch(std::int32_t pitch, std::int32_t width, std::size_t count) {
    if (count == 0) {
        return pitch;
    }
    return std::min(pitch, std::max(1, width / static_cast<std::int32_t>(count)));
}

}  // namespace

std::vector<IconSlot> production_slots(const sim::ProductionRow& row) {
    std::vector<IconSlot> slots;
    const auto number = [&](unsigned value) {
        slots.insert(slots.end(), value / 10, IconSlot::ten);
        slots.insert(slots.end(), value % 10, IconSlot::unit);
    };
    if (row.spent == 0 && row.net == 0) {
        number(row.total);  // industry and research: the whole total, no split
        return slots;
    }
    number(row.spent);
    if (row.spent > 0 && row.net > 0) {
        slots.push_back(IconSlot::gap);
    }
    number(row.net);
    return slots;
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
    art->stars_palette = palette_part(kColony2, kStarsEntry);
    art->stars = load(kColony2, kStarsEntry);
    const std::size_t backdrop = static_cast<std::size_t>(view.planet_type) * kSceneryCount + view.scenery;
    art->backdrop_palette = palette_part(kPlanets, backdrop);
    art->backdrop = load(kPlanets, backdrop);
    const bool unemployed = std::ranges::any_of(view.pops, [](const sim::PopSight& p) { return !p.employed; });
    const std::size_t frame = unemployed ? kFrameUnemployedEntry : kFrameEntry;
    art->frame_palette = palette_part(kPanels, frame);
    art->frame = load(kPanels, frame);

    art->layout = build_colony_layout(view);
    for (int a = 0; a < kGridSide; ++a) {
        for (int b = 0; b < kGridSide; ++b) {
            const std::uint8_t id = art->layout.cell[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)];
            if (id == 0 || id > sim::kBuildingFlagCount) {
                continue;
            }
            const auto [archive, entry] = building_entry(id, a, b);
            art->buildings[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)] = load(archive, entry);
        }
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
        const std::int32_t pitch = squeezed_pitch(kPopRowPitch, kPopRowWidth, row.size());
        for (std::size_t i = 0; i < row.size(); ++i) {
            const std::size_t entry = static_cast<std::size_t>(row[i]->race) * kRaceIconStride +
                                      (row[i]->conquered ? 12U : static_cast<std::size_t>(2 * job + 1));
            art->pops.push_back({load(kRaceIcons, entry),
                                 {kPopRowX + pitch * static_cast<std::int32_t>(i), kPopRowY + kPopRowPitch * job}});
        }
    }
    // Production rows.
    for (std::size_t r = 0; r < sim::kProductionKinds; ++r) {
        const std::size_t kind = kProductionRowKind[r];
        const std::vector<IconSlot> slots = production_slots(view.production[kind]);
        const std::int32_t pitch = squeezed_pitch(kProductionPitch, kProductionRowWidth, slots.size());
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i] == IconSlot::gap) {
                continue;
            }
            const std::size_t entry = (slots[i] == IconSlot::ten ? kFirstTenIcon : kFirstUnitIcon) + kind;
            art->production.push_back(
                {load(kColony2, entry), {kProductionRowX + pitch * static_cast<std::int32_t>(i), kProductionRowY[r]}});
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
    // Hook: roads (COLROADS.LBX) belong here, before the panel; they are mostly blend pixels and not reproduced yet.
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
        // Hook: the vegetation of this cell is drawn here, right before its building (not reproduced yet).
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
    // y 3), the colony's texts of the production panel. Not drawn until text drawing exists.
    // Hook (no RE or art yet): military icons, officer portrait, morale faces, current-production panel, system panel.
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
    draw_colony_panel(surface, art);
    draw_colony_buildings(surface, art);
    draw_colony_satellites(surface, art);
    draw_colony_readouts(surface, art);
    draw_colony_buttons(surface, art);
}

ColonyScreen::ColonyScreen(sim::ColonyView view, std::shared_ptr<const ColonyScreenArt> art)
    : view_(std::move(view)), art_(std::move(art)) {}

Transition ColonyScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && (event.key == Key::escape || event.key == Key::enter)) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && art_ &&
        art_->return_button.sprite) {
        const render::Size s = art_->return_button.sprite->size;
        if (render::Rect{art_->return_button.at.x, art_->return_button.at.y, s.w, s.h}.contains(event.pos)) {
            return Transition::pop();
        }
    }
    return Transition::stay();
}

void ColonyScreen::draw(Surface& surface) {
    if (art_) {
        draw_colony_screen(surface, *art_);
    }
}

}  // namespace openmoo2::ui
