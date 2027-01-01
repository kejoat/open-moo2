// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen in the program (issue #246): it edits a copy of a design slot, BUILD sends the StoreDesign
// command; for a ship to refit BUILD hands the design back to the build screen, whose queue orders the refit.
#include "ship_design_flow.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/ship_design_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

namespace openmoo2::app {
namespace {

// What the working copies point into.
struct DesignSource {
    std::shared_ptr<const sim::TurnRules> rules{};
    std::vector<std::string> ship_names{};
};

// Rules and default ship names for the working copies.
Expected<std::shared_ptr<const DesignSource>, std::string> design_source(Session& session) {
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"ship design screen: no save, data or rule tables are loaded"};
    }
    look_for_missing_file(session);
    auto source = std::make_shared<DesignSource>();
    source->rules = design_screen_rules(session);
    if (session.files) {
        if (auto names = content::load_ship_names(*session.files)) {
            source->ship_names = std::move(*names);
        } else {
            // A design would be stored without a name (#541).
            tell_data_stop(session, DataStop::start, names.error());
            return Unexpected<std::string>{std::format("ship design: no default names: {}", names.error())};
        }
    }
    return std::shared_ptr<const DesignSource>{std::move(source)};
}

// The screen around one working copy of a design.
Expected<std::unique_ptr<ui::Screen>, std::string> make_screen(Session& session,
                                                               std::shared_ptr<const DesignSource> source,
                                                               sim::DesignEditor design,
                                                               ui::ShipDesignScreen::Open open,
                                                               ui::ShipDesignScreen::Store store) {
    auto art = ui::load_ship_design_art(*session.assets, {design.view()});
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen =
        std::make_unique<ui::ShipDesignScreen>(std::move(design), std::move(*art), std::move(open), std::move(store));
    screen->keep_alive(std::move(source));
    screen->set_memory(session.design_memory);
    if (session.program_is_remake()) {
        screen->set_own_boxes(true);
        screen->set_pictures([&session](int tech) { return ui::load_design_picture(*session.assets, tech); },
                             [&session] { return session.options.animations && !session.comforts.book_still; });
    }
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace

std::shared_ptr<const sim::TurnRules> design_screen_rules(const Session& session) {
    std::shared_ptr<const sim::TurnRules> rules = play_rules(session);
    const bool classic = session.program_is_classic();
    if (!rules || (classic && !rules->design.refit_price_shown)) {
        return rules;
    }
    auto own = std::make_shared<sim::TurnRules>(*rules);  // only what the screen shows
    if (classic) {
        own->design.refit_price_shown = false;  // #2737
    } else {
        own->design.race_traits_shown = true;  // #2313
        own->design.race_parsecs = rules->movement.fast_ships_bonus;
    }
    return own;
}

// The ship design screen on design slot `slot`.
Expected<std::unique_ptr<ui::Screen>, std::string> open_ship_design_screen(Session& session, int slot,
                                                                           std::function<void()> stored) {
    OPENMOO2_LOG_SCOPE("app::open_ship_design_screen", "viewer={} slot={}", session.viewer, slot);
    auto source = design_source(session);
    if (!source) {
        return Unexpected<std::string>{source.error()};
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    const auto load = [&session, source = *source](int k) {
        return save::to_design_editor(*session.save, session.viewer, k, source->rules->design, source->rules->combat,
                                      source->ship_names, session.save_name);
    };
    auto design = load(std::clamp(slot, 0, sim::kDesignScreenSlots - 1));
    if (!design) {
        return Unexpected<std::string>{design.error().message};
    }
    auto open = [load](int k) -> std::optional<sim::DesignEditor> {
        OPENMOO2_LOG_TRACE("app", "ship design: design slot {}", k);
        auto other = load(k);
        if (!other) {
            OPENMOO2_LOG_WARN("app", "{}", other.error().message);
            return std::nullopt;
        }
        return std::move(*other);
    };
    ui::ShipDesignScreen::Store store;
    // With Tactical Combat off the game designs the ships itself: the screen only shows them.
    if (state->options.tactical_combat_off == 0) {
        store = [&session, stored](const sim::DesignEditor& d) {
            OPENMOO2_LOG_DEBUG("app", "ship design: store slot {}", d.slot());
            const sim::CommandResult r = issue_command(
                session, sim::Command{.player = session.viewer,
                                      .order = sim::StoreDesign{.slot = static_cast<std::uint8_t>(d.slot()),
                                                                .design = d.spec()}});
            if (!r.ok()) {
                // The screen only builds what the rules allow, so this is a fault; the log has the reason.
                return ui::Transition::stay();
            }
            if (stored) {
                stored();
            }
            return ui::Transition::pop();
        };
    }
    return make_screen(session, *source, std::move(*design), std::move(open), std::move(store));
}

// The design screen for refitting `ship`; BUILD hands the design back.
Expected<std::unique_ptr<ui::Screen>, std::string> open_refit_design_screen(Session& session, std::uint16_t ship,
                                                                            ui::BuildScreen::DesignChosen chosen) {
    OPENMOO2_LOG_SCOPE("app::open_refit_design_screen", "viewer={} ship={}", session.viewer, ship);
    auto source = design_source(session);
    if (!source) {
        return Unexpected<std::string>{source.error()};
    }
    auto design = save::to_refit_editor(*session.save, session.viewer, ship, (*source)->rules->design,
                                        (*source)->rules->combat, (*source)->ship_names, session.save_name);
    if (!design) {
        return Unexpected<std::string>{design.error().message};
    }
    return make_screen(session, *source, std::move(*design), {},
                       [chosen = std::move(chosen)](const sim::DesignEditor& d) {
                           OPENMOO2_LOG_DEBUG("app", "refit design chosen");
                           chosen(d);
                           return ui::Transition::pop();
                       });
}

}  // namespace openmoo2::app
