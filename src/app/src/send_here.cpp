// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "send_here.hpp"

namespace openmoo2::app {

// Remake: "send here" on the star a ship already orbits only settles it there.
bool send_settles_here(const save::SaveFile& file, std::uint16_t ship, std::uint16_t star, bool classic) noexcept {
    if (classic || ship >= file.ships.size()) {
        return false;
    }
    const save::Ship& s = file.ships[ship];
    return s.mode == 0 && s.star_or_trip == star;
}

bool send_out_of_reach(const save::SaveFile& file, std::uint16_t ship, bool classic,
                       const std::function<bool()>& has_plan) {
    constexpr std::uint8_t kInFlight = 1;
    return !classic && ship < file.ships.size() && file.ships[ship].mode == kInFlight && !has_plan();
}

}  // namespace openmoo2::app
