// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The keys for the ships of a fleet (#296): what they mark, and the order to the last destination.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>

#include "fleet_handlers.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/fleets_screen.hpp"

namespace openmoo2::app {

// Is every one of these ships at the star, or on its way or ordered there?
bool ships_bound_for(const save::SaveFile& save, const std::vector<std::uint16_t>& slots, std::size_t star) {
    return std::ranges::all_of(slots, [&](std::uint16_t slot) {
        if (slot >= save.ships.size()) {
            return false;
        }
        // Orbit (mode 0): the star itself; in transit (1): 500 + the goal; ordered to leave (2): 1000 + the goal.
        const save::Ship& ship = save.ships[slot];
        const int base = ship.mode == 0 ? 0 : (ship.mode == 1 ? 500 : 1000);
        return ship.mode <= 2 && static_cast<int>(ship.star_or_trip) - base == static_cast<int>(star);
    });
}

// Key: marks ships of the open fleet panel or fleets screen.
void Comforts::mark_ships(ui::FleetMark what) {
    OPENMOO2_LOG_DEBUG("app", "key: mark ships, kind {}", static_cast<int>(what));
    bool done = false;
    if (auto* panel = dynamic_cast<ui::FleetPanel*>(stack_.top())) {
        done = panel->mark(what);
    } else if (auto* screen = dynamic_cast<ui::FleetsScreen*>(stack_.top())) {
        done = screen->mark(what);
    }
    if (!done && what == ui::FleetMark::armed) {
        message("no ship for a fight here", "No ship here can be sent into a fight",
                "Hier ist kein kampffähiges Schiff für Befehle bereit");
    }
}

// Key: sends the marked ships where the last ones went.
void Comforts::send_to_last_destination() {
    auto* panel = dynamic_cast<ui::FleetPanel*>(stack_.top());
    auto* screen = dynamic_cast<ui::FleetsScreen*>(stack_.top());
    if (!session_.save || !session_.rules || (panel == nullptr && screen == nullptr)) {
        return;
    }
    if (!session_.last_destination) {
        message("no last destination", "No ship has been sent anywhere yet", "Noch kein Schiff wurde losgeschickt");
        return;
    }
    const std::vector<std::uint16_t> ships = panel != nullptr ? panel->marked_slots() : screen->selected_slots();
    if (ships.empty()) {
        message("no ship marked", "No ship is marked", "Kein Schiff ist markiert");
        return;
    }
    const std::size_t star = *session_.last_destination;
    // The star's name only when the player knows it.
    std::string name = session_.language == Language::german ? "Das letzte Ziel" : "The last destination";
    const auto view = session_galaxy_view(session_);
    if (view && event_place_known(session_, *view, {.place = EventPlace::star, .number = static_cast<int>(star)})) {
        name = data_name(session_, view->stars[star].name);
    }
    OPENMOO2_LOG_DEBUG("app", "key: send {} ships to the last destination, star {}", ships.size(), star);
    // Nothing to send when every marked ship is at that star or flies to it (#461).
    if (ships_bound_for(*session_.save, ships, star)) {
        message("ships already bound there", std::format("{}: already there or on the way", name),
                std::format("{}: schon dort oder unterwegs dorthin", name), star);
        return;
    }
    const auto plan = plan_ships(session_, ships, star);
    const auto before = session_.save;
    stack_.request(panel != nullptr ? panel->send_to(star) : screen->send_to(star));
    if (session_.save != before) {
        message("ships sent", std::format("{}: ships sent", name), std::format("{}: Schiffe unterwegs", name), star);
    } else if (panel != nullptr && plan && !plan->ok && plan->out_of_range) {
        // The fleets screen has a box for it; the panel only says so while the pointer is on the star.
        message("destination out of reach", std::format("{} is out of reach", name),
                std::format("{} ist außer Reichweite", name), star);
    }
}

// Key: the marked ships start or stop exploring by themselves.
void Comforts::toggle_exploring() {
    auto* panel = dynamic_cast<ui::FleetPanel*>(stack_.top());
    auto* screen = dynamic_cast<ui::FleetsScreen*>(stack_.top());
    if (panel == nullptr && screen == nullptr) {
        return;
    }
    const std::vector<std::uint16_t> ships = panel != nullptr ? panel->marked_slots() : screen->selected_slots();
    if (ships.empty()) {
        message("no ship marked", "No ship is marked", "Kein Schiff ist markiert");
        return;
    }
    OPENMOO2_LOG_DEBUG("app", "key: exploring switched for {} ships", ships.size());
    const ScoutReport report = toggle_scouts(session_, ships);
    const std::string words = scout_words(session_, report);
    if (words.empty()) {
        message("only warships explore", "Only warships can explore by themselves",
                "Nur Kriegsschiffe können selbst erkunden");
    } else {
        message("exploring switched", words, words);
    }
    if (panel != nullptr && report.sent > 0) {
        stack_.request(panel->renew());
    }
}

}  // namespace openmoo2::app
