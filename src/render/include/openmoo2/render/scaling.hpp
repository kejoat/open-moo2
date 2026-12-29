// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Scaling rules of ADR 0004: how big the logical canvas (the 8-bit framebuffer) is for a given window, by which
// factor it is enlarged and where it sits in the window; plus the mapping of window pixels back to canvas pixels for
// the mouse. Pure integer functions, so every rule is unit-tested and identical on all platforms.
//
// Modes:
//   native  canvas = window / k with whole-number k = max(1, floor(window height / 540)) unless a zoom is set: the
//           monitor's own aspect ratio, widescreen shows more of the map (the default).
//   ratio   like native, but the canvas has a chosen aspect ratio (e.g. 4:3) and is centred with bars.
//   fixed   a fixed canvas (Classic 640x480, the reference mode of the comparison tests) at the largest whole-number
//           factor that fits, centred with bars.
//   fit     a fixed canvas stretched to the largest size that keeps its aspect ratio (not a whole number; smooth
//           filtering like a DOSBox window).
//   wide    Remake widescreen (docs/design/widescreen.md, tall-screens.md): a canvas as wide and high as the window
//           allows. The largest whole-number factor at which 640x480 fits, when that adds at most kMaxAddedRows rows;
//           else the window is filled with sharp scaling. A step chosen by the player (picture_steps) comes before
//           both. `logical` is the stage: everything the window shows; the canvas (widescreen_canvas_width,
//           widescreen_canvas_height) lies in its middle.
// Too-small windows never shrink the canvas below min_logical (native/ratio) or the fixed size. In native and ratio
// mode the picture is then larger than the window and centred, so the edges are cut off; a fixed canvas is shown whole,
// made smaller (#2270).
#include <cstdint>
#include <string_view>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

inline constexpr Size kClassicSize{640, 480};
// Window height per zoom step in the automatic rule (1080p -> 2, 1440p -> 2, 2160p -> 4).
inline constexpr std::int32_t kAutoZoomStep = 540;

// Widest canvas the screens fill by themselves: 21:9 needs 1148 columns at 1440p and 1280 at 1080p.
inline constexpr std::int32_t kMaxWideWidth = 1280;

// Most rows the automatic rule adds to the original's 480 (docs/design/tall-screens.md); 1920x1200 needs all of them.
inline constexpr std::int32_t kMaxAddedRows = 120;

// Longest side of the wide stage: any graphics card has room for such a picture. A window that would need more (about
// seventeen times as wide as high) keeps black beside it.
inline constexpr std::int32_t kLongestStage = 8192;

enum class AspectMode : std::uint8_t { native, ratio, fixed, fit, wide };

[[nodiscard]] std::string_view to_string(AspectMode mode) noexcept;

struct ScalingSettings {
    AspectMode mode = AspectMode::native;
    std::int32_t zoom = 0;     // whole-number zoom; 0 (or negative) = automatic rule; not in mode fit
    std::int32_t ratio_w = 4;  // mode ratio; non-positive values fall back to native
    std::int32_t ratio_h = 3;
    Size fixed_size = kClassicSize;   // modes fixed and fit; non-positive sides fall back to kClassicSize
    Size min_logical = kClassicSize;  // modes native and ratio: smallest canvas the UI needs
    bool fill = false;                // mode wide: 480 rows as high as the window, also when a whole number would do
};

struct Presentation {
    Size logical{};          // canvas (framebuffer) size
    Rect dest{};             // canvas position and size in window pixels; empty when the window has no area
    std::int32_t scale = 1;  // whole-number factor (dest = logical * scale); 0 when it is not a whole number
    bool smooth = false;     // linear filtering (fit mode only); nearest neighbour otherwise
    bool sharp = false;      // mode wide, not a whole number: enlarge to the next whole number, then reduce smoothly
    // Curve of the old monitor look in percent (#307): the picture bulges, and the mouse is mapped to what is seen.
    std::int32_t curve = 0;
    bool chosen = false;  // mode wide: the scale is the player's step, not the automatic one (#454)
    friend bool operator==(const Presentation&, const Presentation&) = default;
};

// Width of the canvas inside a stage of mode wide: even, 640 .. kMaxWideWidth.
[[nodiscard]] std::int32_t widescreen_canvas_width(Size stage) noexcept;
// Its partner for the height (docs/design/tall-screens.md): 480 or more, also odd.
[[nodiscard]] std::int32_t widescreen_canvas_height(Size stage) noexcept;

// The size of the picture chosen by the player (#454, docs/design/tall-screens.md "Step 10"): the whole-number scales
// that make sense in a window. The largest at which 640x480 fits, so that no button is lost; the smallest that gives a
// picture of at most kMostChosenDots, so that letters can be read and drawing stays quick enough.
inline constexpr std::int64_t kMostChosenDots = std::int64_t{2560} * 1200;
struct PictureSteps {
    std::int32_t smallest = 0;  // both 0 = the window has none
    std::int32_t largest = 0;
    friend bool operator==(const PictureSteps&, const PictureSteps&) = default;
};
[[nodiscard]] PictureSteps picture_steps(Size output) noexcept;

// How large a dot of the picture is, in tenths of a window pixel, rounded: 20 = twice, 15 = one and a half times.
[[nodiscard]] std::int32_t scale_in_tenths(const Presentation& presentation) noexcept;

// ADR 0004 automatic zoom: max(1, floor(height / 540)).
[[nodiscard]] std::int32_t auto_zoom(std::int32_t output_height) noexcept;

// output = drawable size of the window in pixels (not points; high-DPI aware).
[[nodiscard]] Presentation compute_presentation(Size output, const ScalingSettings& settings) noexcept;

// The picture of a chosen resolution on a screen of another size (#536): laid out as on a screen of `chosen`, then
// enlarged to the largest size that keeps its shape, centred with bars. The dots are enlarged only once, so their edges
// stay sharp. An empty `chosen` = compute_presentation(output, settings).
[[nodiscard]] Presentation present_at(Size chosen, Size output, const ScalingSettings& settings) noexcept;

// The bulge of the picture at curve 100: a point at the edge's middle stays, a corner moves 8 % further out.
inline constexpr std::int32_t kCurvePercentAtFull = 8;

// The window pixel whose content is shown at `window_pixel` of a curved picture (the shader's own formula, in whole
// numbers). Points near the corners land outside dest: there the screen is black.
[[nodiscard]] Point unbend(const Presentation& presentation, Point window_pixel) noexcept;

// Window pixel -> canvas pixel (floor, so every window pixel maps to exactly one canvas pixel). Not clamped: the
// result lies outside the canvas when the window pixel is on a bar. Returns {0, 0} for an empty dest.
[[nodiscard]] Point window_to_logical(const Presentation& presentation, Point window_pixel) noexcept;

// Canvas-pixel movement between two window pixels (a drag): the difference of the two window_to_logical results, so it
// makes the per-frame steps add up exactly.
[[nodiscard]] Point drag_delta_logical(const Presentation& presentation, Point from_window, Point to_window) noexcept;

// Clamps a canvas point to the canvas (for a game-drawn mouse cursor).
[[nodiscard]] Point clamp_to_logical(const Presentation& presentation, Point logical) noexcept;

// Top-left window pixel of a canvas pixel (inverse of window_to_logical for the first pixel of each block).
[[nodiscard]] Point logical_to_window(const Presentation& presentation, Point logical) noexcept;

}  // namespace openmoo2::render
