// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "send_here.hpp"

namespace openmoo2::app {

bool send_settles_here(const save::SaveFile& file, std::uint16_t ship, std::uint16_t star, bool classic) noexcept {
    if (classic || ship >= file.ships.size()) {
        return false;
    }
    const save::Ship& s = file.ships[ship];
    return s.mode == 0 && s.star_or_trip == star;
}

}  // namespace openmoo2::app
