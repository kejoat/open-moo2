// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the player sees of the orders of a mod (#2847; Remake only): the question before one that binds, the note behind
// them with the way back, the switch that asks first. What happens stands in mod_orders.hpp.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "mod_orders.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/mod_orders_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// A press of a button on the page or a panel of a script: gives the orders and shows the note, or asks first. Without
// his permission it only says where that is given.
[[nodiscard]] ui::Transition press_in_window(Session& session, std::size_t script, const std::string& button,
                                             std::int64_t number);
// The note behind orders that were given; nothing = there is nothing to tell. What was ordered by itself and came to
// nothing is no news.
[[nodiscard]] std::optional<ui::Transition> orders_note(Session& session, const ModOrders& orders);
// What the buttons of that note have done so far.
struct NoteDone {
    enum class Back : std::uint8_t { no, went, failed } back = Back::no;
    bool stopped = false;
};
// The words of that note; the same whichever of its buttons came first.
[[nodiscard]] ui::ModOrdersNote note_of(const Session& session, const ModOrders& orders, NoteDone done = {});
// One of the two switches in the list of the scripts; the one for the start of a turn asks before it goes on.
[[nodiscard]] ui::Transition press_order_switch(Session& session, std::size_t script, OrderSwitch which);

}  // namespace openmoo2::app
