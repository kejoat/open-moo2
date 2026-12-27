// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The pure part of the old monitor look (#307, docs/design/monitor-look.md): what of it a window can show, the size of
// the glow's blur and the watch over the frame time. Adapted from OpenA4's display effects.
#include <cstdint>

#include "openmoo2/core/monitor_settings.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

// What can be drawn when the picture is `shown_w` window pixels wide and `canvas_w` pixels of the game: scanlines need
// 2 window pixels for every pixel of the game, colour stripes 3. `cheap`: the slow card's form, without stripes and
// curve.
[[nodiscard]] MonitorValues monitor_values_for(MonitorValues wanted, std::int32_t shown_w, std::int32_t canvas_w,
                                               bool cheap) noexcept;

// Glow target = window size / divisor and the taps per axis of its downsampling blur.
struct GlowGeometry {
    std::int32_t divisor = 8;
    std::int32_t taps = 4;
    friend bool operator==(const GlowGeometry&, const GlowGeometry&) = default;
};
[[nodiscard]] GlowGeometry glow_geometry(std::int32_t window_height, bool cheap) noexcept;

// Fed with the time between two presents: a window of frames slower than the budget first asks for the cheap form,
// then for no effect at all.
class MonitorWatchdog {
public:
    enum class Action : std::uint8_t { none, go_cheap, switch_off };

    // The budget lets a screen with 24 pictures a second pass, whose pictures are 41.7 ms apart (#1277).
    explicit MonitorWatchdog(std::int64_t budget_us = 45'000, int window = 90, int warmup = 60) noexcept
        : budget_us_(budget_us), window_(window), warmup_(warmup) {}
    // Starts over (other values, a smaller window: ReducedLook). `cheap` = the cheap form is drawn already.
    void reset(bool cheap) noexcept;
    // Intervals above 250 ms (a turn's work, a minimised window) do not count.
    Action feed(std::int64_t frame_us) noexcept;
    [[nodiscard]] std::int64_t last_mean_us() const noexcept { return last_mean_us_; }

private:
    std::int64_t budget_us_;
    int window_;
    int warmup_;
    int seen_ = 0;
    int counted_ = 0;
    std::int64_t sum_us_ = 0;
    std::int64_t last_mean_us_ = 0;
    bool cheap_ = false;
};

// When a look that was reduced for a slow card is worth another try: the window has at most three quarters of the
// pixels it had then, and has kept its size for a second (nobody drags its edge).
class ReducedLook {
public:
    static constexpr std::int64_t kStillMs = 1000;
    // The look was reduced in a window of this size.
    void start(Size window) noexcept;
    void clear() noexcept { at_ = {}; }
    // Asked before every picture; true = try the whole look again.
    [[nodiscard]] bool smaller_now(Size window, std::int64_t now_ms) noexcept;

private:
    Size at_{};  // empty = nothing is reduced
    Size seen_{};
    std::int64_t since_ms_ = 0;  // how long the window has had that size
};

}  // namespace openmoo2::render
