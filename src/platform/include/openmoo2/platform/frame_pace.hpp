// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How evenly the pictures reach the monitor (#2408): the time between two of them, and which part of the
// work took how much of the longest one. A monitor that follows the program changes its brightness a little when that
// time jumps. For the log and for tests; nothing in the game depends on it.
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::platform {

// What the window's thread does from one picture to the next.
enum class ShowPart : std::uint8_t {
    before,  // events, calls of the game's loop, and the wait for its picture
    send,    // what is new goes to the graphics card
    show,    // drawing, and the wait for the monitor
};
inline constexpr std::array<std::string_view, 3> kShowParts{"before", "send", "show"};

// Collects the times while one screen is shown.
class FramePace {
public:
    using Clock = std::chrono::steady_clock;
    using Parts = std::array<std::int64_t, kShowParts.size()>;  // microseconds

    // A slowest rate many monitors that follow the program have: 48 pictures a second.
    static constexpr std::int64_t kSlowestRateUs = 20'833;
    static constexpr std::int64_t kSixtyUs = 16'667;
    static constexpr std::chrono::seconds kPeriod{10};

    struct Report {
        std::string screen{};
        std::size_t pictures = 0;  // times between two pictures
        std::int64_t middle_us = 0;
        std::int64_t late_us = 0;  // 99 of 100 are not longer
        std::int64_t longest_us = 0;
        std::size_t missed = 0;        // half a turn of the monitor too long or more: it had to wait
        std::size_t over_sixty = 0;    // longer than kSixtyUs
        std::size_t over_slowest = 0;  // longer than kSlowestRateUs
        Parts longest{};               // of the longest one
        std::int64_t entry_us = 0;     // the one in which the screen came, not counted above
    };

    // The time between two pictures of this monitor.
    void set_turn(Clock::duration turn) noexcept;
    // A round begins or a part of it has ended.
    void begin(Clock::time_point now) noexcept;
    void ended(ShowPart part, Clock::time_point now) noexcept;
    // A picture has gone to the monitor while `screen` was on top. A report when a period or a screen has ended.
    [[nodiscard]] std::optional<Report> shown(std::string_view screen, Clock::time_point now);
    // What is still open; none without pictures.
    [[nodiscard]] std::optional<Report> finish();
    // No picture was shown (nobody sees the window): the next one begins anew.
    void pause() noexcept { last_.reset(); }

private:
    std::string screen_;
    std::int64_t turn_us_ = kSixtyUs;
    std::optional<Clock::time_point> last_{};
    Clock::time_point since_{};
    Clock::time_point lap_{};
    Parts parts_{};  // since the last picture
    Parts longest_{};
    std::int64_t longest_us_ = 0;
    std::int64_t entry_us_ = 0;
    std::vector<std::int32_t> times_;
};

// "before 4.1, show 2.0": the parts of at least 0.1 ms.
[[nodiscard]] std::string pace_parts_text(const FramePace::Parts& parts);
// One line for the log.
[[nodiscard]] std::string pace_text(const FramePace::Report& report);

}  // namespace openmoo2::platform
