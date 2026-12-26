// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How a build list meets the seven places of a colony's build queue (#295, docs/design/build-lists.md). Only works out
// the queue; the order itself is a SetBuildQueue command like that of the build screen.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/sim/build_screen_view.hpp"

namespace openmoo2::sim {

// A building that stands in the place of a smaller one: the colony cannot build the smaller one any more.
struct BuildingReplaced {
    std::int16_t smaller = 0;
    std::int16_t by = 0;
};
inline constexpr std::array<BuildingReplaced, 8> kBuildingsReplaced{
    {{0x28, 8}, {0x28, 0x29}, {8, 0x29}, {0x1C, 0x18}, {0x1C, 0x17}, {0x18, 0x17}, {5, 0x0D}, {0x20, 0x0D}}};
// Whether a building that replaces `item` stands; `stands(id)` tells which do.
template <class Stands>
[[nodiscard]] bool building_replaced(int item, const Stands& stands) {
    for (const BuildingReplaced& pair : kBuildingsReplaced) {
        if (pair.smaller == item && stands(pair.by)) {
            return true;
        }
    }
    return false;
}

// The new queue of a colony, how many items it took and which have to wait.
struct BuildPlan {
    std::array<std::int16_t, kQueueSlots> queue{};
    int added = 0;                        // items that found a place
    int replaced = 0;                     // of them: endless items that took the place of another one
    std::vector<std::int16_t> waiting{};  // cannot be built yet, or no place is free: in the order of the list
};

// `items` in the order they shall be built (tidy_build_items). `built` says whether the colony has a building already.
// What is built or queued already is left out. A new item goes behind the others, but before the first one that never
// ends (trade goods, housing, a repeated item); the queue's own items keep their order.
// `replace_endless` (the player puts the list on, or the colony is new, #460): the list's trade goods or housing takes
// the place of the other one at the end of the queue.
[[nodiscard]] BuildPlan plan_build_list(const BuildScreenView& view, const std::vector<std::int16_t>& items,
                                        const std::function<bool(std::int16_t)>& built, bool replace_endless = false);

}  // namespace openmoo2::sim
