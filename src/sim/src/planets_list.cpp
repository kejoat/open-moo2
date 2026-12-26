// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets list's rules on its view (planets_list_view.hpp): filters, the three sort orders and the ship that would
// be sent to a planet.
#include <algorithm>
#include <utility>

#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/sim/watcom_qsort.hpp"

namespace openmoo2::sim {
namespace {

// The record keys of the three sort buttons (docs/re/planets-list.md "Sorting").
int sort_key(const PlanetsListPlanet& p, PlanetsSort sort) noexcept {
    switch (sort) {
        case PlanetsSort::climate:
            return p.climate;
        case PlanetsSort::minerals:
            return p.minerals;
        case PlanetsSort::size:
            return p.max_population;
    }
    return 0;
}

}  // namespace

void offer_fast_ships(PlanetsListView& view) noexcept {
    view.hyperspace_flux = view.hyperspace_flux && !view.flies_through_flux;
}

// Index of the ship of that kind with the smallest travel cost to the star, -1 none.
std::int32_t nearest_ship(const PlanetsListView& view, std::uint8_t kind, std::size_t star,
                          std::int32_t planet) noexcept {
    std::int32_t best = -1;
    std::int32_t best_cost = 0;
    for (std::size_t i = 0; i < view.ships.size(); ++i) {
        const PlanetsListShip& ship = view.ships[i];
        if (ship.kind != kind || ship.passed_over || star >= ship.eta.size() || ship.eta[star] == 255) {
            continue;
        }
        const std::int32_t cost = ship.eta[star] + ship.weight;
        // Equal cost: the ship that already has the colonise order for this planet wins (observed, three variants).
        const bool tie_ordered = best >= 0 && cost == best_cost && planet >= 0 && ship.colonise_planet == planet &&
                                 view.ships[static_cast<std::size_t>(best)].colonise_planet != planet;
        if (best < 0 || cost < best_cost || tie_ordered) {
            best = static_cast<std::int32_t>(i);
            best_cost = cost;
        }
    }
    return best;
}

// The label of who guards the planet, empty when nobody does.
std::string_view planet_guard(const PlanetsListView& view, std::uint16_t star, std::uint16_t planet) noexcept {
    for (const PlanetsListPlanet& p : view.planets) {
        if (p.star == star && p.planet == planet) {
            return p.guarded ? std::string_view{p.colony_label} : std::string_view{};
        }
    }
    return {};
}

// Whether a ship of that kind gets there, and whether only a black hole stops it.
bool star_reachable(const PlanetsListView& view, std::uint8_t kind, std::size_t star) noexcept {
    return std::ranges::any_of(view.ships, [&](const PlanetsListShip& ship) {
        return ship.kind == kind && star < ship.eta.size() && ship.eta[star] != 255;
    });
}

bool star_blocked_by_black_hole(const PlanetsListView& view, std::uint8_t kind, std::size_t star) noexcept {
    if (star_reachable(view, kind, star)) {
        return false;
    }
    for (const PlanetsListShip& ship : view.ships) {
        if (ship.kind == kind && star < ship.blocked.size() && ship.blocked[star] != 0) {
            return true;
        }
    }
    return false;
}

// The switched-on filters all hold.
bool planet_passes(const PlanetsListPlanet& planet, const PlanetsFilters& filters) noexcept {
    if (filters.in_range && !planet.in_range) {
        return false;
    }
    if (filters.normal_gravity && planet.gravity_penalty > 0) {
        return false;
    }
    if (filters.no_enemy && planet.enemy_present) {
        return false;
    }
    if (filters.non_hostile && planet.food == 0) {
        return false;
    }
    if (filters.mineral_rich && planet.richness <= 1) {
        return false;
    }
    return true;
}

// Sorts with the original's unstable qsort, the larger key first.
void PlanetsListOrder::resort(const PlanetsListView& view, PlanetsSort sort) {
    watcom_qsort(order, [&](std::size_t a, std::size_t b) {
        return sort_key(view.planets[b], sort) - sort_key(view.planets[a], sort);
    });
}

// Filters the list anew; false when nothing changes.
bool PlanetsListOrder::refilter(const PlanetsListView& view, const PlanetsFilters& filters, PlanetsSort sort) {
    std::vector<std::size_t> next;
    // one record per planet slot: 360 in the original, more in a larger Remake galaxy (#163)
    const std::size_t capacity = std::max(kPlanetsListCapacity, view.planets.size());
    for (std::size_t i = 0; i < view.planets.size() && next.size() < capacity; ++i) {
        if (planet_passes(view.planets[i], filters)) {
            next.push_back(i);
        }
    }
    // The original keeps the list (and its order) when the count is unchanged; there that means the same planets. After
    // a founding from the list (Remake, #313) it need not.
    if (next.size() == order.size() && std::ranges::is_permutation(next, order)) {
        return false;
    }
    order = std::move(next);
    resort(view, sort);
    return true;
}

}  // namespace openmoo2::sim
