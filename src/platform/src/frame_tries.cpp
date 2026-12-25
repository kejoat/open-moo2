// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/frame_tries.hpp"

#include <cstddef>

#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/platform.hpp"

namespace openmoo2::platform {

void draw_with_tries(const std::function<void()>& draw, const std::function<void(Renewal)>& renew,
                     const std::function<void(std::chrono::milliseconds)>& pause) {
    for (std::size_t failed = 0;; ++failed) {
        try {
            if (failed > 0) {
                if (const auto wait = kFramePauses.at(failed - 1); wait.count() > 0) {
                    pause(wait);
                }
                renew(failed == 1 ? Renewal::pictures : Renewal::renderer);
            }
            draw();
            if (failed > 0) {
                OPENMOO2_LOG_INFO("platform", "the picture is shown again after {} failed tries", failed);
            }
            return;
        } catch (const PlatformError& e) {
            if (failed == kFramePauses.size()) {
                OPENMOO2_LOG_ERROR("platform", "the picture cannot be shown, given up after {} tries: {}", failed + 1,
                                   e.what());
                throw;
            }
            OPENMOO2_LOG_WARN("platform", "the picture was not shown (try {} of {}): {}", failed + 1,
                              kFramePauses.size() + 1, e.what());
        }
    }
}

}  // namespace openmoo2::platform
