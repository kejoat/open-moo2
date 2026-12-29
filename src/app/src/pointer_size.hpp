// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The size of the system's pointer over the window (#2425, Remake): SDL gives the system's arrow in one size only, so
// for every other size the window gets a plain arrow of our own (ui/plain_arrow.hpp).
#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace openmoo2::platform {
class Window;
}

namespace openmoo2::app {

// The side of our arrow; `system` = that of the system's. Larger pointers than 256 pixels are not safe everywhere, so
// it ends there; but whoever asks for a larger one never gets one that is smaller than the system's.
[[nodiscard]] constexpr std::int32_t arrow_side(std::int32_t system, int percent) noexcept {
    constexpr std::int32_t kMost = 256;
    return std::clamp(system * percent / 100, 8, percent > 100 ? std::max(system, kMost) : kMost);
}

class PointerSize {
public:
    // Every frame; does something only when the size or the monitor is another one. 100 = the system's own arrow.
    void follow(platform::Window& window, int percent);
    // The side of the arrow to make now (0 = back to the system's own); none while nothing has changed. `system` is
    // another one on a monitor with another scale.
    [[nodiscard]] std::optional<std::int32_t> news(std::int32_t system, int percent) noexcept {
        const std::int32_t side = percent == 100 ? 0 : arrow_side(system, percent);
        return std::exchange(side_, side) == side ? std::nullopt : std::optional{side};
    }

private:
    std::int32_t side_ = 0;  // of the arrow shown now, 0 = the system's
};

}  // namespace openmoo2::app
