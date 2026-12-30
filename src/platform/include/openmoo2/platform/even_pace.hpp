// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// When the next picture goes to the monitor (#2408): as often as the monitor can show one, always at the same distance,
// also when nothing has changed, for a change of the pace is what is seen as flicker. A graphics card that cannot keep
// up gets every second or third turn of the monitor instead: slower, but even. That is chosen once for a window and
// stays. Pure arithmetic, no SDL.
#include <chrono>
#include <cstdint>

namespace openmoo2::platform {

class EvenPace {
public:
    using Clock = std::chrono::steady_clock;

    // Slower than this no pace is chosen: a monitor that follows the program begins to repeat pictures below about 48
    // a second, and then its brightness changes too.
    static constexpr double kFewest = 48;
    static constexpr int kWatched = 240;       // pictures between two judgements
    static constexpr int kLateOfHundred = 20;  // so many late ones make the pace slower
    static constexpr int kUnheld = 30;         // so many far too early ones in a row: nothing makes them wait

    // The monitor shows `refresh` pictures a second at most; `waits` = showing one waits for the monitor. Begins anew
    // when something has changed.
    void set(double refresh, bool waits) noexcept;
    // The window has another size or another look: what was too much may fit now.
    void begin_anew() noexcept;

    // The window is in front again: covered, it may not have been made to wait.
    void look_again() noexcept;

    // Something else gave the pace for a while (the window is dragged): that says nothing about the graphics card.
    void judge_anew() noexcept { seen_ = late_ = early_ = 0; }

    // Until then a new picture is waited for; after it the last one is shown again.
    [[nodiscard]] Clock::time_point due() const noexcept;
    // A picture that is ready earlier waits until then. Never set where the monitor itself makes it wait.
    [[nodiscard]] Clock::time_point not_before() const noexcept;
    // A picture has gone out.
    void shown(Clock::time_point now) noexcept;

    // Every how many turns of the monitor a picture comes: 1 = each.
    [[nodiscard]] int turns() const noexcept { return turns_; }
    [[nodiscard]] Clock::duration turn() const noexcept { return turn_; }
    // The monitor does not make anybody wait (switched off, or the system does not do it): the clock keeps the pace.
    [[nodiscard]] bool by_clock() const noexcept { return !waits_ || unheld_; }

private:
    double refresh_ = 0;
    bool waits_ = false;
    bool unheld_ = false;
    int turns_ = 1;
    Clock::duration turn_{std::chrono::microseconds{16'667}};
    Clock::time_point last_{};
    Clock::time_point slot_{};  // by the clock: when the last one was due
    bool started_ = false;
    int seen_ = 0;
    int late_ = 0;
    int early_ = 0;  // in a row
};

}  // namespace openmoo2::platform
