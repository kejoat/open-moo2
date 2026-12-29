// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The size of the system's pointer over the window (#2425, Remake): SDL gives the system's arrow in one size only, so
// for every other size the window gets a plain arrow of our own (ui/plain_arrow.hpp).
#include <algorithm>
#include <cstdint>

namespace openmoo2::platform {
class Window;
}

namespace openmoo2::app {

// The side of our arrow; `system` = that of the system's. Larger pointers than 256 pixels are not safe everywhere.
[[nodiscard]] constexpr std::int32_t arrow_side(std::int32_t system, int percent) noexcept {
    return std::clamp(system * percent / 100, 8, 256);
}

class PointerSize {
public:
    // Every frame; does something only when the size or the monitor is another one. 100 = the system's own arrow.
    void follow(platform::Window& window, int percent);

private:
    std::int32_t side_ = 0;  // of the arrow shown now, 0 = the system's
};

}  // namespace openmoo2::app
