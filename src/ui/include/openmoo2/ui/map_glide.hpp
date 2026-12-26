// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The seamless zoom of the Remake's galaxy map (#600, docs/design/widescreen.md "Seamless zoom"), a setting that is off
// at first: the scale is any value, and the map glides to its goal in a short, even movement that keeps the galaxy
// point under the pointer where it is. Presentation only, never part of a save.
#include <cstdint>

#include "openmoo2/ui/map_camera.hpp"

namespace openmoo2::ui {

// The closest scale (tenths of a galaxy unit per pixel): nearly three times as close as the original's closest one.
inline constexpr double kClosestFineScale = 3.6;
// How much closer one notch of the wheel brings the map. Four of them are a little more than from 30 to 15.
inline constexpr double kWheelFactor = 1.25;
// inputs of the wheel count in these parts of a notch (InputEvent::wheel_part).
inline constexpr std::int32_t kWheelParts = 120;

// An exact point: of the galaxy or, in pixels, of the canvas.
struct FinePoint {
    double x = 0.0;
    double y = 0.0;
    friend bool operator==(const FinePoint&, const FinePoint&) = default;
};
// The galaxy point at the map window's corner.
[[nodiscard]] FinePoint fine_corner(const FineView& view, const MapLayout& layout) noexcept;

// The view a camera asks for, whichever way it holds it.
[[nodiscard]] FineView fine_view(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout) noexcept;
// True when the view shows the whole galaxy: it is then drawn exactly as without the seamless zoom.
[[nodiscard]] bool shows_whole(const FineView& view, const MapExtent& extent) noexcept;
// The camera that asks for `view`; the empty one for the whole galaxy.
[[nodiscard]] MapCamera fine_camera(const FineView& view, const MapExtent& extent) noexcept;
// The nearest of the original's steps, for the moment the setting is switched off.
[[nodiscard]] MapCamera stepped_camera(const MapCamera& camera, const MapExtent& extent,
                                       const MapLayout& layout) noexcept;

// Keeps scale and place inside the limits. Beside the galaxy there may be as many pixels of empty space as in the whole
// view and no more: so no zoom that starts there has to push the galaxy away from the pointer, and every way out ends
// exactly at the whole view.
[[nodiscard]] FineView kept_inside(FineView view, const MapExtent& extent, const MapLayout& layout) noexcept;

// The next scale ZOOM + (direction 1) or ZOOM - (-1) stops at: the original's scales and one between 10 and the
// closest.
[[nodiscard]] double next_stop(double scale, int direction, const MapExtent& extent) noexcept;

// The scale whose pictures (stars, icons, names) belong to a fine scale: the original's next one further away, at most
// the whole galaxy's.
[[nodiscard]] std::uint16_t picture_scale(double scale, std::uint16_t whole_scale) noexcept;

// The view on its way to its goal. The movement is that of a critically damped spring on the logarithm of the scale:
// it starts softly, never swings over, and more notches on the way add up without a jerk.
class MapGlide {
public:
    // Shows this view at once; nothing moves any more.
    void show(const FineView& view) noexcept;
    // Multiplies the goal's scale by `factor` (below 1 = closer) about the canvas point `at`; `at_once`: no movement.
    void zoom(double factor, FinePoint at, bool at_once, const MapExtent& extent, const MapLayout& layout) noexcept;
    // Moves the view by whole canvas pixels (positive = right / down), also on the way; the zoom goes on. True when it
    // moved.
    bool pan(render::Point by, const MapExtent& extent, const MapLayout& layout) noexcept;
    // One step of the screen clock; true while the view moves.
    bool tick(const MapExtent& extent, const MapLayout& layout) noexcept;
    // Stays where the view is now.
    void rest() noexcept { show(shown_); }

    [[nodiscard]] bool moving() const noexcept { return moving_; }
    [[nodiscard]] const FineView& shown() const noexcept { return shown_; }
    [[nodiscard]] const FineView& goal() const noexcept { return goal_; }

private:
    void aim(double goal_scale, const MapExtent& extent, const MapLayout& layout) noexcept;
    [[nodiscard]] FineView about_anchor(double scale, const MapExtent& extent, const MapLayout& layout) const noexcept;
    FineView shown_{};
    FineView goal_{};
    FinePoint anchor_{};  // pixels from the view's corner to the place that keeps its galaxy point
    FinePoint under_{};   // that point
    double speed_ = 0.0;  // of the scale's logarithm, per tick
    bool moving_ = false;
};

}  // namespace openmoo2::ui
