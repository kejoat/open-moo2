// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Filling ship designs (#700, #1053, design_fill.hpp) and what the player is told about it.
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
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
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

DesignFillReport fill_free_designs(Session& session) {
    OPENMOO2_LOG_SCOPE("app::fill_free_designs", "viewer={}", session.viewer);
    using Stop = DesignFillReport::Stop;
    if (!session.comforts.design_fill || session.program_is_classic()) {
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
    const sim::DesignSlots free = free_slots(session, state->players);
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
    const auto rules = play_rules(session);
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

int best_production(const sim::ColoniesListView& colonies) noexcept {
    int best = 0;
    for (const sim::ColoniesListRow& row : colonies.rows) {
        best = std::max(best, int{row.industry} - row.view.production[1].spent);  // the upkeep builds nothing (#1706)
    }
    return best;
}

FillWords ship_fill_words(const sim::ShipFill& fill, int most_cost, int price, bool room) {
    if (fill.weapons == 0 && fill.systems == 0 && fill.rows_full && room) {
        return {"All weapon rows are taken: use the plus buttons",
                "Alle Waffenzeilen sind belegt: Nimm die Plus-Knöpfe"};
    }
    if (fill.weapons == 0 && fill.systems == 0) {
        return fill.money
                   ? FillWords{std::format("Nothing added: this ship already costs what your best colony builds in {} "
                                           "turns",
                                           kFillTurns),
                               std::format("Nichts dazu: Dieses Schiff kostet schon, was deine beste Kolonie in {} "
                                           "Spielzügen baut",
                                           kFillTurns)}
                   : FillWords{"Nothing more fits into this ship", "In dieses Schiff passt nichts mehr"};
    }
    FillWords out;
    out.english = std::format("Ship filled: {} weapon{}, {} system{}", fill.weapons, fill.weapons == 1 ? "" : "s",
                              fill.systems, fill.systems == 1 ? "" : "s");
    out.german = std::format("Schiff gefüllt: {} Waffe{}, {} System{}", fill.weapons, fill.weapons == 1 ? "" : "n",
                             fill.systems, fill.systems == 1 ? "" : "e");
    if (fill.money && room && price <= most_cost) {
        out.english += std::format("\nSpace is left: it costs no more than your best colony builds in {} turns ({})",
                                   kFillTurns, most_cost);
        out.german += std::format(
            "\nPlatz ist frei: Es kostet nicht mehr, als deine beste Kolonie in {} Spielzügen "
            "baut ({})",
            kFillTurns, most_cost);
    } else if (fill.money && room) {
        out.english += std::format("\nSpace is left: the ship is dear, your best colony builds only {} in {} turns",
                                   most_cost, kFillTurns);
        out.german += std::format(
            "\nPlatz ist frei: Das Schiff ist teuer, deine beste Kolonie baut in {} Spielzügen "
            "nur {}",
            kFillTurns, most_cost);
    }
    return out;
}

// The rest of the ship on the design screen, by the key, the button DEFAULT or the line in the two windows.
void Comforts::fill_ship(sim::DesignEditor& design) {
    const sim::ColoniesListView* list = colonies();
    const int most = list != nullptr ? kFillTurns * best_production(*list) : 0;
    const sim::ShipFill done = sim::fill_ship(design, most);
    OPENMOO2_LOG_INFO("app", "design slot {} filled: {} weapons and {} systems more, cost {} of {}", design.slot(),
                      done.weapons, done.systems, design.price(), most);
    const sim::ShipDesignView view = design.view();
    const bool room = 10 * (view.hull_space - view.space_used) >= view.hull_space;  // less is not worth a word
    const FillWords words = ship_fill_words(done, most, design.price(), room);
    message("the ship on the design screen filled", words.english, words.german);
}

// The key on the design screen; false = the screen keeps it (a name is typed, a box is open).
bool Comforts::press_fill_ship() {
    auto* screen = dynamic_cast<ui::ShipDesignScreen*>(stack_.top());
    if (screen == nullptr) {
        return false;
    }
    if (!screen->builds() && screen->shows_slot()) {
        tell_game_designs();
        return true;
    }
    return screen->press_fill();
}

void Comforts::tell_game_designs() {
    message("the game designs the ships", "The game designs the ships itself", "Das Spiel entwirft die Schiffe selbst");
}

// Its BUILD is dark there, and without a word nobody knows why. A help box over the screen does not bring it again.
void Comforts::look_at_design(const ui::Screen* top) {
    const auto* screen = dynamic_cast<const ui::ShipDesignScreen*>(top);
    if (screen == nullptr) {
        design_told_ = design_told_ && dynamic_cast<const ui::GalaxyMapScreen*>(top) == nullptr;
    } else if (!design_told_ && !screen->builds() && session_.program_is_remake()) {
        design_told_ = true;
        tell_game_designs();
    }
}

// The free designs, from the build screen. The screen shows the new ones at once.
void Comforts::fill_designs() {
    using Stop = DesignFillReport::Stop;
    const DesignFillReport r = fill_free_designs(session_);
    switch (r.stop) {
        case Stop::off:
        case Stop::no_data:
            return;  // the notice about the file follows, or the log has the reason
        case Stop::game_designs:
            tell_game_designs();
            return;
        case Stop::none:
            break;
    }
    if (r.filled > 0) {
        if (auto* screen = dynamic_cast<ui::BuildScreen*>(stack_.top())) {
            screen->show_designs();
        }
        message("design slots filled",
                r.filled == 1 ? "1 free slot filled" : std::format("{} free slots filled", r.filled),
                r.filled == 1 ? "1 freier Entwurf gefüllt" : std::format("{} freie Entwürfe gefüllt", r.filled));
    } else if (r.free > 0) {
        message("free designs up to date", "The free slots are up to date", "Die freien Entwürfe sind aktuell");
    } else {
        message("no free design slot", "No free slot: all designs count as yours",
                "Kein Entwurf frei: Alle zählen als deine");
    }
}

}  // namespace openmoo2::app
