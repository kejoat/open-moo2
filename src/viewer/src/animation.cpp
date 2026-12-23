// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The next frame of an animation under either of the two loop rules.
#include "openmoo2/viewer/animation.hpp"

namespace openmoo2::viewer {

std::string_view to_string(LoopRule rule) noexcept {
    return rule == LoopRule::memory ? "memory" : "stream";
}

// Memory: back to the loop frame, or with the loop flag to frame 0 once it is passed. Stream: the flag decides
// between holding the last frame and looping.
std::size_t next_frame(const formats::Picture& p, std::size_t current, LoopRule rule) noexcept {
    const std::size_t count = p.frame_count;
    if (count <= 1) {
        return 0;
    }
    const std::size_t loop = p.loop_frame < count ? p.loop_frame : 0;
    const bool flag = (p.flags & formats::kFlagLoopMode) != 0;
    const std::size_t next = current + 1;
    if (rule == LoopRule::memory) {
        if (!flag) {
            return next >= count ? loop : next;
        }
        if (current < loop) {
            return next;
        }
        if (current == loop) {
            return 0;
        }
        return next >= count ? count - 1 : next;
    }
    if (next < count) {
        return next;
    }
    if (!flag) {
        return count - 1;
    }
    return loop == count - 1 ? 0 : loop;
}

}  // namespace openmoo2::viewer
