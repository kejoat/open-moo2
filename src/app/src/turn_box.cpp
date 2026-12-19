// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "turn_box.hpp"

#include <optional>
#include <utility>

#include "openmoo2/save/fleets.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "settings_effects.hpp"

namespace openmoo2::app {

void keep_turn_box(Session& session, const ui::GalaxyMapScreen& map, const ui::InputEvent& event, const TurnBox& box) {
    if (map.ends_turn(event)) {
        session.turn_box = box;
    }
}

ui::Transition open_turn_box(Session& session, ui::GalaxyMapScreen& map) {
    const auto box = std::exchange(session.turn_box, std::nullopt);
    if (!box || !session.save) {
        return ui::Transition::stay();
    }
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

void arm_turn_box(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (galaxy != nullptr && session.turn_box && !galaxy->has_start_prompt()) {
        galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return open_turn_box(session, self); });
    }
}

}  // namespace openmoo2::app
