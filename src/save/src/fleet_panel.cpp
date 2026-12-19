// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/fleet_panel.hpp"

#include <algorithm>
#include <format>
#include <optional>

#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kInTransit = 1;  // ship modes
constexpr std::uint8_t kOrdered = 2;
constexpr std::uint8_t kColonyShip = 1;
constexpr std::uint8_t kOutpostShip = 4;
constexpr std::uint8_t kPlanetKindPlanet = 3;
constexpr std::uint16_t kNoColony = 0xFFFF;
constexpr std::uint8_t kEmpireLimit = 9;  // owners below 9 are empires with a race name

bool has_kind(const std::vector<sim::FleetsShip>& ships, std::uint8_t kind) {
    return std::ranges::any_of(ships, [&](const sim::FleetsShip& s) { return s.kind == kind; });
}

// The one empire that may settle at the star now (the turn's controller pass): the original's test of the two buttons.
constexpr std::size_t kStarControllerOffset = 0x37;
constexpr std::size_t kColonyOutpostByte = 6;

// A body of the star a new outpost (any kind of body) or colony (a planet, also under an outpost) can go to.
bool has_target(const SaveFile& save, const Star& star, bool outpost) {
    return std::ranges::any_of(star.orbit, [&](std::uint16_t number) {
        if (number >= save.planets.size()) {
            return false;
        }
        const Planet& p = save.planets[number];
        if (p.colony == kNoColony) {
            return outpost || p.kind == kPlanetKindPlanet;
        }
        return !outpost && p.kind == kPlanetKindPlanet && p.colony < save.colonies.size() &&
               save.colonies[p.colony].raw[kColonyOutpostByte] != 0;
    });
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
        if (first.mode == kInTransit) {
            const auto state = to_turn_state(save, "fleet panel");
            v.takes_orders = state && sim::ship_takes_orders(*state, v.ships.front().slot);
        }
        const int base = first.mode == kInTransit ? 500 : (first.mode == kOrdered ? 1000 : -1);
        if (base > 0 && first.star_or_trip >= base && first.star_or_trip - base < save.star_count) {
            v.transit_star = static_cast<std::uint16_t>(first.star_or_trip - base);
        }
        if (first.mode == 0 && first.star_or_trip < save.star_count) {
            v.star = first.star_or_trip;
        }
    }
    if (v.own() && v.star != sim::kNoStar && v.star < save.stars.size()) {
        const Star& star = save.stars[v.star];
        const bool mine = star.raw[kStarControllerOffset] == v.viewer;
        v.colonize = mine && has_kind(v.ships, kColonyShip) && has_target(save, star, false);
        v.outpost = mine && has_kind(v.ships, kOutpostShip) && has_target(save, star, true);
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
