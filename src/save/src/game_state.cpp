// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A save turned into the galaxy map's state (stars, empires, ships, colonies, nebulae) and that state written back.
// The galaxy block behind the ship table is read and range-checked here.
#include "openmoo2/save/game_state.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fields.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kStarRelocationOffset = 0x54;       // star: u16 per empire, where its new ships go
constexpr std::size_t kStarWormholePartnerOffset = 0x29;  // star: the wormhole partner, 0xFF none

// Every refusal of this file. The log stops before a quoted text (a star name).
SaveError error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("save", "{}: game state refused ({}) at offset 0x{:X}: {}", log::untrusted(file),
                       to_string(code), offset, log::untrusted(std::string_view{detail}.substr(0, detail.find(" ('"))));
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

// Reads from the tail by file offset; the caller has checked that the tail reaches kGalaxyBlockEnd.
std::uint8_t u8_at(const SaveFile& s, std::size_t file_offset) {
    return s.tail[file_offset - kTailOffset];
}
std::uint16_t u16_at(const SaveFile& s, std::size_t file_offset) {
    return static_cast<std::uint16_t>(u8_at(s, file_offset) | (u8_at(s, file_offset + 1) << 8));
}

constexpr std::uint8_t kTreatyAlliance = 2;      // player +0x627 + other empire
constexpr std::size_t kColonyOutpostOffset = 6;  // colony byte +6: non-zero = an outpost

// "value V outside A..B" text for a range error.
std::string outside(std::int64_t value, std::int64_t lo, std::int64_t hi) {
    return std::format("value {} outside {}..{}", value, lo, hi);
}

// Counts references that do not fit and keeps the first one, so a damaged save gives one warning per kind.
struct Dangling {
    std::size_t count = 0;
    std::string first{};
    void add(std::string text) {
        if (count++ == 0) {
            first = std::move(text);
        }
    }
    void report(std::string_view file, std::string_view what) const {
        if (count > 0) {
            OPENMOO2_LOG_WARN("save", "{}: {} {} time(s), first: {}; the galaxy map does not use them", file, what,
                              count, first);
        }
    }
};

}  // namespace

// The free space of the small maps' 506 x 400 pixels, half of it on each side.
MapShift small_map_shift(const GalaxyBlock& block) noexcept {
    if (!sim::wide_galaxy(block.galaxy_width, block.galaxy_height)) {
        return {};
    }
    const int scale = block.whole_galaxy_scale;
    return {.x = static_cast<std::int16_t>(std::max(506 * scale / 10 - block.galaxy_width, 0) / 2),
            .y = static_cast<std::int16_t>(std::max(400 * scale / 10 - block.galaxy_height, 0) / 2)};
}

std::optional<std::uint16_t> fleet_panel_width(const SaveFile& save) noexcept {
    constexpr std::array<std::uint16_t, 3> kWidths{198, 200, 217};  // small, none so far, large
    if (save.tail.size() < kFleetPanelWidthOffset + 2 - kTailOffset) {
        return std::nullopt;
    }
    const std::uint16_t width = u16_at(save, kFleetPanelWidthOffset);
    return std::ranges::find(kWidths, width) != kWidths.end() ? std::optional{width} : std::nullopt;
}

void set_fleet_panel_width(SaveFile& save, std::uint16_t width) noexcept {
    if (save.tail.size() >= kFleetPanelWidthOffset + 2 - kTailOffset) {
        save.tail[kFleetPanelWidthOffset - kTailOffset] = static_cast<std::uint8_t>(width & 0xFF);
        save.tail[kFleetPanelWidthOffset + 1 - kTailOffset] = static_cast<std::uint8_t>(width >> 8);
    }
}

void show_whole_galaxy(SaveFile& save) noexcept {
    if (save.original_end() < kGalaxyBlockEnd) {
        return;
    }
    constexpr std::size_t kViewBytes = 6;  // scale, x, y
    for (std::size_t k = 0; k < kViewBytes; ++k) {
        save.tail[kViewScaleOffset + k - kTailOffset] = k < 2 ? u8_at(save, kWholeGalaxyScaleOffset + k) : 0;
    }
}

Expected<GalaxyBlock, SaveError> read_galaxy_block(const SaveFile& save, std::string_view name) {
    if (save.original_end() < kGalaxyBlockEnd) {
        return Unexpected{error(SaveErrorCode::too_short, name, save.original_end(),
                                std::format("the file has {} bytes; the galaxy block needs {} (a 1.31 save has {})",
                                            save.original_end(), kGalaxyBlockEnd, kStandardSize))};
    }
    // Read the block, then refuse values the map cannot work with.
    const bool larger = !SaveLayout::of(save).original_galaxy();
    const std::int32_t max_width = larger ? sim::kLargerWidth : sim::kOriginalWidth;
    const std::int32_t max_height = larger ? sim::kLargerHeight : sim::kOriginalHeight;
    GalaxyBlock b;
    b.current_player = u16_at(save, kCurrentPlayerOffset);
    b.whole_galaxy_scale = u16_at(save, kWholeGalaxyScaleOffset);
    b.zoom_cap = static_cast<std::int16_t>(u16_at(save, kZoomCapOffset));
    b.galaxy_width = u16_at(save, kGalaxyWidthOffset);
    b.galaxy_height = u16_at(save, kGalaxyHeightOffset);
    for (std::size_t i = 0; i < b.nebulae.size(); ++i) {
        const std::size_t at = kNebulaOffset + i * kNebulaRecordSize;
        b.nebulae[i] = {.x = u16_at(save, at), .y = u16_at(save, at + 2), .kind = u8_at(save, at + 4)};
    }
    b.nebula_count = u8_at(save, kNebulaCountOffset);
    b.view_scale = u16_at(save, kViewScaleOffset);
    b.view_x = static_cast<std::int16_t>(u16_at(save, kViewScaleOffset + 2));
    b.view_y = static_cast<std::int16_t>(u16_at(save, kViewScaleOffset + 4));
    const std::uint16_t scale = b.whole_galaxy_scale;
    // 12, 14 and 18: a small or medium Remake galaxy with more stars, but not more than the original's 72 slots (#496).
    if (!(larger ? sim::fits_larger_tables(1, 1, scale) : sim::fits_original_tables(1, 1, scale))) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kWholeGalaxyScaleOffset,
                                std::format("galaxy map scale value {} is not one of 10, 15, 20, 30 (the original's "
                                            "sizes; a 1.31 save?), 12, 14, 18 (more stars){}",
                                            scale,
                                            larger ? std::format(" or {} to {} (a larger galaxy)", sim::kLeastMapScale,
                                                                 sim::kLargerMapScale)
                                                   : std::string{}))};
    }
    if (b.zoom_cap < 0 || b.zoom_cap > 3) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kZoomCapOffset,
                                std::format("zoom cap {}", outside(b.zoom_cap, 0, 3)))};
    }
    if (b.galaxy_width < 1 || b.galaxy_width > max_width) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kGalaxyWidthOffset,
                                std::format("galaxy width {}", outside(b.galaxy_width, 1, max_width)))};
    }
    if (b.galaxy_height < 1 || b.galaxy_height > max_height) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kGalaxyHeightOffset,
                                std::format("galaxy height {}", outside(b.galaxy_height, 1, max_height)))};
    }
    if (b.nebula_count > sim::kMaxNebulae) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kNebulaCountOffset,
                                std::format("nebula count {}", outside(b.nebula_count, 0, sim::kMaxNebulae)))};
    }
    return b;
}

namespace {

// With several people at the computer: the ships of theirs between two stars that still take orders (#1265).
void mark_open_goals(const SaveFile& save, std::string_view name, sim::GameState& game) {
    constexpr std::size_t kEliminated = 0x24, kControl = 0x28;
    constexpr std::uint8_t kHuman = 100;
    const auto person = [&](std::size_t p) {
        return p < save.players.size() && save.players[p].raw[kControl] == kHuman &&
               save.players[p].raw[kEliminated] == 0;
    };
    int people = 0;
    for (std::size_t p = 0; p < save.players.size(); ++p) {
        people += person(p) ? 1 : 0;
    }
    if (people < 2) {
        return;
    }
    // In transit it is between two stars even where it passes right over one. With a new order (mode 2) nothing says
    // whether it stands at the star of its place or passes it: it counts as standing there.
    const auto between = [&](const sim::Ship& s) {
        const auto at = [&s](const sim::Star& star) { return star.x == s.x && star.y == s.y; };
        return person(s.owner) && (s.mode == 1 || (s.mode == 2 && std::ranges::none_of(game.galaxy.stars, at)));
    };
    if (std::ranges::none_of(game.ships, between)) {
        return;
    }
    auto turn = to_turn_state(save, name);
    if (!turn) {
        return;  // the reader of the turn says why
    }
    show_gone_ships(save, turn->ships);
    show_sold_bases(save, turn->stars);  // only the ships of others are asked for this mark
    std::size_t at = 0;                  // game.ships are the used slots in their order
    for (std::size_t slot = 0; slot < save.ships.size() && at < game.ships.size(); ++slot) {
        if (!counts_on_map(save, slot)) {
            continue;
        }
        sim::Ship& ship = game.ships[at++];
        ship.open_goal = between(ship) && sim::ship_takes_orders(*turn, static_cast<int>(slot));
    }
}

}  // namespace

Expected<sim::GameState, SaveError> to_game_state(const SaveFile& save, std::string_view name) {
    auto block = read_galaxy_block(save, name);
    if (!block) {
        return Unexpected{block.error()};
    }
    if (save.header.colony_slot_high_water > save.colonies.size()) {
        OPENMOO2_LOG_WARN("save", "{}: colony slot high-water mark {} is above the {} slots; ignored", name,
                          save.header.colony_slot_high_water, save.colonies.size());
    }
    if (save.player_count > 0 && block->current_player >= save.player_count) {
        return Unexpected{
            error(SaveErrorCode::count_out_of_range, name, kCurrentPlayerOffset,
                  std::format("current player {}", outside(block->current_player, 0, save.player_count - 1)))};
    }
    sim::GameState g;
    g.layout = sim::layout_for_slots(save.players.size());
    const auto slots = static_cast<std::size_t>(g.layout.slots);
    g.stardate_x10 = full_stardate(save);
    // Event slot 9 is the hyperspace flux; states 2, 4 and 6 mean it is running.
    g.current_player = block->current_player;
    constexpr std::size_t kFluxState = kEventOffset - kTailOffset + std::size_t{9} * 9 + 1;  // event slot 9, its state
    const std::uint8_t flux = kFluxState < save.tail.size() ? save.tail[kFluxState] : std::uint8_t{0};
    g.hyperspace_flux = flux == 2 || flux == 4 || flux == 6;
    g.galaxy.width = block->galaxy_width;
    g.galaxy.height = block->galaxy_height;
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    for (std::size_t i = 0; i < stars; ++i) {
        const Star& s = save.stars[i];
        const std::size_t at = kStarOffset + i * kStarSize;
        if (s.x > block->galaxy_width || s.y > block->galaxy_height) {
            return Unexpected{error(SaveErrorCode::count_out_of_range, name, at + 15,
                                    std::format("star {}: position ({}, {}) outside the {}x{} galaxy", i, s.x, s.y,
                                                block->galaxy_width, block->galaxy_height))};
        }
        if (s.size >= sim::kStarSizes) {
            return Unexpected{error(SaveErrorCode::count_out_of_range, name, at + 0x13,
                                    std::format("star {}: size {}", i, outside(s.size, 0, sim::kStarSizes - 1)))};
        }
        if (s.color >= sim::kStarClasses) {
            return Unexpected{
                error(SaveErrorCode::count_out_of_range, name, at + 0x16,
                      std::format("star {}: spectral class {}", i, outside(s.color, 0, sim::kStarClasses - 1)))};
        }
        // Colonies per empire on the star's orbits, and whether all of them are outposts.
        sim::PerEmpire<std::uint8_t> colonies{};
        sim::PerEmpire<std::uint8_t> outposts_of{};
        std::size_t outposts = 0;
        std::size_t others = 0;
        for (const std::uint16_t planet : s.orbit) {
            if (planet >= save.planets.size() || save.planets[planet].colony >= save.colonies.size()) {
                continue;
            }
            const Colony& colony = save.colonies[save.planets[planet].colony];
            if (colony.used() && g.layout.empire(colony.owner)) {
                ++colonies[colony.owner];
                const bool outpost = colony.raw[kColonyOutpostOffset] != 0;
                ++(outpost ? outposts : others);
                outposts_of[colony.owner] = static_cast<std::uint8_t>(outposts_of[colony.owner] + (outpost ? 1 : 0));
            }
        }
        sim::PerEmpire<std::uint16_t> relocation{};
        for (std::size_t e = 0; e < slots; ++e) {
            relocation[e] = sim::empire_u16(s.raw, kStarRelocationOffset, e);
        }
        sim::Star star{
            .name = s.name,
            .x = s.x,
            .y = s.y,
            .size = s.size,
            .spectral = static_cast<sim::StarClass>(s.color),
            .owner = s.unk20,
            .explored_by = static_cast<sim::EmpireMask>(sim::empire_mask(s.raw, kStarExploredOffset)),
            .wormhole = s.raw[kStarWormholePartnerOffset],
            .colonies = colonies,
            .relocation = relocation,
            .outposts_only = outposts != 0 && others == 0,
            .outposts = outposts_of,
            .gate_first_empires = static_cast<sim::EmpireMask>(sim::empire_mask(s.raw, kStarGateFirstOffset)),
            .gate_second_empires = static_cast<sim::EmpireMask>(sim::empire_mask(s.raw, kStarGateSecondOffset))};
        for (std::size_t n = 0; n < slots; ++n) {
            star.promised_to[n] = sim::empire_u8(s.raw, kStarPromisedToOffset, n);
        }
        g.galaxy.stars.push_back(std::move(star));
    }
    // The empires: what each has met, its scanners, fuel range and allies.
    const std::size_t empires = std::min(save.players.size(), slots);
    for (std::size_t i = 0; i < empires; ++i) {
        const auto& raw = save.players[i].raw;
        sim::EmpireMask known = 0;
        for (std::size_t n = 0; n < slots; ++n) {
            if (sim::empire_u8(raw, kPlayerKnownOffset, n) != 0) {
                known = static_cast<sim::EmpireMask>(known | (1U << n));
            }
        }
        sim::Empire empire{.colour = raw[kPlayerColourOffset], .known = known};
        for (std::size_t k = 0; k < empire.scanner_state.size(); ++k) {
            empire.scanner_state[k] = raw[kPlayerScannerStateOffsets[k]];
        }
        empire.racial_stealth = raw[kPlayerRacialStealthOffset] == 1;
        empire.all_seeing = raw[kPlayerAllSeeingOffset] != 0;
        empire.galactic_lore = raw[kPlayerGalacticLoreOffset] != 0;
        empire.fuel_range =
            static_cast<std::uint16_t>(raw[kPlayerShipRangeOffset] | (raw[kPlayerShipRangeOffset + 1] << 8));
        for (std::size_t n = 0; n < slots; ++n) {
            if (n != i && sim::empire_u8(raw, kPlayerTreatyOffset, n) == kTreatyAlliance) {
                empire.allies = static_cast<sim::EmpireMask>(empire.allies | (1U << n));
            }
        }
        g.empires.push_back(empire);
    }
    // Ships and colonies the map draws or uses for scanner ranges.
    for (std::size_t slot = 0; slot < save.ships.size(); ++slot) {
        if (!counts_on_map(save, slot)) {
            continue;  // free slots and queued ships are not on the map
        }
        const Ship& s = shown_ship(save, slot);
        sim::Ship ship{.owner = s.owner,
                       .mode = s.mode,
                       .star_or_trip = s.star_or_trip,
                       .x = s.x,
                       .y = s.y,
                       .trip_turns_left = s.trip_turns_left};
        ship.slot = static_cast<std::uint16_t>(slot);
        ship.gone = gone_ship(save, slot) != nullptr;
        ship.hull = s.raw[kShipHullOffset];
        ship.kind = s.raw[kShipKindOffset];
        ship.name = s.name;
        ship.parsecs = s.raw[kShipParsecsOffset];
        ship.raids =
            slot < save.campaign_marks.ships.size() && (save.campaign_marks.ships[slot] & sim::kShipRaidBit) != 0;
        for (std::size_t k = 0; k < sim::kSpecialBytes; ++k) {
            ship.specials[k] = s.raw[kShipSpecialsOffset + k];
            ship.damaged[k] = s.raw[kShipDamagedSpecialsOffset + k];
        }
        g.ships.push_back(ship);
    }
    mark_open_goals(save, name, g);
    for (const Colony& c : save.colonies) {
        if (!c.used() || c.planet >= save.planets.size()) {
            continue;
        }
        // Range buildings of the scanner rule: building ids 40, 8 and 41 add 2, 4 and 6 parsecs.
        const auto built = [&c](std::size_t id) { return c.raw[kColonyBuildingOffset + id] != 0; };
        const auto bonus = static_cast<std::uint8_t>((built(40) ? 2 : 0) + (built(8) ? 4 : 0) + (built(41) ? 6 : 0));
        g.colonies.push_back({.owner = c.owner,
                              .star = save.planets[c.planet].star,
                              .range_bonus = bonus,
                              .outpost = c.raw[kColonyOutpostOffset] != 0});
    }
    // Nebulae: an unknown kind is refused, a place outside the galaxy only warned about.
    for (std::size_t i = 0; i < block->nebula_count; ++i) {
        const NebulaRecord& n = block->nebulae[i];
        if (n.kind >= sim::kNebulaKinds) {
            return Unexpected{error(SaveErrorCode::count_out_of_range, name, kNebulaOffset + i * kNebulaRecordSize + 4,
                                    std::format("nebula {}: kind {}", i, outside(n.kind, 0, sim::kNebulaKinds - 1)))};
        }
        if (n.x > block->galaxy_width || n.y > block->galaxy_height) {
            OPENMOO2_LOG_WARN("save", "{}: nebula {} at ({}, {}) lies outside the {}x{} galaxy", name, i, n.x, n.y,
                              block->galaxy_width, block->galaxy_height);
        }
        g.galaxy.nebulae.push_back({.x = n.x, .y = n.y, .kind = n.kind});
    }
    // Links the galaxy map does not read (star -> planet -> colony): damage there is only a warning.
    Dangling bad_orbit;
    Dangling bad_planet_star;
    Dangling bad_colony;
    for (std::size_t i = 0; i < stars; ++i) {
        for (const std::uint16_t number : save.stars[i].orbit) {
            if (number == 0xFFFF) {
                continue;
            }
            if (number >= save.planet_count) {
                bad_orbit.add(std::format("star {} lists planet {} ({})", i, number,
                                          outside(number, 0, static_cast<std::int64_t>(save.planet_count) - 1)));
            } else if (save.planets[number].star != i) {
                bad_planet_star.add(std::format("star {} lists planet {}, which belongs to star {}", i, number,
                                                save.planets[number].star));
            }
        }
    }
    for (std::size_t i = 0; i < save.planet_count && i < save.planets.size(); ++i) {
        const std::uint16_t colony = save.planets[i].colony;
        if (colony != 0xFFFF && (colony >= save.colonies.size() || !save.colonies[colony].used())) {
            bad_colony.add(std::format("planet {} points to colony {} ({})", i, colony,
                                       colony >= save.colonies.size()
                                           ? outside(colony, 0, static_cast<std::int64_t>(save.colonies.size()) - 1)
                                           : std::string{"slot not in use"}));
        }
    }
    bad_orbit.report(name, "star orbit entries point past the planet table");
    bad_planet_star.report(name, "planets listed by a star belong to another star");
    bad_colony.report(name, "planets point to a missing colony");
    OPENMOO2_LOG_TRACE("save", "{}: galaxy {}x{}, {} stars, {} empires, {} ships on the map, {} colonies, {} nebulae",
                       log::untrusted(name), g.galaxy.width, g.galaxy.height, g.galaxy.stars.size(), g.empires.size(),
                       g.ships.size(), g.colonies.size(), g.galaxy.nebulae.size());
    return g;
}

std::optional<SaveError> apply_game_state(SaveFile& save, const sim::GameState& state, std::string_view name) {
    // Check the sizes first: nothing is written unless everything fits.
    const auto range_error = [&](std::uint64_t offset, const std::string& detail) {
        return error(SaveErrorCode::value_out_of_range, name, offset, detail);
    };
    const auto& g = state.galaxy;
    if (g.stars.size() > save.stars.size()) {
        return range_error(kStarCountOffset,
                           std::format("{} stars do not fit the {} star slots", g.stars.size(), save.stars.size()));
    }
    if (g.nebulae.size() > sim::kMaxNebulae) {
        return range_error(kNebulaCountOffset, std::format("{} nebulae do not fit the {} nebula slots",
                                                           g.nebulae.size(), sim::kMaxNebulae));
    }
    if (state.empires.size() > save.players.size()) {
        return range_error(kPlayerCountOffset, std::format("{} empires do not fit the {} player records",
                                                           state.empires.size(), save.players.size()));
    }
    for (std::size_t i = 0; i < g.stars.size(); ++i) {
        // A name that fills its whole field in the file stays as it is; only a new one has to leave room for the end.
        if (g.stars[i].name.size() > 14 && g.stars[i].name != save.stars[i].name) {
            return range_error(kStarOffset + i * kStarSize,
                               std::format("star {}: name '{}' has {} characters, a star name holds at most 14", i,
                                           g.stars[i].name, g.stars[i].name.size()));
        }
    }
    // Work on a copy so that an error from the field writes leaves `save` as it was.
    SaveFile out = save;
    const auto put = [&](std::string_view region, std::size_t index, std::string_view field,
                         std::int64_t value) -> std::optional<SaveError> {
        return set_field(out, region, index, field, value, name);
    };
    for (std::size_t i = 0; i < g.stars.size(); ++i) {
        const sim::Star& s = g.stars[i];
        Star& rec = out.stars[i];
        rec.name = s.name;
        rec.x = s.x;
        rec.y = s.y;
        rec.size = s.size;
        rec.color = static_cast<std::uint8_t>(s.spectral);
        rec.unk20 = s.owner;
        sim::set_empire_mask(rec.raw, kStarExploredOffset, s.explored_by);
    }
    out.star_count = static_cast<std::uint16_t>(g.stars.size());
    set_full_stardate(out, state.stardate_x10);
    const auto slots = static_cast<std::size_t>(sim::layout_for_slots(save.players.size()).slots);
    for (std::size_t i = 0; i < state.empires.size(); ++i) {
        auto& raw = out.players[i].raw;
        raw[kPlayerColourOffset] = state.empires[i].colour;
        for (std::size_t n = 0; n < slots; ++n) {
            const bool known = (state.empires[i].known >> n) & 1U;
            if ((sim::empire_u8(raw, kPlayerKnownOffset, n) != 0) != known) {
                sim::set_empire_u8(raw, kPlayerKnownOffset, n, known ? 1 : 0);
            }
        }
    }
    for (const auto& [field, value] :
         {std::pair<std::string_view, std::int64_t>{"current_player", state.current_player},
          {"galaxy_width", g.width},
          {"galaxy_height", g.height},
          {"nebula_count", static_cast<std::int64_t>(g.nebulae.size())}}) {
        if (auto failure = put("galaxy", 0, field, value)) {
            return failure;
        }
    }
    for (std::size_t i = 0; i < g.nebulae.size(); ++i) {
        for (const auto& [suffix, value] : {std::pair<std::string_view, std::int64_t>{"x", g.nebulae[i].x},
                                            {"y", g.nebulae[i].y},
                                            {"kind", g.nebulae[i].kind}}) {
            if (auto failure = put("galaxy", 0, std::format("nebula{}_{}", i, suffix), value)) {
                return failure;
            }
        }
    }
    save = std::move(out);
    OPENMOO2_LOG_DEBUG("save", "{}: map state written into the save: {} stars, {} empires, {} nebulae, stardate {}",
                       log::untrusted(name), g.stars.size(), state.empires.size(), g.nebulae.size(),
                       state.stardate_x10);
    return std::nullopt;
}

}  // namespace openmoo2::save
