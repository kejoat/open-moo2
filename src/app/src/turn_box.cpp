// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "turn_box.hpp"

#include <optional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "settings_effects.hpp"

namespace openmoo2::app {

// Keeps the open star or fleet box when the key pressed ends the turn.
void keep_turn_box(Session& session, const ui::GalaxyMapScreen& map, const ui::InputEvent& event, const TurnBox& box) {
    if (map.ends_turn(event)) {
        OPENMOO2_LOG_TRACE("app", "turn box kept, fleet={} number {}", box.fleet, box.number);
        session.turn_box = box;
    }
}

// Opens the box kept over the turn end again.
ui::Transition open_turn_box(Session& session, ui::GalaxyMapScreen& map) {
    const auto box = std::exchange(session.turn_box, std::nullopt);
    if (!box || !session.save) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "turn box opened again, fleet={} number {}", box->fleet, box->number);
    if (!box->fleet) {
        return box->number < map.view().stars.size() ? box_at_once(map.open_star(box->number)) : ui::Transition::stay();
    }
    const auto fleet = save::fleet_of_slot(*session.save, map.view(), box->number);
    if (!fleet) {
        return ui::Transition::stay();  // the ship is gone
    }
    ui::Transition opened = box_at_once(map.open_fleet(*fleet));
    if (auto* panel = dynamic_cast<ui::FleetPanel*>(opened.next.get())) {
        panel->clear_marks();  // no ship is chosen any more
    }
    return opened;
}

// Has the map open it on its first tick.
void arm_turn_box(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (galaxy != nullptr && session.turn_box && !galaxy->has_start_prompt()) {
        galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return open_turn_box(session, self); });
    }
}

}  // namespace openmoo2::app
