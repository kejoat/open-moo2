// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the old-monitor look may show at a size, the glow's grid, and the guard that switches it down when too slow.
#include "openmoo2/render/monitor_look.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::render {

MonitorValues monitor_values_for(MonitorValues wanted, std::int32_t shown_w, std::int32_t canvas_w,
                                 bool cheap) noexcept {
    // Scan lines need twice the canvas size on screen, stripes three times; the cheap look drops stripes and curve.
    const std::int64_t shown = std::int64_t{std::max(shown_w, 0)} * 100;
    const std::int64_t canvas = std::max(canvas_w, 1);
    if (shown < canvas * 199) {  // below 2 (a hundredth of play)
        wanted.scanlines = 0;
    }
    if (shown < canvas * 300 || cheap) {
        wanted.stripes = 0;
    }
    if (cheap) {
        wanted.curve = 0;
    }
    return wanted;
}

GlowGeometry glow_geometry(std::int32_t window_height, bool cheap) noexcept {
    // 1080p -> 8, 2160p -> 16: even, so the taps (2 window pixels each) tile the cell exactly.
    std::int32_t divisor = std::clamp((std::max(window_height, 1) + 67) / 135, 4, 32) / 2 * 2;
    std::int32_t taps = divisor / 2;
    if (cheap) {
        divisor = std::min(divisor * 2, 64);
        taps = std::min(taps, 2);
    }
    return {divisor, taps};
}

void ReducedLook::start(Size window) noexcept {
    at_ = window;
    seen_ = {};
}

bool ReducedLook::smaller_now(Size window, std::int64_t now_ms) noexcept {
    const auto pixels = [](Size s) { return std::int64_t{s.w} * s.h; };
    if (at_.w <= 0 || at_.h <= 0 || window.w <= 0 || window.h <= 0) {
        return false;  // nothing is reduced, or the window is minimised
    }
    if (window != seen_) {
        seen_ = window;
        since_ms_ = now_ms;
        return false;
    }
    return pixels(window) * 4 <= pixels(at_) * 3 && now_ms - since_ms_ >= kStillMs;
}

void MonitorWatchdog::reset(bool cheap) noexcept {
    seen_ = 0;
    counted_ = 0;
    sum_us_ = 0;
    cheap_ = cheap;
}

MonitorWatchdog::Action MonitorWatchdog::feed(std::int64_t frame_us) noexcept {
    // Frames of more than a quarter second are pauses; the first ones only warm up; then the mean of a window counts.
    if (budget_us_ <= 0 || frame_us < 0 || frame_us > 250'000) {
        return Action::none;
    }
    if (seen_ < warmup_) {
        ++seen_;
        return Action::none;
    }
    sum_us_ += frame_us;
    if (++counted_ < window_) {
        return Action::none;
    }
    last_mean_us_ = sum_us_ / counted_;
    counted_ = 0;
    sum_us_ = 0;
    if (last_mean_us_ <= budget_us_) {
        return Action::none;
    }
    OPENMOO2_LOG_DEBUG("render", "monitor look too slow: mean frame {} us, budget {} us: {}", last_mean_us_, budget_us_,
                       cheap_ ? "off" : "cheaper");
    return cheap_ ? Action::switch_off : Action::go_cheap;
}

}  // namespace openmoo2::render
