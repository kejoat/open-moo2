// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The boxes the colony screen opens over itself (issue #264, docs/re/colony-screen.md "Boxes"): what a number consists
// of, the description of a building and the garrison.
#include <cstdint>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The colony on the screen: `game` has the colonists in the player's hand off their work.
struct ColonyOnScreen {
    Session& session;
    const save::SaveFile& game;
    std::uint16_t colony = 0;
    const ui::ColonyPanelArt& panel;
};

// The lines of a number's box in the player's own words: a tab, the value, a tab, what it is for.
[[nodiscard]] std::string colony_number_text(const ColonyOnScreen& at, ui::ColonyNumber number);
[[nodiscard]] ui::Transition colony_number_box(const ColonyOnScreen& at, ui::ColonyNumber number);
// The description of one building and the colony's ground troops.
[[nodiscard]] ui::Transition building_box(const ColonyOnScreen& at, std::uint8_t building);
[[nodiscard]] ui::Transition garrison_box(const ColonyOnScreen& at);

}  // namespace openmoo2::app
