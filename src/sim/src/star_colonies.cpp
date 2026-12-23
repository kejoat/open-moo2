// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Per star summaries of the own colonies for the Remake's map marks (star_colonies.hpp).
#include "openmoo2/sim/star_colonies.hpp"

#include <algorithm>

#include "openmoo2/sim/movement.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::int16_t kEndlessItem = -2;  // ColoniesListRow::item_sort_type of trade goods and housing

}  // namespace

// Colonies, idle ones, the next finished item and whether the star's people grow, shrink or are full.
std::vector<StarColonies> star_colonies(const ColoniesListView& view, std::size_t stars) {
    std::vector<StarColonies> out(stars);
    std::vector<std::size_t> full(stars, 0);
    std::vector<bool> grows(stars, false);
    std::vector<bool> shrinks(stars, false);
    for (const ColoniesListRow& row : view.rows) {
        if (row.star >= stars) {
            continue;
        }
        StarColonies& s = out[row.star];
        ++s.colonies;
        if (row.item == kNoQueueItem) {
            s.idle = static_cast<std::uint8_t>(s.idle + (row.autobuild ? 0 : 1));
        } else if (row.item_sort_type != kEndlessItem && row.turns > 0 && row.turns < kNoTurns) {
            s.turns = s.turns == 0 ? row.turns : std::min(s.turns, row.turns);
        }
        shrinks[row.star] = shrinks[row.star] || row.growth < 0;
        grows[row.star] = grows[row.star] || row.growth > 0;
        full[row.star] += row.population >= row.max_population ? 1U : 0U;
    }
    for (std::size_t i = 0; i < stars; ++i) {
        StarColonies& s = out[i];
        if (shrinks[i]) {
            s.growth = GrowthMark::shrinking;
        } else if (grows[i]) {
            s.growth = GrowthMark::growing;
        } else if (s.colonies != 0 && full[i] == s.colonies) {
            s.growth = GrowthMark::full;
        }
    }
    return out;
}

// Each star's distance to the nearest own colony.
std::vector<std::int16_t> own_colony_parsecs(std::span<const MapPoint> stars, const std::vector<bool>& own) {
    std::vector<std::int16_t> out(stars.size(), kNoDistance);
    for (std::size_t i = 0; i < stars.size(); ++i) {
        for (std::size_t k = 0; k < stars.size() && k < own.size(); ++k) {
            if (!own[k]) {
                continue;
            }
            const auto d = static_cast<std::int16_t>(
                i == k ? 0 : Movement::parsecs_between(stars[i].x, stars[i].y, stars[k].x, stars[k].y));
            out[i] = out[i] == kNoDistance ? d : std::min(out[i], d);
        }
    }
    return out;
}

}  // namespace openmoo2::sim
