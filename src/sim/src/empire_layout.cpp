// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The report of an empire number outside the game's empires (#434).
#include "openmoo2/sim/empire_layout.hpp"

#include <atomic>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {

// The counter only limits the log, it never changes a result.
void empire_range_error(int empire, int slots, const std::source_location& where) noexcept {
    constexpr int kMostReports = 50;
    static std::atomic<int> reports{0};
    if (reports.load(std::memory_order_relaxed) >= kMostReports) {
        return;
    }
    const int n = reports.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > kMostReports) {
        return;
    }
    try {
        OPENMOO2_LOG_ERROR("sim", "empire number {} outside 0..{} at {}:{} ignored{}", empire, slots - 1,
                           log::detail::source_file_name(where.file_name()), where.line(),
                           n == kMostReports ? "; further ones are not logged" : "");
    } catch (...) {  // a log that fails must not end the turn
        return;
    }
}

}  // namespace openmoo2::sim
