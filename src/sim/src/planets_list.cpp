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

void PlanetsListOrder::resort(const PlanetsListView& view, PlanetsSort sort) {
    watcom_qsort(order, [&](std::size_t a, std::size_t b) {
        return sort_key(view.planets[b], sort) - sort_key(view.planets[a], sort);
    });
}

bool PlanetsListOrder::refilter(const PlanetsListView& view, const PlanetsFilters& filters, PlanetsSort sort) {
    std::vector<std::size_t> next;
    for (std::size_t i = 0; i < view.planets.size() && next.size() < kPlanetsListCapacity; ++i) {
        if (planet_passes(view.planets[i], filters)) {
            next.push_back(i);
        }
    }
    if (next.size() == order.size()) {
        return false;  // the original keeps the list (and its order) when the count is unchanged
    }
    order = std::move(next);
    resort(view, sort);
    return true;
}

}  // namespace openmoo2::sim
