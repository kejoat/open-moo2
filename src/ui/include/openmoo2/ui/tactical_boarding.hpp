// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The boxes after a boarding (issue #252, docs/re/tactical-boarding.md). After a capture order: the title, both sides'
// bonuses, the marines before the fight, killed and left, and what became of the ship. After a raid: the defence's
// bonus, one line for each part that was hit, and the marines killed on both sides. They lie over the battle screen and
// wait for a click when a human takes part, else they close by themselves.
#include <optional>
#include <string>

#include "openmoo2/sim/combat.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

namespace openmoo2::ui {

inline constexpr int kBoardingBoxTicks = 54;  // timer ticks of the box that closes by itself (the original's 0x36)

// What one box after a boarding, a raid or a lost ship shows.
struct TacticalBoardingBox {
    sim::BoardingReport report{};
    std::string name{};                     // the boarded ship's name, as the panel shows it
    std::optional<sim::RaidReport> raid{};  // set: the box of a raid, `report` is not used
    bool control = false;                   // the message that a monster has taken the ship (0x4c), nothing else
};

// The texts of the box in the player's language: message numbers 0x30, 0x31..0x33, 0x5c, 0x5d and 0x64.
[[nodiscard]] std::string boarding_result_text(const TacticalTexts& texts, int result);

// The lines of the box after a raid; messages 0x2b..0x2f, 0x15, 0x5c, 0x5d, 0x5e..0x61 and the technology name list.
[[nodiscard]] std::string raid_report_text(const TacticalTexts& texts, const sim::RaidReport& report);

// Draws the box over `surface` (the battle screen). Needs the panel art's notice box and fonts.
void draw_tactical_boarding(Surface& surface, const TacticalPanelArt& art, const TacticalBoardingBox& box);

}  // namespace openmoo2::ui
