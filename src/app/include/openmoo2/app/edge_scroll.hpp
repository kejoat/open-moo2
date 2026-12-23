// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Remake (#437): the galaxy map scrolls while the pointer touches the edge of the window. A setting, off at first;
// only while the map itself is on top (no box open) and the zoomed view can still move.
#include <optional>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

// How near the edge counts: window pixels for the real pointer, game pixels for a scripted one.
inline constexpr std::int32_t kEdgeWindowMargin = 6;
inline constexpr std::int32_t kEdgeScriptMargin = 2;

class EdgeScroll {
public:
    // The pointer was seen at `at` of a window (or picture) of size `area`.
    void pointer(render::Point at, render::Size area, std::int32_t margin) noexcept;
    // The pointer left the window (or the window lost the focus).
    void left() noexcept { direction_ = {}; }
    // One screen tick; true when the map moved.
    bool tick(ui::ScreenStack& stack, const ComfortFeatures& comforts) const;

    [[nodiscard]] render::Point direction() const noexcept { return direction_; }

private:
    render::Point direction_{};  // -1, 0 or 1 per axis
};

}  // namespace openmoo2::app
