// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "fleet_handlers.hpp"

#include "game_inputs.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/fleet_details.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/ship_window.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"

namespace openmoo2::app {

bool captured_label_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.captured_label");
}
namespace {

// The boxes belong to the group of screens around the map.
constexpr std::uint8_t kNoteBase = ui::box_text_base(ui::kNoticeKindBase, 0);
constexpr std::uint8_t kQuestionBase = ui::box_text_base(ui::kQuestionKindBase, 0);

ui::Transition failed_box(Session& session, const std::string& error) {
    return cannot_open(session, error);
}

}  // namespace

// A string of the data's H table; "" when missing.
std::string h_text_of(Session& session, std::size_t number) {
    const auto h = session.assets->h_strings();
    const auto text = h ? (*h)->at(number) : Expected<std::string_view, formats::TextError>{std::string_view{}};
    return text ? std::string{*text} : std::string{};
}

// The plain notice, warning and yes/no boxes of the fleet screens.
ui::Transition note_box(Session& session, std::string text, render::Point shift) {
    // Without the player's data there is no box to draw: a start that lacks them says its own words (#2078).
    if (!session.assets) {
        OPENMOO2_LOG_WARN("app", "notice box not shown, no data are open");
        return ui::Transition::stay();
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {  // no cannot_open: its notice comes in this very box
        OPENMOO2_LOG_WARN("app", "notice box: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, std::move(text), kNoteBase, shift));
}

ui::Transition warning_box(Session& session, std::string text) {
    auto palette = session.assets->font_palette(0);
    if (!palette) {
        return failed_box(session, palette.error());
    }
    auto art = ui::load_warning_box_art(*session.assets, (*palette)->colours);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return failed_box(session, !art ? art.error() : fonts.error());
    }
    return ui::Transition::push(std::make_unique<ui::WarningBoxScreen>(*art, *fonts, std::move(text)));
}

ui::Transition question_box(Session& session, std::string text, std::function<ui::Transition(bool yes)> answer) {
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return failed_box(session, !art ? art.error() : fonts.error());
    }
    auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, std::move(text), nullptr, kQuestionBase);
    box->set_follow_up(std::move(answer));
    return ui::Transition::push(std::move(box));
}

std::string monster_name(Session& session, int owner) {
    return ui::monster_name(*session.assets, owner);
}

// The monster at a star the player is told of; none for one he does not see.
std::optional<int> known_guard(const Session& session, int star) {
    return save::known_guard(*session.save, session.viewer, star, session.save_name, session_view_options(session));
}

// For the damage bars: the ships an order of another person has taken off the map in this turn, as they were (#1617).
static void show_ships_of_others(const Session& session, sim::RecordTable& ships) {
    if (session_view_options(session).orders_of_others_hidden) {
        save::show_gone_ships(*session.save, ships, session.viewer);
    }
}

// The fleets view of the current save, with details when the rule tables are there.
Expected<sim::FleetsView, std::string> fleets_view_of(Session& session) {
    auto view = save::to_fleets_view(*session.save, session.viewer, session.save_name, session_view_options(session));
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    if (session.rules) {
        auto state = save::to_turn_state(*session.save, session.save_name);
        if (!state) {
            return Unexpected<std::string>{state.error().message};
        }
        show_ships_of_others(session, state->ships);
        sim::fill_fleet_details(*view, *state, *play_rules(session), session_view_options(session).unmet_hidden);
    }
    show_names(session, *view);
    return std::move(*view);
}

// Hull names and ship hits for the fleet panel.
void fill_panel_facts(Session& session, sim::FleetPanelView& view) {
    if (session.program_is_classic()) {
        view.light_as_original();
    }
    if (auto tech = session.assets->shown_tech_names()) {
        constexpr std::size_t kHullNames = 542, kHullClasses = 6;
        for (std::size_t k = kHullNames; k < std::min(kHullNames + kHullClasses, (*tech)->size()); ++k) {
            view.hull_names.push_back((**tech)[k]);
        }
    }
    if (!session.rules) {
        return;
    }
    if (auto state = save::to_turn_state(*session.save, session.save_name)) {
        show_ships_of_others(session, state->ships);
        sim::fill_ship_hits(view.ships, *state, *play_rules(session),
                            session_view_options(session).unmet_hidden ? int{view.viewer} : -1);
    }
}

// The window of one ship; renaming is an order.
ui::Transition open_ship_window(Session& session, std::uint16_t ship, const std::vector<sim::LeaderStep>& steps,
                                std::function<void()> renamed) {
    if (!session.save || !session.assets || !session.rules) {
        return ui::Transition::stay();
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return failed_box(session, state.error().message);
    }
    const auto rules = play_rules(session);
    const log::Mark mark{"[preview, nothing is changed] "};
    if (!steps.empty()) {
        state->movement_shell.nebulae_asked = true;  // the window shows no trip
        (void)sim::apply_command(*state, *rules,
                                 sim::Command{.player = session.viewer, .order = sim::LeaderOrders{.steps = steps}});
    }
    sim::ShipWindowView view = sim::campaign_ship_window(*state, *rules, ship);
    if (session.scanned_captured && !captured_label_fixed(session)) {
        view.record.w8(0, sim::sf::departed, 1);  // the original's loader for the map leaves this byte (0x4CB1E)
    }
    auto art = ui::load_ship_window_art(*session.assets, view);
    if (!art) {
        return failed_box(session, art.error());
    }
    auto rename = [&session, ship, renamed = std::move(renamed)](const std::string& name) {
        OPENMOO2_LOG_DEBUG("app", "ship window: rename ship {}", ship);
        const auto result = issue_command(
            session, sim::Command{.player = session.viewer, .order = sim::RenameShip{.ship = ship, .name = name}});
        if (result.ok() && renamed) {
            renamed();
        }
    };
    auto window = std::make_unique<ui::ShipWindowScreen>(std::move(view), std::move(*art), std::move(rename));
    if (session.program_is_remake()) {
        window->centre_name();  // Classic keeps the original's places
    }
    return ui::Transition::push(std::move(window));
}

// The scan of a ship during a battle.
std::function<ui::Transition(const sim::TacticalState& state, int ship)> battle_scan(Session& session) {
    return [&session](const sim::TacticalState& state, int ship) {
        if (!session.assets || !session.rules) {
            return ui::Transition::stay();
        }
        session.scanned_captured = state.combat.ships.u8(ship, sim::sf::departed) == 1;
        const auto rules = play_rules(session);  // with the repairs of this game
        auto window = ui::battle_ship_window(*session.assets, state, rules->combat, rules->design, ship,
                                             rules->movement.fast_ships_bonus);
        if (window && session.program_is_remake()) {
            (*window)->centre_name();  // as on the map
        }
        return window ? ui::Transition::push(std::move(*window)) : failed_box(session, window.error());
    };
}

// What the fleets screen asks the game.
ui::FleetsHooks fleets_hooks(Session& session) {
    ui::FleetsHooks hooks;
    if (!session.rules) {
        return hooks;  // without the rule tables the screen only shows
    }
    hooks.fix_scrap_message = rule_option_on(session, "fix.ui.scrap_message");
    hooks.fix_values_in_sentences = rule_option_on(session, "fix.ui.values_in_sentences");
    hooks.fix_scroll_bar = rule_option_on(session, "fix.ui.fleet_scroll_bar");
    hooks.original_fields = session.program_is_classic();
    hooks.names_unknown_star = hooks.original_fields;
    hooks.english_joint = hooks.original_fields || !session.assets || session.assets->language() == 0;
    hooks.black_hole_first = hooks.original_fields;
    hooks.fix_relocate_all = rule_option_on(session, "fix.ui.relocate_unexplored");
    hooks.revision = [&session] { return session.revision; };
    hooks.load = [&session]() -> std::optional<std::pair<sim::FleetsView, std::shared_ptr<const ui::FleetsArt>>> {
        auto view = fleets_view_of(session);
        if (!view) {
            OPENMOO2_LOG_WARN("app", "fleets screen: {}", view.error());
            return std::nullopt;
        }
        auto art = ui::load_fleets_art(*session.assets, *view);
        if (!art) {
            OPENMOO2_LOG_WARN("app", "fleets screen: {}", art.error());
            return std::nullopt;
        }
        return std::pair{std::move(*view), std::move(*art)};
    };
    hooks.plan = [&session](const std::vector<std::uint16_t>& ships, std::size_t star) {
        return plan_ships(session, ships, star);
    };
    hooks.order = [&session](const sim::Command& command) {
        OPENMOO2_LOG_TRACE("app", "fleets screen: order");
        return issue_command(session, command);
    };
    hooks.scrap_facts = [&session](const std::vector<std::uint16_t>& ships) {
        const auto state = save::to_turn_state(*session.save, session.save_name);
        return state ? sim::scrap_facts(*state, session.viewer, ships) : sim::ScrapFacts{};
    };
    hooks.relocation_start = [&session](int from) {
        const auto state = save::to_turn_state(*session.save, session.save_name);
        return state ? sim::relocation_start_issue(*state, session.viewer, from, known_guard(session, from).has_value())
                     : sim::RelocationIssue::unexplored;
    };
    hooks.relocation_goal = [&session](int from, int to, std::string& monster) {
        const auto state = save::to_turn_state(*session.save, session.save_name);
        if (!state) {
            return sim::RelocationIssue::unexplored;
        }
        const auto guard = known_guard(session, to);
        monster = guard ? monster_name(session, *guard) : std::string{};
        return sim::relocation_goal_issue(*state, *play_rules(session), session.viewer, from, to, guard.has_value());
    };
    hooks.box = [&session](ui::FleetsHooks::Box kind, std::string text) {
        return kind == ui::FleetsHooks::Box::notice ? note_box(session, std::move(text))
                                                    : warning_box(session, std::move(text));
    };
    hooks.ask = [&session](std::string text, std::function<ui::Transition(bool)> answer) {
        return question_box(session, std::move(text), std::move(answer));
    };
    hooks.reports = [&session](std::vector<ui::ScrapReport> reports) -> ui::Transition {
        auto art = ui::load_notice_box_art(*session.assets);
        auto fonts = session.assets->fonts();
        if (!art || !fonts) {
            return failed_box(session, !art ? art.error() : fonts.error());
        }
        return ui::Transition::push(ui::make_scrap_reports(*art, *fonts, std::move(reports)));
    };
    hooks.filters = [&session](bool support, bool combat) {
        session.fleet_filters = {.support = support, .combat = combat};
    };
    hooks.ship_window = [&session](std::uint16_t ship) { return open_ship_window(session, ship); };
    hooks.leaders = [&session]() -> ui::Transition {
        auto screen = open_leaders_screen(session, session.shown_star);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    };
    return hooks;
}

}  // namespace openmoo2::app
