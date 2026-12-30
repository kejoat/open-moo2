// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/even_pace.hpp"

#include <algorithm>

namespace openmoo2::platform {
namespace {

constexpr double kUsual = 60;                            // a monitor that tells no rate
constexpr std::chrono::milliseconds kStall{250};         // longer = the PC slept or the window stood still
constexpr std::chrono::microseconds kMostMargin{3'000};  // for the drawing, and for a clock that wakes late
// From this time between two pictures on, the game may need nearly all of it for a round and still have a new picture
// for each: then the last one is shown again only at the very end.
constexpr std::chrono::milliseconds kLong{12};
constexpr std::chrono::microseconds kLongMargin{500};

}  // namespace

void EvenPace::set(double refresh, bool waits) noexcept {
    refresh = refresh >= 20 && refresh <= 1000 ? refresh : kUsual;
    if (refresh == refresh_ && waits == waits_) {
        return;
    }
    refresh_ = refresh;
    waits_ = waits;
    turn_ = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / refresh));
    unheld_ = false;
    begin_anew();
}

void EvenPace::begin_anew() noexcept {
    turns_ = 1;
    seen_ = late_ = early_ = 0;
}

void EvenPace::look_again() noexcept {
    unheld_ = false;
    early_ = 0;
}

EvenPace::Clock::time_point EvenPace::due() const noexcept {
    if (by_clock()) {
        return slot_ + (turns_ * turn_);
    }
    const Clock::duration between = turns_ * turn_;
    const Clock::duration margin = std::min<Clock::duration>(kMostMargin, turn_ / 2);
    return last_ + between - (between >= kLong ? std::min<Clock::duration>(kLongMargin, margin) : margin);
}

EvenPace::Clock::time_point EvenPace::not_before() const noexcept {
    if (by_clock()) {
        return slot_ + (turns_ * turn_);
    }
    // The monitor holds it back to its next turn: enough to be past the one before.
    return turns_ > 1 ? last_ + ((turns_ - 1) * turn_) + (turn_ / 2) : Clock::time_point{};
}

void EvenPace::shown(Clock::time_point now) noexcept {
    const Clock::duration gap = now - last_;
    const bool counts = started_ && gap < kStall;
    // By the clock the times stay on their row; after a stall a new one begins.
    slot_ = counts && now - (slot_ + (turns_ * turn_)) < turn_ ? slot_ + (turns_ * turn_) : now;
    last_ = now;
    started_ = true;
    if (!counts) {
        return;
    }
    ++seen_;
    late_ += gap > (turns_ * turn_) + (turn_ / 2) ? 1 : 0;
    early_ = gap < turns_ * turn_ * 7 / 10 ? early_ + 1 : 0;
    if (!by_clock() && early_ >= kUnheld) {
        unheld_ = true;
        slot_ = now;
    }
    if (seen_ < kWatched) {
        return;
    }
    if (late_ * 100 > kLateOfHundred * seen_ && refresh_ / (turns_ + 1) >= kFewest) {
        ++turns_;
    }
    seen_ = late_ = 0;
}

}  // namespace openmoo2::platform
