// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Order and paging of the fleet screen's list.
#include "openmoo2/sim/fleets_view.hpp"

#include <algorithm>

#include "openmoo2/sim/watcom_qsort.hpp"

namespace openmoo2::sim {
namespace {

// The sort key the original stores per ship (a signed 16-bit value).
std::int16_t sort_key(const FleetsShip& s) {
    switch (s.kind) {
        case 0:
            return static_cast<std::int16_t>(s.hull * 50 + s.picture);
        case 1:
            return -1;
        case 2:
            return -2;
        default:
            return -3;
    }
}

}  // namespace

// The first fleet icon of the viewer, -1 none.
std::int32_t FleetsView::first_own_icon() const noexcept {
    for (std::size_t i = 0; i < icons.size(); ++i) {
        if (icons[i].owner == viewer) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// Fleets in the order of their lowest ship slot.
std::vector<std::int32_t> FleetsView::table_order() const {
    const auto lowest_slot = [&](std::int32_t icon) {
        return std::ranges::min(ships[static_cast<std::size_t>(icon)], {}, &FleetsShip::slot).slot;
    };
    std::vector<std::int32_t> order;
    for (std::size_t i = 0; i < ships.size(); ++i) {
        if (!ships[i].empty()) {
            order.push_back(static_cast<std::int32_t>(i));
        }
    }
    std::ranges::sort(order, {}, lowest_slot);
    return order;
}

// The next fleet `step` places further that passes the filter, -1 none.
std::int32_t FleetsView::next_fleet(std::int32_t icon, std::int32_t step,
                                    const std::function<bool(std::size_t)>& wanted) const {
    std::vector<std::int32_t> order = table_order();
    std::erase_if(order, [&](std::int32_t i) { return i != icon && !wanted(static_cast<std::size_t>(i)); });
    const auto at = std::ranges::find(order, icon);
    if (order.size() < 2 || at == order.end()) {
        return -1;
    }
    const auto count = static_cast<std::int32_t>(order.size());
    const auto next = (static_cast<std::int32_t>(at - order.begin()) + step + count) % count;
    return order[static_cast<std::size_t>(next)];
}

// Largest hulls first, then colony, outpost and transport ships.
void sort_fleet_ships(std::vector<FleetsShip>& ships) {
    if (ships.size() < 2) {
        return;
    }
    // The original sorts a table of 4-byte entries (ship, key).
    watcom_qsort(
        ships,
        [](const FleetsShip& a, const FleetsShip& b) {
            return static_cast<int>(sort_key(b)) - static_cast<int>(sort_key(a));
        },
        QsortRecord::four_bytes);
}

}  // namespace openmoo2::sim
