// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The units of a missile, torpedo or fighter stack on the map (docs/re/tactical-animations.md "Missiles and
// torpedoes").
#include <vector>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

struct TacticalUnits {
    int kind = 1;  // of the weapon: 1 missile, 2 torpedo, 4 fighter
    int weapon = 0;
    int count = 0;     // the stack's number: four for each fighter
    int facing = 0;    // 0..15
    int stardate = 0;  // odd and even turns differ with two or three units
};
// How far each drawn unit is from the middle of the stack, in the order they are drawn (1 to 9 of them).
[[nodiscard]] std::vector<render::Point> tactical_formation(const TacticalUnits& units);

}  // namespace openmoo2::ui
