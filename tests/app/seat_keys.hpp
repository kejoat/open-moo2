// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Made-up secrets of seats of network games (#2595): another one for each number from 1 on.
#include <cstdint>
#include <string>

#include "openmoo2/app/net_play.hpp"

namespace openmoo2::test {

inline app::SeatKey seat_key(std::uint8_t number) {
    app::SeatKey out;
    out.size = out.secret.value.size();
    out.name.fill(number);
    out.secret.value.fill(static_cast<std::uint8_t>(number + 100));
    out.secret.value.front() = number;
    return out;
}
// As the file of the seats writes it, and as it stands in the memory.
inline std::string hex_of(const app::SeatKey& key) {
    constexpr const char* kDigits = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t byte : key.data()) {
        out += kDigits[byte >> 4U];
        out += kDigits[byte & 15U];
    }
    return out;
}
inline std::string raw_of(const app::SeatKey& key) {
    return {key.data().begin(), key.data().end()};
}

}  // namespace openmoo2::test
