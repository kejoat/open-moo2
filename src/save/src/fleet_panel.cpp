// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/fleet_panel.hpp"

#include <algorithm>
#include <format>
#include <optional>

#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kColonyShip = 1;
constexpr std::uint8_t kOutpostShip = 4;
constexpr std::uint8_t kPlanetKindPlanet = 3;
constexpr std::uint16_t kNoColony = 0xFFFF;
constexpr std::uint8_t kEmpireLimit = 9;  // owners below 9 are empires with a race name

bool has_kind(const std::vector<sim::FleetsShip>& ships, std::uint8_t kind) {
    return std::ranges::any_of(ships, [&](const sim::FleetsShip& s) { return s.kind == kind; });
}

// Whether the viewer has a colony on a planet of the star (the original's "own star" test of the colonise buttons).
bool viewer_has_colony_at(const SaveFile& save, const Star& star, sim::PlayerId viewer) {
    for (const std::uint16_t number : star.orbit) {
        if (number >= save.planets.size()) {
            continue;
        }
        const std::uint16_t colony = save.planets[number].colony;
        if (colony != kNoColony && colony < save.colonies.size() && save.colonies[colony].used() &&
            save.colonies[colony].owner == viewer) {
            return true;
        }
    }
    return false;
}

// A planet of the star nobody lives on (hypothesis for the original's colonisable test, docs/re/fleet-panel.md).
bool has_free_planet(const SaveFile& save, const Star& star) {
    for (const std::uint16_t number : star.orbit) {
        if (number >= save.planets.size()) {
            continue;
        }
        const Planet& p = save.planets[number];
        if (p.kind == kPlanetKindPlanet &&
            (p.colony == kNoColony || p.colony >= save.colonies.size() || !save.colonies[p.colony].used())) {
            return true;
        }
    }
    return false;
}

sim::FleetPanelView make_view(const SaveFile& save, const sim::FleetsView& fleets, std::size_t icon) {
    const sim::FleetSight& sight = fleets.icons[icon];
    sim::FleetPanelView v;
    v.viewer = fleets.viewer;
    v.owner = sight.owner;
    v.ships = fleets.ships[icon];
    if (sight.owner < kEmpireLimit && sight.owner < save.players.size()) {
        v.race_name = save.players[sight.owner].race;
    }
    v.head_name = sight.head_name;
    if (!v.ships.empty() && v.ships.front().slot < save.ships.size()) {
        const Ship& first = save.ships[v.ships.front().slot];
        v.first_mode = first.mode;
        v.transit_eta = first.trip_turns_left;
        if (first.mode == 1 && first.star_or_trip >= 500 && first.star_or_trip - 500 < save.star_count) {
            v.transit_star = static_cast<std::uint16_t>(first.star_or_trip - 500);
        }
        if (first.mode == 0 && first.star_or_trip < save.star_count) {
            v.star = first.star_or_trip;
        }
    }
    if (v.own() && v.star != sim::kNoStar && v.star < save.stars.size()) {
        const Star& star = save.stars[v.star];
        const bool mine = viewer_has_colony_at(save, star, v.viewer);
        v.colonize = mine && has_kind(v.ships, kColonyShip) && has_free_planet(save, star);
        v.outpost = mine && has_kind(v.ships, kOutpostShip) && has_free_planet(save, star);
    }
    return v;
}

}  // namespace

Expected<sim::FleetPanelView, SaveError> to_fleet_panel_view(const SaveFile& save, sim::PlayerId viewer,
                                                             std::size_t icon, std::string_view name) {
    auto fleets = to_fleets_view(save, viewer, name);
    if (!fleets) {
        return Unexpected{fleets.error()};
    }
    if (icon >= fleets->icons.size()) {
        return Unexpected{SaveError{
            .code = SaveErrorCode::count_out_of_range,
            .file = std::string{name},
            .offset = 0,
            .message = std::format("{}: fleet icon {} outside the {} icons", name, icon, fleets->icons.size())}};
    }
    return make_view(save, *fleets, icon);
}

Expected<std::optional<sim::FleetPanelView>, SaveError> fleet_panel_of_ship(const SaveFile& save, sim::PlayerId viewer,
                                                                            std::uint16_t slot, std::string_view name) {
    auto fleets = to_fleets_view(save, viewer, name);
    if (!fleets) {
        return Unexpected{fleets.error()};
    }
    for (std::size_t i = 0; i < fleets->icons.size(); ++i) {
        const auto& ships = fleets->ships[i];
        if (std::ranges::any_of(ships, [&](const sim::FleetsShip& s) { return s.slot == slot; })) {
            return std::optional<sim::FleetPanelView>{make_view(save, *fleets, i)};
        }
    }
    return std::optional<sim::FleetPanelView>{};
}

}  // namespace openmoo2::save
