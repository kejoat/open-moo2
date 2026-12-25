// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which part of the galaxy the map shows: zoom and scroll of the Remake's galaxy map (issue #164,
// docs/design/widescreen.md). The camera remembers the scale and the galaxy point in the middle, so it survives a
// turn end and a change of the window size. Presentation only, never part of a save.
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/map_layout.hpp"

namespace openmoo2::ui {

// An exact view of the seamless zoom (#600, map_glide.hpp).
struct FineView {
    double scale = 10.0;  // tenths of a galaxy unit per pixel, any value
    double x = 0.0;       // galaxy point in the middle of the map window
    double y = 0.0;
    friend bool operator==(const FineView&, const FineView&) = default;
};

// Which part of the galaxy the map shows.
struct MapCamera {
    std::uint16_t scale = 0;         // tenths of a galaxy unit per pixel (MapViewport::scale); 0 = the whole galaxy
    render::Point middle{};          // galaxy point in the middle of the map window (only with a scale)
    std::optional<FineView> fine{};  // the same exactly, only with the seamless zoom; `scale` and `middle` follow it
    friend bool operator==(const MapCamera&, const MapCamera&) = default;
};

// The galaxy the camera looks at.
struct MapExtent {
    std::int32_t width = 0;  // galaxy units
    std::int32_t height = 0;
    std::uint16_t whole_scale = 0;  // the scale that shows everything
    std::uint16_t saved_scale = 0;  // the same at 640x480, from the save; 0 = whole_scale
};

// The scale that shows the whole galaxy in this window: `whole_scale` for the original's shape, for a wide galaxy
// (#432) the closest one at which its width and height fit, so that it fills a wide window. On a canvas with more than
// 480 rows the original's shape is shown at the closest of the original's scales at which it fits (#503).
[[nodiscard]] std::uint16_t whole_scale_for(const MapExtent& extent, const MapLayout& layout) noexcept;

// The scale the camera shows; never further away than the whole galaxy (a window that became wider may show it closer).
[[nodiscard]] std::uint16_t scale_of(const MapCamera& camera, const MapExtent& extent) noexcept;

// The galaxy point of the map window's top-left corner. An axis that fits completely is centred; otherwise the view
// stays inside the galaxy.
[[nodiscard]] render::Point view_corner(const MapCamera& camera, const MapExtent& extent,
                                        const MapLayout& layout) noexcept;

// The scales from the closest to the whole galaxy: the original's 10, 15 and 20 below the whole-galaxy scale, then
// that.
[[nodiscard]] std::vector<std::uint16_t> map_scales(std::uint16_t whole_scale);

// One step closer (steps > 0) or further away (< 0) per step; the galaxy point under the map pixel `at` stays there as
// far as the galaxy's borders allow.
[[nodiscard]] MapCamera zoomed(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout,
                               std::int32_t steps, render::Point at) noexcept;
// Moves the view by canvas pixels (positive = to the right / down).
[[nodiscard]] MapCamera scrolled(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout,
                                 render::Point by) noexcept;

// Canvas pixels per press of an arrow key.
inline constexpr std::int32_t kMapScrollStep = 48;

// Canvas pixels per screen tick while the map scrolls at the window's edge (#437).
inline constexpr std::int32_t kMapEdgeStep = 8;
// Which way a pointer at `at` of a window of size `area` scrolls (-1, 0, 1 per axis): an edge is touched within
// `margin` pixels; a pointer outside the window scrolls nothing.
[[nodiscard]] render::Point edge_direction(render::Point at, render::Size area, std::int32_t margin) noexcept;

// Turns input into camera movements: wheel = zoom at the pointer, dragging = scroll, arrow keys = scroll.
class MapNavigator {
public:
    // True when the event belongs to the navigation (nothing else may react to it). `free_ground` tells whether a press
    // of the left button at the event's position may start a drag (no star, icon or button there).
    bool handle(const InputEvent& event, MapCamera& camera, const MapExtent& extent, const MapLayout& layout,
                bool free_ground);
    [[nodiscard]] bool dragging() const noexcept { return drag_.has_value(); }
    // The same input for the seamless zoom (#600): what it asks for, in pixels and 120ths of a wheel notch.
    struct Wish {
        bool taken = false;      // the event belongs to the navigation
        std::int32_t wheel = 0;  // positive = closer, about the event's position
        render::Point by{};      // scrolling, positive = right / down
    };
    [[nodiscard]] Wish read(const InputEvent& event, const MapLayout& layout, bool free_ground);
    void note_drag(bool moved) noexcept { dragged_ = dragged_ || moved; }
    // Another screen gets the release of the button: the map must not follow the pointer when it comes back.
    void end_drag() noexcept { drag_.reset(); }
    // The last drag moved the map.
    [[nodiscard]] bool dragged() const noexcept { return dragged_; }

private:
    struct Drag {
        MouseButton button = MouseButton::left;
        render::Point last{};
    };
    bool grab(const InputEvent& event, bool inside, bool free_ground) noexcept;
    bool let_go(const InputEvent& event) noexcept;
    std::optional<Drag> drag_;
    bool dragged_ = false;
};

}  // namespace openmoo2::ui
