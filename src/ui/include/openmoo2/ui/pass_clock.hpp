// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original moves its animations once in every pass of a screen's loop, the remake draws as often as the display
// refreshes. A screen therefore never moves anything in draw(): it asks this clock in tick() for the original's passes.
#include <cstdint>

#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::ui {

// Turns screen ticks into passes of the original's timer.
class PassClock {
public:
    // Loops that wait for the next tick of the PC's timer: 18.2 passes a second.
    static constexpr std::int32_t kTimerPasses = 18'207;
    // Loops that wait for two of them (lists and boxes with running lights).
    static constexpr std::int32_t kHalfTimerPasses = kTimerPasses / 2;

    explicit constexpr PassClock(std::int32_t passes_per_1000_seconds = kTimerPasses) noexcept
        : rate_(passes_per_1000_seconds) {}

    // One step of the screen clock; true when the original begins a pass in it.
    [[nodiscard]] constexpr bool tick() noexcept {
        sum_ += rate_;
        if (sum_ < kPerPass) {
            return false;
        }
        sum_ -= kPerPass;
        return true;
    }

private:
    static constexpr std::int32_t kPerPass = ScreenStack::kTicksPerSecond * 1000;
    std::int32_t rate_;
    std::int32_t sum_ = 0;
};

}  // namespace openmoo2::ui
