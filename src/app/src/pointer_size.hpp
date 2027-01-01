// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The size of the system's pointer over the window (#2425, Remake): SDL gives the system's arrow in one size only, so
// the window gets a plain arrow of our own (ui/plain_arrow.hpp). At 100 percent it is two and a quarter times as large
// as the system's, which is much smaller than the other pointers (#2619, #2981). Classic keeps the system's own.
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
    const std::int32_t side = system * percent * 9 / 400;
    return std::clamp(side, 8, side > system ? std::max(system, kMost) : kMost);
}

class PointerSize {
public:
    // Every frame; does something only when the size or the monitor is another one. Classic: the system's own arrow.
    void follow(platform::Window& window, int percent, bool classic);
    // The side of the arrow to make now (0 = the system's own); none while nothing has changed. `system` is another one
    // on a monitor with another scale.
    [[nodiscard]] std::optional<std::int32_t> news(std::int32_t system, int percent, bool classic = false) noexcept {
        const std::int32_t side = classic ? 0 : arrow_side(system, percent);
        return std::exchange(side_, side) == side ? std::nullopt : std::optional{side};
    }

    // The window had another picture of ours meanwhile (#2426): the next follow() sets the arrow in any case.
    void forget() noexcept { side_ = -1; }

    // How many dots high the arrow shown now is, where a dot takes `pixels` / `dots` pixels of the window; 0 = it is
    // the system's own.
    [[nodiscard]] std::int32_t rows(std::int32_t dots, std::int32_t pixels) const noexcept {
        constexpr std::int32_t kHigh = 21, kOf = 32;  // of its square (ui::plain_arrow), rounded up
        const std::int64_t below = std::int64_t{kOf} * std::max(pixels, 1);
        return static_cast<std::int32_t>((std::int64_t{side_} * kHigh * dots + below - 1) / below);
    }

    // The side of the arrow shown now, in the units of Window::set_pointer_picture; 0 = it is the system's own.
    [[nodiscard]] std::int32_t side() const noexcept { return std::max(side_, 0); }

private:
    std::int32_t side_ = 0;  // of the arrow shown now, 0 = the system's
};

}  // namespace openmoo2::app
