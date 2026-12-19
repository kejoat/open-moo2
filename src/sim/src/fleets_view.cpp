// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/fleets_view.hpp"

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

std::int32_t FleetsView::first_own_icon() const noexcept {
    for (std::size_t i = 0; i < icons.size(); ++i) {
        if (icons[i].owner == viewer) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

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
