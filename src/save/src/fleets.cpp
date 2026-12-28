// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen's view of a save (ship stacks, star map, officers) and the mapping between fleets and ship slots.
#include "openmoo2/save/fleets.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kBlackHole = 6;
constexpr std::uint8_t kBrownStar = 5;
constexpr std::uint8_t kLastOrbitMode = 2;        // ship modes 0..2 are on the map
constexpr std::size_t kLeaderTimerOffset = 0x37;  // leader: turns until it arrives
constexpr std::size_t kRelocationOffset = 0x54;   // star: u16 per empire, the star its new ships go to

// The small star map's stars (the same markers as the planets list: docs/re/planets-list.md "Star map").
std::vector<sim::PlanetsMapStar> map_stars(const SaveFile& save, sim::PlayerId viewer, bool all_seeing, MapShift shift,
                                           const sim::ViewOptions& options) {
    std::vector<sim::PlanetsMapStar> out;
    const std::size_t count = std::min<std::size_t>(save.star_count, save.stars.size());
    for (std::size_t s = 0; s < count; ++s) {
        const Star& star = save.stars[s];
        sim::PlanetsMapStar mark;
        mark.x = static_cast<std::uint16_t>(star.x + shift.x);
        mark.y = static_cast<std::uint16_t>(star.y + shift.y);
        mark.name = star.name;
        mark.explored = sim::empire_mask_has(star.raw, kStarExploredOffset, viewer) || all_seeing;
        mark.black_hole = star.color == kBlackHole;
        const int home = star_mark(save, star, viewer, all_seeing);
        const std::uint8_t owner = static_cast<std::uint8_t>(home);
        const bool has_home = home >= 0 && owner < save.players.size();
        if (has_home) {
            mark.home_colour = static_cast<std::int8_t>(save.players[owner].raw[kPlayerColourOffset]);
        }
        if (star.color == kBlackHole) {
            mark.marker = 10;
        } else if (star.color == kBrownStar && !(has_home && options.owners_at_brown_stars)) {
            mark.marker = 8;
        } else if (has_home) {
            mark.marker = sim::colour_picture(save.players[owner].raw[kPlayerColourOffset]);
        }
        out.push_back(mark);
    }
    return out;
}

// What the name line and the relocation lines need to know about each star. `marks` are the map's stars.
std::vector<sim::FleetsStar> star_facts(const SaveFile& save, sim::PlayerId viewer,
                                        const std::vector<sim::PlanetsMapStar>& marks) {
    std::vector<sim::FleetsStar> out;
    for (std::size_t s = 0; s < marks.size(); ++s) {
        const auto& raw = save.stars[s].raw;
        sim::FleetsStar fact;
        fact.explored = sim::empire_mask_has(raw, kStarExploredOffset, viewer);
        fact.known = star_name_known(save, viewer, s);
        const auto goal = static_cast<std::int16_t>(sim::empire_u16(raw, kRelocationOffset, viewer));
        if (goal >= 0 && static_cast<std::size_t>(goal) < marks.size()) {
            fact.relocate_to = goal;
        }
        const std::size_t leader = kLeaderOffset - kStarGapOffset +
                                   std::size_t{sim::empire_u8(raw, kStarLeaderOffset, viewer)} * kLeaderRecordSize;
        if (sim::empire_u8(raw, kStarLeaderOffset, viewer) < kLeaderCount &&
            leader + kLeaderRecordSize <= save.star_gap.size()) {
            for (std::size_t k = 0; k < kLeaderNameLength && save.star_gap[leader + k] != 0; ++k) {
                fact.leader.push_back(static_cast<char>(save.star_gap[leader + k]));
            }
            fact.leader_eta = static_cast<std::int8_t>(save.star_gap[leader + kLeaderTimerOffset]);
        }
        out.push_back(std::move(fact));
    }
    return out;
}

// The first weapon slot is filled: the original's list of weapons ends at the first empty one.
bool has_weapon(const Ship& ship) {
    constexpr std::size_t kFirstWeapon = 0x1C;  // s16 weapon, u8 count
    return (ship.raw[kFirstWeapon + 1] & 0x80U) == 0 && ship.raw[kFirstWeapon + 2] != 0;
}

}  // namespace

// The owner mark the original stores in star byte +0x14 whenever it redraws its icons: the viewer when it has a colony
// on a planet of the star, else the visible empire with the most colonies there (lowest number on a tie), else none
// (docs/re/labels.csv star_mark). The mark in the file is only what was stored at the last turn.
int star_mark(const SaveFile& save, const Star& star, sim::PlayerId viewer, bool all_seeing) {
    sim::PerEmpire<int> counts{};
    for (const std::uint16_t number : star.orbit) {
        if (number == 0xFFFFU || number >= save.planets.size()) {
            continue;
        }
        const std::uint16_t colony = save.planets[number].colony;
        if (colony == 0xFFFFU || colony >= save.colonies.size() || !save.colonies[colony].used()) {
            continue;
        }
        const std::uint8_t owner = save.colonies[colony].owner;
        const bool visible = all_seeing || owner == viewer ||
                             (owner < save.players[viewer].raw.size() &&
                              sim::empire_u8(save.players[viewer].raw, kPlayerKnownOffset, owner) != 0);
        if (owner < counts.size() && visible) {
            ++counts[owner];
        }
    }
    if (counts[viewer] > 0) {
        return viewer;
    }
    int best = -1;
    for (std::size_t e = 0; e < counts.size(); ++e) {
        if (counts[e] > 0 && (best < 0 || counts[e] > counts[static_cast<std::size_t>(best)])) {
            best = static_cast<int>(e);
        }
    }
    return best;
}

bool star_name_known(const SaveFile& save, sim::PlayerId viewer, std::size_t star) {
    if (viewer >= save.players.size() || star >= save.stars.size()) {
        return false;
    }
    return sim::empire_sees_all(save.players[viewer].raw) ||
           sim::empire_mask_has(save.stars[star].raw, kStarExploredOffset, viewer) ||
           star_mark(save, save.stars[star], viewer, false) >= 0;
}

Expected<sim::FleetsView, SaveError> to_fleets_view(const SaveFile& save, sim::PlayerId viewer, std::string_view name,
                                                    const sim::ViewOptions& options) {
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::count_out_of_range,
                      .file = std::string{name},
                      .offset = kPlayerCountOffset,
                      .message = std::format("{}: viewer {} outside the {} players", name, viewer, save.player_count)}};
    }
    auto game = to_game_state(save, name);
    if (!game) {
        return Unexpected{game.error()};
    }
    auto block = read_galaxy_block(save, name);
    if (!block) {
        return Unexpected{block.error()};
    }
    // Stars and names first, then the ships of every icon the viewer sees.
    const sim::GalaxyView seen = sim::galaxy_view(*game, viewer, options);
    const Player& me = save.players[viewer];
    // A lore officer shows the owners as the race pick does (seen in the original, #675).
    const bool all_seeing = sim::empire_sees_all(me.raw);

    sim::FleetsView out;
    out.viewer = viewer;
    out.map_scale = block->whole_galaxy_scale;
    const MapShift shift = small_map_shift(*block);
    out.stars = map_stars(save, viewer, all_seeing, shift, options);
    out.star_facts = star_facts(save, viewer, out.stars);
    for (std::size_t p = 0; p < save.players.size() && p < save.player_count; ++p) {
        out.race_names.push_back(save.players[p].race);
    }
    out.icons = seen.fleets;
    for (sim::FleetSight& icon : out.icons) {
        icon.x = static_cast<decltype(icon.x)>(icon.x + shift.x);
        icon.y = static_cast<decltype(icon.y)>(icon.y + shift.y);
    }

    // The save ships that `GameState::ships` holds, in the same order.
    std::vector<const Ship*> on_map;
    std::vector<std::uint16_t> slots;
    for (std::size_t k = 0; k < save.ships.size(); ++k) {
        if (counts_on_map(save, k)) {
            on_map.push_back(&shown_ship(save, k));
            slots.push_back(static_cast<std::uint16_t>(k));
        }
    }
    for (const sim::FleetSight& icon : out.icons) {
        std::vector<sim::FleetsShip> ships;
        for (const std::uint16_t member : icon.members) {
            if (member >= on_map.size()) {
                continue;
            }
            const Ship& s = *on_map[member];
            sim::FleetsShip ship;
            ship.slot = slots[member];
            ship.owner = s.owner;
            const std::uint8_t builder = s.raw[kShipBuilderOffset];  // its pictures, in the owner's colours
            ship.colour = builder < save.players.size() && sim::layout_for_slots(save.players.size()).empire(builder)
                              ? sim::colour_picture(save.players[builder].raw[kPlayerColourOffset])
                              : std::uint8_t{8};
            ship.picture = s.raw[kShipPictureOffset];
            ship.hull = s.raw[kShipHullOffset];
            ship.name = s.name;
            ship.kind = s.raw[kShipKindOffset];
            ship.armed = ship.kind == 0 && has_weapon(s);
            ships.push_back(ship);
        }
        sim::sort_fleet_ships(ships);
        out.ships.push_back(std::move(ships));
    }
    out.own_ships = static_cast<std::uint16_t>(std::ranges::count_if(
        save.ships, [&](const Ship& s) { return s.owner == viewer && s.mode <= kLastOrbitMode; }));
    // The officers button: any ship officer of the viewer who has not left.
    for (std::size_t i = 0; i < kLeaderCount; ++i) {
        const std::size_t at = kLeaderOffset - kStarGapOffset + i * kLeaderRecordSize;
        if (at + kLeaderRecordSize > save.star_gap.size()) {
            break;
        }
        if (save.star_gap[at + kLeaderOwnerOffset] == viewer &&
            static_cast<std::int8_t>(save.star_gap[at + kLeaderStatusOffset]) >= 0) {
            out.officers = true;
            break;
        }
    }
    OPENMOO2_LOG_TRACE("save", "fleets of empire {}: {} icons, {} own ships, officers {}", viewer, out.icons.size(),
                       out.own_ships, out.officers);
    return out;
}

std::optional<std::size_t> fleet_of_slot(const SaveFile& save, const sim::GalaxyView& view, std::uint16_t slot) {
    if (!counts_on_map(save, slot)) {
        return std::nullopt;
    }
    std::size_t before = 0;
    for (std::size_t k = 0; k < slot; ++k) {
        before += counts_on_map(save, k) ? std::size_t{1} : std::size_t{0};
    }
    return sim::fleet_of_ship(view, static_cast<std::uint16_t>(before));
}

std::optional<std::uint16_t> slot_of_fleet(const SaveFile& save, const sim::FleetSight& fleet) {
    if (fleet.members.empty()) {
        return std::nullopt;
    }
    std::size_t left = fleet.members.front();
    for (std::size_t slot = 0; slot < save.ships.size(); ++slot) {
        if (counts_on_map(save, slot) && left-- == 0) {
            return static_cast<std::uint16_t>(slot);
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::save
