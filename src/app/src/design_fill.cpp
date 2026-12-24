// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The key that fills the free ship design slots (#700, design_fill.hpp) and what it tells the player.
#include "openmoo2/app/design_fill.hpp"

#include <algorithm>
#include <format>
#include <sstream>
#include <string>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

namespace openmoo2::app {
namespace {

// Who stored designs in the viewer's slots, read out of the journal ("<stardate> design|design-fill <empire> <slot>
// ...").
struct SlotHistory {
    sim::DesignSlots player{};
    sim::DesignSlots filled{};
};
SlotHistory slot_history(const Session& session) {
    SlotHistory out;
    for (const std::string& line : session.journal) {
        std::istringstream words(line);
        std::string date;
        std::string kind;
        int empire = -1;
        int slot = -1;
        if (!(words >> date >> kind) || (kind != "design" && kind != "design-fill") || !(words >> empire >> slot) ||
            empire != static_cast<int>(session.viewer) || slot < 0 || slot >= sim::kDesignScreenSlots) {
            continue;
        }
        (kind == "design" ? out.player : out.filled)[static_cast<std::size_t>(slot)] = true;
    }
    return out;
}

sim::DesignSlots free_slots(const Session& session, const sim::RecordTable& players) {
    const SlotHistory history = slot_history(session);
    // No order of the player means a design of the program only where none can be missing: the save of a very long game
    // drops the oldest (#670). In doubt a design is the player's.
    const bool ours =
        (session.origin.empty() || session.origin == save::kOriginNewGame) && save::journal_is_whole(session.journal);
    sim::DesignSlots out{};
    for (std::size_t k = 0; k < out.size(); ++k) {
        out[k] = sim::design_slot_empty(players, session.viewer, static_cast<int>(k)) ||
                 (!history.player[k] && (ours || history.filled[k]));
    }
    return out;
}

}  // namespace

sim::DesignSlots free_design_slots(const Session& session) {
    if (!session.save) {
        return {};
    }
    const auto state = save::to_turn_state(*session.save, session.save_name);
    return state && session.viewer < state->num_players ? free_slots(session, state->players) : sim::DesignSlots{};
}

DesignFillReport fill_free_designs(Session& session, std::optional<int> open) {
    OPENMOO2_LOG_SCOPE("app::fill_free_designs", "viewer={} open={}", session.viewer, open.value_or(-1));
    using Stop = DesignFillReport::Stop;
    if (!session.comforts.design_fill || session.game_mode != save::SidecarMode::modern) {
        return {.stop = Stop::off};
    }
    if (!session.save || !session.rules) {
        return {.stop = Stop::no_data};
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state || session.viewer >= state->num_players) {
        OPENMOO2_LOG_WARN("app", "design slots not filled: {}", state ? "no such empire" : state.error().message);
        return {.stop = Stop::no_data};
    }
    if (state->options.tactical_combat_off != 0) {
        return {.stop = Stop::game_designs};
    }
    DesignFillReport report;
    sim::DesignSlots free = free_slots(session, state->players);
    if (open && *open >= 0 && *open < sim::kDesignScreenSlots) {
        report.kept_open = std::exchange(free[static_cast<std::size_t>(*open)], false);
    }
    report.free = static_cast<int>(std::ranges::count(free, true));
    if (report.free == 0) {
        return report;
    }
    // The names of the ships are the player's own data: without them no design (#541).
    look_for_missing_file(session);
    std::string error = fill_ship_texts(session, *state);
    if (error.empty()) {
        error = fill_ship_names(session, *state);
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("app", "design slots not filled: {}", error);
        tell_data_stop(session, DataStop::order, error);
        report.stop = Stop::no_data;
        return report;
    }
    sim::DesignState designs;
    designs.players = state->players;
    designs.ships = state->ships;
    designs.num_ships = state->num_ships;
    designs.num_players = state->num_players;
    designs.stardate = static_cast<int>(state->stardate);
    designs.tactical_off = 0;
    designs.ship_names = &state->ship_names;
    designs.scout_name = state->scout_name;
    const auto rules = session_turn_rules(session);
    for (sim::DesignFill& fill : sim::plan_design_fill(rules->design, rules->combat, designs, session.viewer, free)) {
        const auto result = issue_command(
            session, sim::Command{.player = session.viewer,
                                  .order = sim::StoreDesign{
                                      .slot = fill.slot, .design = std::move(fill.design), .filled = true}});
        report.filled += result.ok() ? 1 : 0;
    }
    OPENMOO2_LOG_INFO("app", "{} of {} free design slots filled", report.filled, report.free);
    return report;
}

// The key on the design screen; false = the screen keeps it (a name is typed, a box is open, a refit).
bool Comforts::fill_designs() {
    auto* screen = dynamic_cast<ui::ShipDesignScreen*>(stack_.top());
    if (screen == nullptr || !screen->shows_slot()) {
        return false;
    }
    using Stop = DesignFillReport::Stop;
    const DesignFillReport r =
        fill_free_designs(session_, screen->edited() ? std::optional{screen->design().slot()} : std::nullopt);
    switch (r.stop) {
        case Stop::off:
            return false;
        case Stop::no_data:
            return true;  // the notice about the file follows, or the log has the reason
        case Stop::game_designs:
            message("the game designs the ships", "The game designs the ships itself",
                    "Das Spiel entwirft die Schiffe selbst");
            return true;
        case Stop::none:
            break;
    }
    if (r.filled > 0) {
        screen->slots_changed();
        message("design slots filled",
                r.filled == 1 ? "1 free slot filled" : std::format("{} free slots filled", r.filled),
                r.filled == 1 ? "1 freier Entwurf gefüllt" : std::format("{} freie Entwürfe gefüllt", r.filled));
    } else if (r.free > 0) {
        message("free designs up to date", "The free slots are up to date", "Die freien Entwürfe sind aktuell");
    } else if (r.kept_open) {
        message("free slot is being changed", "Only this slot is free, and you are changing it",
                "Nur dieser Entwurf ist frei, und du änderst ihn gerade");
    } else {
        message("no free design slot", "No free slot: all designs count as yours",
                "Kein Entwurf frei: Alle zählen als deine");
    }
    return true;
}

}  // namespace openmoo2::app
