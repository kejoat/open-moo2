// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "sound_watch.hpp"

#include <algorithm>

namespace openmoo2::app {
namespace {
using namespace std::chrono_literals;
constexpr auto kLongestTick = 100ms;  // the ticks after a long stop come at once, or one stands for all of it
constexpr auto kPatience = 3s;        // a device takes sound every few hundredths of a second
constexpr auto kAfterGone = 2s;       // the server comes back in about a second
constexpr auto kMost = 60s;
constexpr auto kMostWithoutDevice = 10s;  // clicks and effects wait for the next try, too (#2166)
}  // namespace

SoundWatch::SoundWatch() : patience_(kPatience), pause_(kAfterGone) {}

bool SoundWatch::look(Clock::time_point now, bool waits, bool moves) {
    const auto passed =
        last_ == Clock::time_point{} ? 0ns : std::min<Clock::duration>(now - last_, Clock::duration{kLongestTick});
    last_ = now;
    if (until_next_ > 0ns) {
        until_next_ -= passed;
        return until_next_ <= 0ns;
    }
    if (moves || !waits) {
        stands_ = 0ns;
        if (moves) {
            patience_ = kPatience;
        }
        return false;
    }
    stands_ += passed;
    if (stands_ < patience_) {
        return false;
    }
    stands_ = 0ns;
    patience_ = std::min<Clock::duration>(patience_ * 2, kMost);
    return true;
}

void SoundWatch::device_gone() {
    until_next_ = kAfterGone;
}

void SoundWatch::connected() {
    until_next_ = 0ns;
    pause_ = kAfterGone;
}

void SoundWatch::no_answer(bool no_device) {
    until_next_ = pause_;
    pause_ = std::min<Clock::duration>(pause_ * 2, no_device ? kMostWithoutDevice : kMost);
}

}  // namespace openmoo2::app
