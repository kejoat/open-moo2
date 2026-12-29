// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/frame_pace.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace openmoo2::platform {
namespace {

std::int64_t us(FramePace::Clock::duration time) noexcept {
    return std::chrono::duration_cast<std::chrono::microseconds>(time).count();
}

double ms(std::int64_t time_us) noexcept {
    return static_cast<double>(time_us) / 1000;
}

}  // namespace

void FramePace::set_turn(Clock::duration turn) noexcept {
    turn_us_ = us(turn);
}

void FramePace::begin(Clock::time_point now) noexcept {
    lap_ = now;
}

void FramePace::ended(ShowPart part, Clock::time_point now) noexcept {
    parts_[static_cast<std::size_t>(part)] += us(now - lap_);
    lap_ = now;
}

std::optional<FramePace::Report> FramePace::shown(std::string_view screen, Clock::time_point now) {
    const std::int64_t time = last_ ? us(now - *last_) : 0;
    const bool counts = last_.has_value();
    const Parts parts = std::exchange(parts_, {});
    last_ = now;
    std::optional<Report> out;
    if (screen != screen_ || now - since_ >= kPeriod) {
        const bool other = screen != screen_;
        out = finish();
        screen_ = screen;
        since_ = now;
        if (other) {
            entry_us_ = time;
            return out;
        }
    }
    if (counts) {
        times_.push_back(static_cast<std::int32_t>(std::min<std::int64_t>(time, INT32_MAX)));
        if (time > longest_us_) {
            longest_us_ = time;
            longest_ = parts;
        }
    }
    return out;
}

std::optional<FramePace::Report> FramePace::finish() {
    const std::int64_t entry = std::exchange(entry_us_, 0);
    const std::int64_t longest_us = std::exchange(longest_us_, 0);
    const Parts longest = std::exchange(longest_, {});
    std::vector<std::int32_t> times = std::exchange(times_, {});
    if (times.empty()) {
        return std::nullopt;
    }
    std::ranges::sort(times);
    const auto over = [&](std::int64_t limit) {
        return static_cast<std::size_t>(times.end() - std::ranges::upper_bound(times, limit));
    };
    return Report{.screen = screen_,
                  .pictures = times.size(),
                  .middle_us = times[times.size() / 2],
                  .late_us = times[(times.size() * 99) / 100],
                  .longest_us = longest_us,
                  .missed = over(turn_us_ * 3 / 2),
                  .over_sixty = over(kSixtyUs),
                  .over_slowest = over(kSlowestRateUs),
                  .longest = longest,
                  .entry_us = entry};
}

std::string pace_parts_text(const FramePace::Parts& parts) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i] >= 100) {
            out += std::format("{}{} {:.1f}", out.empty() ? "" : ", ", kShowParts[i], ms(parts[i]));
        }
    }
    return out.empty() ? "nothing" : out;
}

std::string pace_text(const FramePace::Report& r) {
    return std::format(
        "pictures on '{}': {} times between two, middle {:.1f} ms, 99 of 100 within {:.1f}, longest {:.1f} ({}), {} "
        "missed a turn, {} over 16.7, {} over 20.8, first after {:.1f}",
        r.screen, r.pictures, ms(r.middle_us), ms(r.late_us), ms(r.longest_us), pace_parts_text(r.longest), r.missed,
        r.over_sixty, r.over_slowest, ms(r.entry_us));
}

}  // namespace openmoo2::platform
