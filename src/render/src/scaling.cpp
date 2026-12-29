// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How the canvas is laid into the window: size, factor and position for each aspect mode, and pointer mapping.
#include "openmoo2/render/scaling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace openmoo2::render {
namespace {

// Floor division for possibly negative numerators (C++ '/' truncates towards zero); d > 0.
constexpr std::int64_t floor_div(std::int64_t n, std::int64_t d) noexcept {
    const std::int64_t q = n / d;
    return (n % d != 0 && n < 0) ? q - 1 : q;
}

constexpr std::int32_t to_i32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(v, INT32_MIN, INT32_MAX));
}

// Centres a picture of size `inner` in `outer` (negative offsets when it is larger: centred crop).
constexpr Rect centre(Size outer, Size inner) noexcept {
    return {to_i32(floor_div(std::int64_t{outer.w} - inner.w, 2)),
            to_i32(floor_div(std::int64_t{outer.h} - inner.h, 2)), inner.w, inner.h};
}

// Unusable settings fall back to the classic size or to 1; a size times a factor.
Size valid_fixed(Size fixed) noexcept {
    return (fixed.w > 0 && fixed.h > 0) ? fixed : kClassicSize;
}

Size valid_min(Size min) noexcept {
    return {std::max(min.w, 1), std::max(min.h, 1)};
}

constexpr Size scaled(Size s, std::int32_t k) noexcept {
    return {to_i32(std::int64_t{s.w} * k), to_i32(std::int64_t{s.h} * k)};
}

// Canvas for native (ratio_w == 0) or ratio mode at factor k, before the minimum-size clamp.
Size canvas_at(Size output, std::int32_t k, std::int32_t ratio_w, std::int32_t ratio_h) noexcept {
    const std::int32_t max_w = output.w / k;
    const std::int32_t max_h = output.h / k;
    if (ratio_w <= 0 || ratio_h <= 0) {
        return {max_w, max_h};
    }
    // Full height first; if that is too wide, full width instead.
    std::int64_t w = std::int64_t{max_h} * ratio_w / ratio_h;
    std::int64_t h = max_h;
    if (w > max_w) {
        w = max_w;
        h = std::int64_t{max_w} * ratio_h / ratio_w;
    }
    return {to_i32(w), to_i32(h)};
}

// Whole-number zoom; the canvas takes the window's size (native) or a set aspect (ratio).
Presentation native_or_ratio(Size output, const ScalingSettings& s, bool ratio) noexcept {
    const Size min = valid_min(s.min_logical);
    const std::int32_t rw = ratio ? s.ratio_w : 0;
    const std::int32_t rh = ratio ? s.ratio_h : 0;
    std::int32_t k = s.zoom > 0 ? s.zoom : auto_zoom(output.h);
    // A zoom that leaves less than the minimum canvas is reduced (the UI needs at least 640x480).
    Size canvas = canvas_at(output, k, rw, rh);
    while (k > 1 && (canvas.w < min.w || canvas.h < min.h)) {
        --k;
        canvas = canvas_at(output, k, rw, rh);
    }
    canvas = {std::max(canvas.w, min.w), std::max(canvas.h, min.h)};
    return {.logical = canvas, .dest = centre(output, scaled(canvas, k)), .scale = k, .smooth = false};
}

Presentation fit(Size output, const ScalingSettings& s) noexcept;

// A canvas of fixed size at the largest whole factor that fits; in a smaller window the whole of it, made smaller
// (#2270).
Presentation fixed(Size output, const ScalingSettings& s) noexcept {
    const Size canvas = valid_fixed(s.fixed_size);
    const std::int32_t largest = std::min(output.w / canvas.w, output.h / canvas.h);
    if (largest < 1) {
        Presentation small = fit(output, s);
        small.smooth = false;
        small.sharp = true;  // as mode wide in such a window
        return small;
    }
    const std::int32_t k = s.zoom > 0 ? std::min(s.zoom, largest) : largest;
    return {.logical = canvas, .dest = centre(output, scaled(canvas, k)), .scale = k, .smooth = false};
}

// A canvas of fixed size stretched to the window, keeping its aspect.
Presentation fit(Size output, const ScalingSettings& s) noexcept {
    const Size canvas = valid_fixed(s.fixed_size);
    Size dest{};
    // Compare output.w / canvas.w with output.h / canvas.h without division.
    if (std::int64_t{output.w} * canvas.h <= std::int64_t{output.h} * canvas.w) {
        dest = {output.w, to_i32(std::int64_t{output.w} * canvas.h / canvas.w)};
    } else {
        dest = {to_i32(std::int64_t{output.h} * canvas.w / canvas.h), output.h};
    }
    return {.logical = canvas, .dest = centre(output, dest), .scale = 0, .smooth = true};
}

constexpr std::int64_t ceil_div(std::int64_t n, std::int64_t d) noexcept {
    return -floor_div(-n, d);
}

// Rounded up to an even number, so a canvas of even width can be centred exactly.
constexpr std::int32_t even_up(std::int64_t v) noexcept {
    return to_i32(v + (v & 1));
}

// The stage that covers the window at a whole-number scale: at each edge at most half a dot is cut off.
constexpr Size stage_at(Size output, std::int32_t k) noexcept {
    return {std::min(even_up(ceil_div(output.w, k)), kLongestStage),
            std::min(even_up(ceil_div(output.h, k)), kLongestStage)};
}

// The classic picture as large as it goes, on a wider or higher stage.
Presentation wide_automatic(Size output, const ScalingSettings& s) noexcept {
    constexpr Size base = kClassicSize;
    const std::int64_t w = output.w;
    const std::int64_t h = output.h;
    const bool height_limits = w * base.h >= h * base.w;
    const std::int32_t k = std::min(output.w / base.w, output.h / base.h);
    // A whole factor is used when it fills the window. Without `fill` also when few rows are added, or in a window
    // narrower than 4:3, whose height gives rows at every factor, when it covers 7/8 of the width. Else it is
    // stretched.
    const std::int64_t covered = std::int64_t{k} * (height_limits ? base.h : base.w);
    const std::int64_t side = height_limits ? h : w;
    const Size stage = k < 1 ? base : stage_at(output, k);
    const bool few_rows = stage.h - base.h <= kMaxAddedRows;
    if (k >= 1 && (covered == side || (!s.fill && (few_rows || covered * 8 >= side * 7)))) {
        return {.logical = stage, .dest = centre(output, scaled(stage, k)), .scale = k, .smooth = false};
    }
    Size filled = base;
    Size dest = output;
    if (height_limits) {
        filled.w = std::clamp(even_up(ceil_div(w * base.h, h)), base.w, kLongestStage);
        dest.w = to_i32(ceil_div(std::int64_t{filled.w} * h, base.h));
    } else {
        filled.h = std::clamp(even_up(ceil_div(h * base.w, w)), base.h, kLongestStage);
        dest.h = to_i32(ceil_div(std::int64_t{filled.h} * w, base.w));
    }
    return {.logical = filled, .dest = centre(output, dest), .scale = 0, .smooth = false, .sharp = true};
}

// The player's step, or the automatic size: also when the step is that one, and when the window has no room for it.
Presentation wide(Size output, const ScalingSettings& s) noexcept {
    const Presentation automatic = wide_automatic(output, s);
    const PictureSteps steps = picture_steps(output);
    const std::int32_t k = std::max(s.zoom, steps.smallest);
    if (s.zoom <= 0 || k > steps.largest || k == automatic.scale) {
        return automatic;
    }
    const Size stage = stage_at(output, k);
    return {.logical = stage, .dest = centre(output, scaled(stage, k)), .scale = k, .chosen = true};
}

}  // namespace

// The mode's word in settings and logs.
std::string_view to_string(AspectMode mode) noexcept {
    switch (mode) {
        case AspectMode::native:
            return "native";
        case AspectMode::ratio:
            return "ratio";
        case AspectMode::fixed:
            return "fixed";
        case AspectMode::fit:
            return "fit";
        case AspectMode::wide:
            return "wide";
    }
    return "?";
}

std::int32_t widescreen_canvas_width(Size stage) noexcept {
    return std::clamp(stage.w / 2 * 2, kClassicSize.w, kMaxWideWidth);
}

std::int32_t widescreen_canvas_height(Size stage) noexcept {
    return std::max(stage.h, kClassicSize.h);
}

PictureSteps picture_steps(Size output) noexcept {
    const std::int32_t largest = std::min(output.w / kClassicSize.w, output.h / kClassicSize.h);
    const auto dots = [&](std::int32_t k) {
        const Size stage = stage_at(output, k);
        return std::int64_t{stage.w} * stage.h;
    };
    std::int32_t smallest = 1;
    while (smallest <= largest && dots(smallest) > kMostChosenDots) {
        ++smallest;
    }
    // A window of a very odd shape can have too many dots at every scale.
    return smallest <= largest ? PictureSteps{smallest, largest} : PictureSteps{};
}

std::int32_t scale_in_tenths(const Presentation& p) noexcept {
    if (p.logical.h <= 0) {
        return 0;
    }
    return to_i32(floor_div(std::int64_t{p.dest.h} * 20 + p.logical.h, std::int64_t{p.logical.h} * 2));
}

std::int32_t auto_zoom(std::int32_t output_height) noexcept {
    return std::max(1, output_height / kAutoZoomStep);
}

Presentation compute_presentation(Size output, const ScalingSettings& settings) noexcept {
    if (output.w <= 0 || output.h <= 0) {
        // Minimised window: keep a sensible canvas, draw nothing.
        const Size canvas = settings.mode == AspectMode::wide ? kClassicSize
                            : settings.mode == AspectMode::native || settings.mode == AspectMode::ratio
                                ? valid_min(settings.min_logical)
                                : valid_fixed(settings.fixed_size);
        return {.logical = canvas, .dest = {}, .scale = 1, .smooth = false};
    }
    switch (settings.mode) {
        case AspectMode::native:
            return native_or_ratio(output, settings, false);
        case AspectMode::ratio:
            return native_or_ratio(output, settings, settings.ratio_w > 0 && settings.ratio_h > 0);
        case AspectMode::fixed:
            return fixed(output, settings);
        case AspectMode::fit:
            return fit(output, settings);
        case AspectMode::wide:
            return wide(output, settings);
    }
    return native_or_ratio(output, settings, false);
}

Presentation present_at(Size chosen, Size output, const ScalingSettings& settings) noexcept {
    if (chosen.w <= 0 || chosen.h <= 0 || output.w <= 0 || output.h <= 0 || chosen == output) {
        return compute_presentation(output, settings);
    }
    Presentation p = compute_presentation(chosen, settings);
    // The side that touches the screen's edge first gives the factor n / d.
    const bool width_limits = std::int64_t{output.w} * chosen.h <= std::int64_t{output.h} * chosen.w;
    const std::int64_t n = width_limits ? output.w : output.h;
    const std::int64_t d = width_limits ? chosen.w : chosen.h;
    const Size area{to_i32(chosen.w * n / d), to_i32(chosen.h * n / d)};
    const Rect at = centre(output, area);
    const auto edge = [&](std::int64_t v) { return floor_div(v * n, d); };
    const std::int64_t left = edge(p.dest.x);
    const std::int64_t top = edge(p.dest.y);
    p.dest = {to_i32(at.x + left), to_i32(at.y + top), to_i32(edge(std::int64_t{p.dest.x} + p.dest.w) - left),
              to_i32(edge(std::int64_t{p.dest.y} + p.dest.h) - top)};
    const std::int32_t k = p.dest.w / p.logical.w;
    const bool whole = k >= 1 && p.dest.w == p.logical.w * k && p.dest.h == p.logical.h * k;
    p.scale = whole ? k : 0;
    p.sharp = !whole && !p.smooth;
    return p;
}

Point unbend(const Presentation& p, Point window_pixel) noexcept {
    if (p.curve <= 0 || p.dest.empty()) {
        return window_pixel;
    }
    // Twice the distance of the pixel's centre from the picture's centre; dest.w and dest.h are the edges.
    const std::int64_t w = p.dest.w;
    const std::int64_t h = p.dest.h;
    const std::int64_t x = (2 * (std::int64_t{window_pixel.x} - p.dest.x)) + 1 - w;
    const std::int64_t y = (2 * (std::int64_t{window_pixel.y} - p.dest.y)) + 1 - h;
    const std::int64_t k = std::int64_t{std::min(p.curve, 100)} * kCurvePercentAtFull;  // of 10000
    const std::int64_t bent_x = x + ((x * k * y / h * y / h) / 10000);
    const std::int64_t bent_y = y + ((y * k * x / w * x / w) / 10000);
    // Back to the pixel that holds that centre (rounding down, also left of the picture).
    const auto pixel = [](std::int64_t twice, std::int64_t size) {
        const std::int64_t v = twice + size;
        return static_cast<std::int32_t>(v >= 0 ? v / 2 : -((1 - v) / 2));
    };
    return {p.dest.x + pixel(bent_x, w), p.dest.y + pixel(bent_y, h)};
}

Point window_to_logical(const Presentation& p, Point window_pixel) noexcept {
    window_pixel = unbend(p, window_pixel);
    if (p.dest.empty()) {
        return {};
    }
    // General form (also exact for fit): floor((x - dest.x) * logical.w / dest.w).
    const std::int64_t x = floor_div((std::int64_t{window_pixel.x} - p.dest.x) * p.logical.w, p.dest.w);
    const std::int64_t y = floor_div((std::int64_t{window_pixel.y} - p.dest.y) * p.logical.h, p.dest.h);
    return {to_i32(x), to_i32(y)};
}

Point drag_delta_logical(const Presentation& p, Point from_window, Point to_window) noexcept {
    const Point a = window_to_logical(p, from_window);
    const Point b = window_to_logical(p, to_window);
    return {b.x - a.x, b.y - a.y};
}

Point clamp_to_logical(const Presentation& p, Point logical) noexcept {
    return {std::clamp(logical.x, 0, std::max(p.logical.w - 1, 0)),
            std::clamp(logical.y, 0, std::max(p.logical.h - 1, 0))};
}

Point logical_to_window(const Presentation& p, Point logical) noexcept {
    if (p.logical.w <= 0 || p.logical.h <= 0) {
        return {p.dest.x, p.dest.y};
    }
    // Smallest window pixel that maps to `logical`: ceil(logical * dest / canvas).
    return {to_i32(p.dest.x + ceil_div(std::int64_t{logical.x} * p.dest.w, p.logical.w)),
            to_i32(p.dest.y + ceil_div(std::int64_t{logical.y} * p.dest.h, p.logical.h))};
}

}  // namespace openmoo2::render
