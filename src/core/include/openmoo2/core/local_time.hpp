// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The date and time of day in the player's time zone as it is now (#1854).
#include <ctime>
#include <optional>

namespace openmoo2 {

// Nothing where the system cannot tell. The libraries read the zone once for each program, so it is read again here:
// the system may have taken a new one since the start.
[[nodiscard]] inline std::optional<std::tm> local_time(std::time_t when) {
    std::tm out{};
#if defined(_WIN32)
    _tzset();
    if (localtime_s(&out, &when) != 0) {
        return std::nullopt;
    }
#else
    ::tzset();
    if (localtime_r(&when, &out) == nullptr) {
        return std::nullopt;
    }
#endif
    return out;
}

}  // namespace openmoo2
