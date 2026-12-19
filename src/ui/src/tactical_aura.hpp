// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What surrounds a ship on the tactical screen as long as it lasts (docs/re/tactical-animations.md "Stored energy").
#include <cstdint>
#include <string>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// The middle of a ship's cells from their corner, by hull class.
[[nodiscard]] std::int32_t tactical_ship_middle(std::int32_t hull);

// Returns what went wrong, empty if nothing did.
[[nodiscard]] std::string load_tactical_auras(Assets& assets, TacticalArt& art);

// Below the ship whose cells have their corner at `cell` (screen). `apart`: the ship of an animation, drawn over the
// others; its picture stands still.
void draw_tactical_energy(Surface& surface, const TacticalArt& art, const TacticalShip& ship, render::Point cell,
                          std::int32_t tick, bool apart);

}  // namespace openmoo2::ui
