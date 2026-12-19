// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box after a boarding by a capture stack (issue #252, docs/re/tactical-boarding.md): the title, both sides'
// bonuses, the marines before the fight, killed and left, and what became of the ship. It lies over the battle screen
// and waits for a click when a human takes part, else it closes by itself.
#include <string>

#include "openmoo2/sim/combat.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

namespace openmoo2::ui {

inline constexpr int kBoardingBoxTicks = 54;  // timer ticks of the box that closes by itself (the original's 0x36)

struct TacticalBoardingBox {
    sim::BoardingReport report{};
    std::string name{};  // the boarded ship's name, as the panel shows it
};

// The texts of the box in the player's language: message numbers 0x30, 0x31..0x33, 0x5c, 0x5d and 0x64.
[[nodiscard]] std::string boarding_result_text(const TacticalTexts& texts, int result);

// Draws the box over `surface` (the battle screen). Needs the panel art's notice box and fonts.
void draw_tactical_boarding(Surface& surface, const TacticalPanelArt& art, const TacticalBoardingBox& box);

}  // namespace openmoo2::ui
