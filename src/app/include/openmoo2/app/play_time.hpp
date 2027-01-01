// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How long the player has sat at the map of a campaign (#2929, docs/design/campaign.md section 30): measured by the
// main loop, outside of the game; the card shows it, and nothing judges it. Who has gone away does not play: without
// an input the time stands still after a while, and a long pause between two rounds (the PC slept) counts only so much.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace openmoo2::app {

class PlayTime {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::int64_t kUnknown = -1;  // as campaign::kNotKnown, whose header not every file needs
    static constexpr std::chrono::minutes kAway{5};
    static constexpr std::chrono::minutes kLongestStep{1};

    // Another map begins, or the one of a save goes on: `seconds` so far, kUnknown = nobody knows.
    void begin(std::int64_t seconds = 0) noexcept {
        known_ = seconds >= 0;
        played_ = std::chrono::seconds{std::max<std::int64_t>(seconds, 0)};
        last_.reset();
        input_.reset();
    }
    // A round of the main loop. `input`: the player has done something; `on_map`: a map of a campaign is played.
    void pass(Clock::time_point now, bool input, bool on_map) noexcept {
        if (input || !input_) {
            input_ = now;
        }
        if (on_map && last_ && now - *input_ < kAway) {
            played_ += std::min<Clock::duration>(now - *last_, kLongestStep);
        }
        last_ = now;
    }
    // kUnknown also when nothing was measured at all: a run by a machine.
    [[nodiscard]] std::int64_t seconds() const noexcept {
        const auto n = std::chrono::duration_cast<std::chrono::seconds>(played_).count();
        return known_ && n > 0 ? std::int64_t{n} : kUnknown;
    }

private:
    Clock::duration played_{};
    std::optional<Clock::time_point> last_{}, input_{};
    bool known_ = true;
};

}  // namespace openmoo2::app
