// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The styles of the areas on the galaxy map that are made of shapes (map_area_shapes.cpp); those that follow the
// distance to the stars are in map_area_fields.cpp. All get a field of the right size that belongs to nobody.
#include <cstddef>

#include "openmoo2/ui/map_areas.hpp"

namespace openmoo2::ui {

// The width of the plan's box in pixels: the length of a row of the field.
[[nodiscard]] inline std::size_t row_length(const AreaPlan& plan) noexcept {
    return static_cast<std::size_t>(plan.box.x2 - plan.box.x1 + 1);
}

// The lines inside one empire's area are that much weaker than its border, in kLineLevels.
inline constexpr int kInnerLine = 2;

void hexagon_field(const AreaPlan& plan, AreaField& field);
void sector_field(const AreaPlan& plan, AreaField& field);
void corridor_field(const AreaPlan& plan, AreaField& field);

}  // namespace openmoo2::ui
