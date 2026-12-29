// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet panel of the galaxy map: one fleet's ships, its course and which order buttons are lit.
#include "openmoo2/save/fleet_panel.hpp"

#include <algorithm>
#include <format>
#include <optional>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kInTransit = 1;  // ship modes
constexpr std::uint8_t kOrdered = 2;
constexpr std::uint8_t kColonyShip = 1;
constexpr std::uint8_t kTransport = 2;
constexpr std::uint8_t kOutpostShip = 4;
constexpr std::uint8_t kPlanetKindPlanet = 3;
constexpr std::uint16_t kNoColony = 0xFFFF;
constexpr int kTripBase = 500, kOrderBase = 1000;  // + star: the goal of a ship on its way or ordered

bool has_kind(const std::vector<sim::FleetsShip>& ships, std::uint8_t kind) {
    return std::ranges::any_of(ships, [&](const sim::FleetsShip& s) { return s.kind == kind; });
}

// The one empire that may settle at the star now (the turn's controller pass): the original's test of the two buttons.
constexpr std::size_t kStarControllerOffset = 0x37;
constexpr std::size_t kColonyOutpostByte = 6;
constexpr std::size_t kStarHoldOffset = 0x36;    // bit per empire: its warships there hold their fire
constexpr std::size_t kStarPortalOffset = 0x40;  // bit per empire: it has the portal to the extra star there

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

// The empire has a colony or outpost on a body of the star.
bool has_colony_of(const SaveFile& save, const Star& star, sim::PlayerId player) {
    return std::ranges::any_of(star.orbit, [&](std::uint16_t number) {
        const std::uint16_t colony = number < save.planets.size() ? save.planets[number].colony : kNoColony;
        return colony < save.colonies.size() && save.colonies[colony].owner == player;
    });
}

// ENGAGE, the transport button and the attack through the portal (docs/re/fleet-panel.md "Buttons").
void light_war_buttons(sim::FleetPanelView& v, const SaveFile& save, std::uint16_t at) {
    if (!v.own() || v.first_mode == 1 || at >= save.stars.size() || v.ships.empty()) {
        return;
    }
    const Star& star = save.stars[at];
    const auto mine = [&](std::size_t offset) { return sim::empire_mask_has(star.raw, offset, v.viewer); };
    constexpr std::uint8_t kWarship = 0;
    v.engage = mine(kStarHoldOffset) && has_kind(v.ships, kWarship);
    v.transport = v.star != sim::kNoStar && has_kind(v.ships, kTransport) && has_colony_of(save, star, v.viewer);
    // The attack looks at the fleet's first ship in table order: a warship that is not on its way there already.
    const sim::FleetsShip& head = *std::ranges::min_element(v.ships, {}, &sim::FleetsShip::slot);
    v.attack = mine(kStarPortalOffset) && head.kind == kWarship && head.slot < save.ships.size() &&
               save.ships[head.slot].star_or_trip != kOrderBase + save.star_count;
}

// The panel of fleet icon `icon`: owner, ships, where the first ship stands or goes, the buttons.
sim::FleetPanelView make_view(const SaveFile& save, const sim::FleetsView& fleets, std::size_t icon) {
    const sim::FleetSight& sight = fleets.icons[icon];
    sim::FleetPanelView v;
    v.viewer = fleets.viewer;
    v.owner = sight.owner;
    v.layout = sim::layout_for_slots(save.players.size());
    v.colour = sight.picture;
    v.ships = fleets.ships[icon];
    if (v.layout.empire(sight.owner) && sight.owner < save.players.size()) {
        v.race_name = save.players[sight.owner].race;
    }
    v.head_name = sight.head_name;
    // The view shows a foreign ship with orders in orbit (ViewOptions::orders_of_others_hidden): so does its box.
    // One that is gone for its owner stands there as before.
    const Ship* head = !v.ships.empty() && v.ships.front().slot < save.ships.size()
                           ? &shown_ship(save, v.ships.front().slot)
                           : nullptr;
    const bool hidden_orders = !v.own() && sight.star != sim::kNoStar && sight.spot != sim::FleetSpot::star_ordered &&
                               head != nullptr && head->mode == kOrdered;
    if (hidden_orders) {
        v.first_mode = 0;
        v.star = sight.star;
    } else if (sight.goal_hidden) {
        v.first_mode = kInTransit;
        v.goal_hidden = true;
        v.takes_orders = false;
    } else if (head != nullptr) {
        const Ship& first = *head;
        v.first_mode = first.mode;
        // An order held back between the seats can give this viewer other turns than the ship's own (#2099, #2114).
        // One that is gone for its owner keeps those of its old record.
        const std::size_t slot = v.ships.front().slot;
        v.transit_eta = head == &save.ships[slot] ? shown_turns(save, slot, v.viewer) : first.trip_turns_left;
        if (first.mode == kInTransit) {
            const auto state = to_turn_state(save, "fleet panel");
            v.takes_orders = state && sim::ship_takes_orders(*state, v.ships.front().slot);
        }
        const int goal = first.star_or_trip - (first.mode == kInTransit ? kTripBase : kOrderBase);
        if ((first.mode == kInTransit || first.mode == kOrdered) && goal >= 0 && goal <= save.star_count) {
            v.to_extra_star = goal == save.star_count;
            v.transit_star = v.to_extra_star ? sim::kNoStar : static_cast<std::uint16_t>(goal);
        }
        if (first.mode == 0 && first.star_or_trip < save.star_count) {
            v.star = first.star_or_trip;
        }
    }
    const bool ordered = v.first_mode == kOrdered;
    // The invaders' home has no star of its own: the original reads the empty record behind the last star, whose zeros
    // mean empire 0 and planet 0.
    const std::size_t goal = !ordered ? v.star : v.to_extra_star ? save.star_count : v.transit_star;
    if (v.own() && goal != sim::kNoStar && goal < save.stars.size()) {
        const Star& star = save.stars[goal];
        const bool mine = star.raw[kStarControllerOffset] == v.viewer;
        (ordered ? v.ordered_colonize : v.colonize) =
            mine && has_kind(v.ships, kColonyShip) && has_target(save, star, false);
        (ordered ? v.ordered_outpost : v.outpost) =
            mine && has_kind(v.ships, kOutpostShip) && has_target(save, star, true);
    }
    light_war_buttons(v, save, sight.star);
    OPENMOO2_LOG_TRACE("save", "fleet panel: icon {} of owner {}, {} ships, colonize {} outpost {} engage {} attack {}",
                       icon, v.owner, v.ships.size(), v.colonize, v.outpost, v.engage, v.attack);
    return v;
}

}  // namespace

Expected<sim::FleetPanelView, SaveError> to_fleet_panel_view(const SaveFile& save, sim::PlayerId viewer,
                                                             std::size_t icon, std::string_view name,
                                                             const sim::ViewOptions& options) {
    auto fleets = to_fleets_view(save, viewer, name, options);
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
                                                                            std::uint16_t slot, std::string_view name,
                                                                            const sim::ViewOptions& options) {
    auto fleets = to_fleets_view(save, viewer, name, options);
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
