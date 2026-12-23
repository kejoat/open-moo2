// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How many ticks of the screen clock are due when the program draws a picture. Normally the clock runs on real time and
// makes up for a late picture (a few ticks at once, at most kMaxMadeUp). It starts anew, with one tick, when the top
// screen changed (a screen that loads slowly would lose its first ticks, the fade-in among them) and after a stall of
// kStall or more (a debugger, a sleeping PC, a slow load): nothing is made up for those (#277).
#include <chrono>

namespace openmoo2::ui {

// Turns elapsed time into screen ticks.
class TickPacer {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int kMaxMadeUp = 10;
    static constexpr std::chrono::milliseconds kStall{250};

    explicit TickPacer(Clock::duration tick_length) noexcept : tick_length_(tick_length) {}

    // `screen` names the top screen only by identity (never dereferenced). Returns the number of ticks to run now.
    [[nodiscard]] int due(Clock::time_point now, const void* screen) noexcept {
        if (!started_ || screen != screen_ || now - next_ >= kStall) {
            started_ = true;
            screen_ = screen;
            next_ = now;
        }
        int ticks = 0;
        while (now >= next_ && ticks < kMaxMadeUp) {
            ++ticks;
            next_ += tick_length_;
        }
        if (now >= next_) {
            next_ = now;  // still behind: drop the missed ticks
        }
        return ticks;
    }

private:
    Clock::duration tick_length_;
    Clock::time_point next_{};
    const void* screen_ = nullptr;
    bool started_ = false;
};

}  // namespace openmoo2::ui
