// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The choice of the part to enlarge (Classic, docs/re/galaxy-map.md "Zoom"): a frame follows the pointer over the map,
// ZOOM + makes it smaller, ZOOM - larger until the choice ends, a click enlarges, a right click ends it.
#include <cstdint>
#include <string_view>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The choice of the part of the map to zoom into.
class MapZoomScreen final : public Screen {
public:
    // `map` lies below and must outlive this screen.
    MapZoomScreen(GalaxyMapScreen& map, render::Point pointer) : map_(map), pointer_(pointer) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "map-zoom"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool disables_map() const noexcept override { return true; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kMapLargestCanvas; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;
    // Over the map only the frame, no pointer; over the bar and the panel the normal one (#956).
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;

    [[nodiscard]] render::ClipRect frame() const noexcept;

private:
    GalaxyMapScreen& map_;
    render::Point pointer_;
    PassClock passes_{};
    std::uint32_t pictures_ = 0;  // passes of the original since the screen opened
};

}  // namespace openmoo2::ui
