// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The star box or fleet panel that is open while the turn ends is open again on the next turn's map, after the reports,
// as in the original (docs/re/galaxy-map.md "With a box open"). The turn builds the map anew, so the session remembers
// what the box showed.
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The fleet an open panel shows: another one after an order.
struct ShownFleet {
    std::size_t icon = 0;                 // its number in the view's fleet list, which an order builds anew
    std::optional<std::uint16_t> ship{};  // one of its ships
    // false in Classic: closed for another window in the same turn, the panel comes back as it was opened (#1250)
    bool follow = true;
    std::optional<std::uint16_t> last{};  // one of the ships shown after the last order

    void show(std::optional<std::size_t> now, std::uint16_t first) {
        icon = now.value_or(icon);
        ship = follow ? std::optional{first} : ship;
        last = first;
    }
    // Over TURN the panel stays with the ships it shows, in both modes (docs/re/fleet-panel.md "Over TURN", #1396).
    [[nodiscard]] TurnBox over_turn() const { return {.fleet = true, .number = last.value_or(ship.value_or(0))}; }
};

// A click or key that a box over the map passes to the map: when it ends the turn the box is remembered.
void keep_turn_box(Session& session, const ui::GalaxyMapScreen& map, const ui::InputEvent& event, const TurnBox& box);

// Opens the remembered box (once), or a stay.
[[nodiscard]] ui::Transition open_turn_box(Session& session, ui::GalaxyMapScreen& map);

// The new map opens it at once when it has nothing else to show first.
void arm_turn_box(Session& session, ui::Screen& map);

}  // namespace openmoo2::app
