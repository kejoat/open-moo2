// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Scrolling the galaxy map at the window's edge (#437).
#include "openmoo2/app/edge_scroll.hpp"

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_camera.hpp"

namespace openmoo2::app {

void EdgeScroll::pointer(render::Point at, render::Size area, std::int32_t margin) noexcept {
    direction_ = ui::edge_direction(at, area, margin);
}

bool EdgeScroll::tick(ui::ScreenStack& stack, const ComfortFeatures& comforts) const {
    if (!comforts.edge_scroll || direction_ == render::Point{} || stack.empty()) {
        return false;
    }
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack.top());
    if (map == nullptr || !map->scroll_edge(direction_)) {
        return false;
    }
    OPENMOO2_LOG_TRACE("app", "map scrolled at the window edge: {},{}", direction_.x, direction_.y);
    return true;
}

}  // namespace openmoo2::app
