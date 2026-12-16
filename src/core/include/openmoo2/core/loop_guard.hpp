// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loop guard for the ports of loops that the original never leaves in some states (docs/re/original-bugs.md,
// section "Endless-loop policy", #166). The original hangs there; a remake must not freeze its window. Policy:
//   * only a loop the original itself cannot leave gets a guard; the limit is far above any real pass count, so
//     every state the original finishes is processed identically (a guard never changes a finished result);
//   * when the limit is reached the guard logs one warning (site, limit) and the caller leaves the loop through its
//     existing failure path (an error value, `nullopt` or a failed turn step); the state is then unspecified;
//   * Classic with `fix.*` off therefore differs from the original only by "reports an error instead of hanging".
#pragma once

#include <cstdint>
#include <string_view>

#include "openmoo2/core/log.hpp"

namespace openmoo2::core {

class LoopGuard {
public:
    LoopGuard(std::string_view site, std::uint64_t limit) noexcept : site_(site), limit_(limit) {}

    // Counts one pass. True while the loop may go on; false (and one warning) once more than `limit` passes were asked.
    [[nodiscard]] bool step() {
        if (steps_ < limit_) {
            ++steps_;
            return true;
        }
        if (!tripped_) {
            tripped_ = true;
            OPENMOO2_LOG_WARN("core.loop",
                              "loop guard '{}' reached its limit of {} passes: the original would not end here", site_,
                              limit_);
        }
        return false;
    }

    [[nodiscard]] bool tripped() const noexcept { return tripped_; }
    [[nodiscard]] std::uint64_t steps() const noexcept { return steps_; }

private:
    std::string_view site_;
    std::uint64_t limit_;
    std::uint64_t steps_ = 0;
    bool tripped_ = false;
};

}  // namespace openmoo2::core
