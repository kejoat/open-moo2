// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Text for log lines of the simulation. Only as arguments of OPENMOO2_LOG_*: these are not evaluated while the level is
// off. Logging reads the state and never draws numbers, so it cannot change a result.
#include <cstdint>
#include <format>
#include <span>
#include <string>

namespace openmoo2::sim {

// 35012 -> "3501.2", the turn as the player sees it.
[[nodiscard]] inline std::string turn_text(std::int64_t stardate_x10) {
    return std::format("{}.{}", stardate_x10 / 10, stardate_x10 % 10);
}

// {1, 2, 3} -> "1 2 3".
template <class T>
[[nodiscard]] std::string joined(const T& values) {
    std::string out;
    for (const auto& v : values) {
        out += out.empty() ? "" : " ";
        out += std::to_string(v);
    }
    return out;
}

}  // namespace openmoo2::sim
