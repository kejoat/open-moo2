// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a mod that asks for orders may know besides the facts of every window (#2847, docs/design/scripting.md section
// 13; Remake only): the things its orders can name. All of it comes from the person's own copy of the game.
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::app {

// Which record of the game stands behind each place of the lists in mods::WindowFacts. The program keeps these numbers
// for itself: no script ever gets one.
struct WindowKeys {
    std::vector<std::uint16_t> colonies{};
    std::vector<std::vector<std::int16_t>> lists{};  // the codes in the building list of each
    std::vector<std::uint8_t> empires{};
    std::vector<std::pair<std::uint8_t, std::uint16_t>> choices{};  // field and application
    std::vector<std::uint16_t> stars{};
    std::vector<std::vector<std::uint16_t>> fleets{};  // the ships of each
    std::vector<std::uint8_t> leaders{};
};

// Whether the ship carries a weapon: a scout does not guard a colony.
[[nodiscard]] bool armed_ship(const save::Ship& ship);
// Whether it stands in orbit of a star and waits for an order of this empire.
[[nodiscard]] bool waits_in_orbit(const save::Ship& ship, std::size_t empire);

// What the facts are fetched from, list by list, as long as somebody asks: his own copy of the game and what was made
// of it. Nothing in it is the game itself.
struct OrderSource {
    std::shared_ptr<const save::SaveFile> copy{};             // what save::copy_for made for `person`
    std::shared_ptr<sim::TurnState> state{};                  // the same as a state of the rules
    std::shared_ptr<const sim::ColoniesListView> colonies{};  // the list of his own from it
    std::shared_ptr<const sim::TurnRules> rules{};
    sim::PlayerId person = 0;
    sim::ViewOptions view{};  // raw rules: window_facts() always fills it with session_view_options(session)
};
// The facts with the tax rate alone; the lists come at the first question (mods::OrderFacts::need). `keys` gets the
// records behind each list together with it, so it has to live as long as the facts do, and so has the session.
[[nodiscard]] mods::OrderFacts order_facts(const Session& session, OrderSource source, WindowKeys& keys);

}  // namespace openmoo2::app
