// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which star an exploring fleet should fly to next, from what the player sees.
#include "openmoo2/sim/explore.hpp"

#include <tuple>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
// Stars with a known enemy fleet, colony or share.
std::vector<bool> known_danger(const GalaxyView& view, const PerEmpire<bool>& war_owner,
                               const PerEmpire<bool>& war_colour) {
    std::vector<bool> out(view.stars.size(), false);
    for (const FleetSight& fleet : view.fleets) {
        // The invaders and the monsters are enemies of everybody.
        const bool enemy =
            view.layout.special(fleet.owner) || (fleet.owner < war_owner.size() && war_owner[fleet.owner]);
        if (enemy && fleet.spot != FleetSpot::in_transit && fleet.star < out.size()) {
            out[fleet.star] = true;
        }
    }
    const auto war = [&war_colour](std::uint8_t colour) { return colour < war_colour.size() && war_colour[colour]; };
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const StarSight& star = view.stars[i];
        if (star.name_tone == NameTone::owner && war(star.owner_colour)) {
            out[i] = true;
        }
        for (const StarShare& share : star.shares) {
            if (war(share.colour)) {
                out[i] = true;
            }
        }
    }
    return out;
}

// The unexplored, safe star with the shortest trip, then the nearest.
ExploreChoice choose_explore_star(const GalaxyView& view, std::size_t from, const std::vector<bool>& dangerous,
                                  const std::vector<bool>& taken,
                                  const std::function<std::optional<MovePlan>(std::size_t)>& plan) {
    ExploreChoice out;
    if (from >= view.stars.size()) {
        return out;
    }
    std::tuple<int, std::int64_t> best{};
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const StarSight& star = view.stars[i];
        if (i == from || star.explored || star.spectral == StarClass::black_hole || (i < taken.size() && taken[i])) {
            continue;
        }
        const std::optional<MovePlan> trip = plan(i);
        if (!trip || !trip->ok) {
            out.wait = out.wait || (trip && trip->refused);
            continue;
        }
        if (i < dangerous.size() && dangerous[i]) {
            ++out.guarded;
            continue;
        }
        const std::int64_t dx = std::int64_t{star.x} - view.stars[from].x;
        const std::int64_t dy = std::int64_t{star.y} - view.stars[from].y;
        const std::tuple<int, std::int64_t> key{trip->eta, dx * dx + dy * dy};
        if (!out.star || key < best) {
            out.star = i;
            best = key;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "explore: from star {}: chose {} ({} left out as guarded)", from,
                       out.star ? static_cast<int>(*out.star) : -1, out.guarded);
    return out;
}

}  // namespace openmoo2::sim
