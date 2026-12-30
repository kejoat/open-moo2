// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The screens a player can open from his map, for the comparison of same_view.hpp (#1470). A new screen that belongs to
// the player gets its line in places().
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "same_view.hpp"

namespace same_view {

inline constexpr render::Rect kTurnButton{540, 432, 100, 48};

using Opened = Expected<std::unique_ptr<ui::Screen>, std::string>;

inline bool show(seat_test::Table& t, Opened screen) {
    if (!screen) {
        return false;
    }
    t.stack.push(std::move(*screen));
    wait(t);
    return true;
}

inline ui::GalaxyMapScreen& map_of(seat_test::Table& t) {
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(t.stack.top());
    REQUIRE(map != nullptr);
    return *map;
}

inline bool follow(seat_test::Table& t, ui::Transition next) {
    if (next.kind != ui::Transition::Kind::push || !next.next) {
        return false;
    }
    t.stack.push(std::move(next.next));
    wait(t);
    return true;
}

// The talk with human 1, without its entrance, which takes seconds.
inline bool open_talk(seat_test::Table& t) {
    const bool moving = std::exchange(t.session.options.animations, false);
    const bool open = show(t, app::open_audience_screen(t.session, 1));
    t.session.options.animations = moving;
    return open;
}

// The fleets screen with every ship of an own fleet marked: each star is a goal now.
inline bool open_marked(seat_test::Table& t) {
    if (!show(t, app::open_fleets_screen(t.session))) {
        return false;
    }
    const auto* fleets = dynamic_cast<const ui::FleetsScreen*>(t.stack.top());
    for (int n = 0; n < 20 && fleets != nullptr && fleets->selected_slots().empty(); ++n) {
        press(t, ui::Key::character, 'a');
        if (fleets->selected_slots().empty()) {
            press(t, ui::Key::character, '.');
        }
    }
    return fleets != nullptr && !fleets->selected_slots().empty();
}

// RELOCATE on the fleets screen and a click on an own star: every star is a goal now.
inline bool open_relocation(seat_test::Table& t) {
    if (!show(t, app::open_fleets_screen(t.session))) {
        return false;
    }
    press(t, ui::Key::character, 'r');
    for (int y = 55; y < 234; y += 6) {  // the small map
        for (int x = 18; x < 320; x += 6) {
            const auto* fleets = dynamic_cast<const ui::FleetsScreen*>(t.stack.top());
            if (fleets != nullptr && fleets->state().relocate_from >= 0) {
                return true;
            }
            if (fleets == nullptr) {  // the box of a refused star
                press(t, ui::Key::escape);
                continue;
            }
            for (const auto type :
                 {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                send(t, type, {x, y});
            }
            t.stack.tick();
        }
    }
    return false;
}

// Every screen the player can open.
inline std::vector<Place> places(std::uint16_t own_colony, std::int16_t unknown) {
    const auto screen = [](std::string name, std::function<Opened(app::Session&)> open) {
        return Place{.name = std::move(name),
                     .open = [open = std::move(open)](seat_test::Table& t) { return show(t, open(t.session)); }};
    };
    std::vector<Place> out;
    out.push_back({.name = "map",
                   .open = [](seat_test::Table&) { return true; },
                   .hover = 10,
                   .click = 16,
                   .not_clicked = {kTurnButton}});
    out.push_back(screen("colonies", [](app::Session& s) { return app::open_colonies_list(s); }));
    out.push_back(screen("planets", [](app::Session& s) { return app::open_planets_list(s); }));
    out.push_back(screen("fleets", [](app::Session& s) { return app::open_fleets_screen(s); }));
    constexpr render::Rect kMap{15, 52, 305, 182};
    out.push_back(
        {.name = "fleets, all ships marked", .open = open_marked, .click = 10, .clicked = kMap, .in_short = true});
    out.push_back({.name = "relocation", .open = open_relocation, .click = 10, .clicked = kMap, .in_short = true});
    out.push_back(screen("leaders", [](app::Session& s) { return app::open_leaders_screen(s); }));
    out.push_back(screen("leaders, a star looked at before",
                         [unknown](app::Session& s) { return app::open_leaders_screen(s, unknown); }));
    out.push_back(screen("races", [](app::Session& s) { return app::open_diplomacy_screen(s); }));
    out.push_back(screen("report", [](app::Session& s) { return app::open_report_screen(s, 1); }));
    out.push_back(
        {.name = "audience", .open = [](seat_test::Table& t) { return open_talk(t); }, .hover = 20, .click = 20});
    // The demands of a talk: the third line of its menu.
    out.push_back({.name = "audience, demand",
                   .open =
                       [](seat_test::Table& t) {
                           if (!open_talk(t)) {
                               return false;
                           }
                           t.click({60, 185});
                           return true;
                       },
                   .hover = 20,
                   .click = 20});
    out.push_back(screen("research", [](app::Session& s) { return app::open_research_screen(s); }));
    out.push_back(screen("ship design", [](app::Session& s) { return app::open_ship_design_screen(s); }));
    out.push_back(
        screen("own colony", [own_colony](app::Session& s) { return app::open_colony_screen(s, own_colony); }));
    for (int page = 0; page < 5; ++page) {
        out.push_back(
            screen("info " + std::to_string(page), [page](app::Session& s) { return app::open_info_screen(s, page); }));
    }
    // Without the encyclopedia these two are the original's lists (#2415), else pages of the Remake.
    for (const int page : {1, 4}) {
        out.push_back(screen("info " + std::to_string(page) + " without the encyclopedia", [page](app::Session& s) {
            const bool book = std::exchange(s.comforts.encyclopedia, false);
            Opened opened = app::open_info_screen(s, page);
            s.comforts.encyclopedia = book;
            return opened;
        }));
    }
    out.push_back({.name = "search",
                   .open = [](seat_test::Table& t) { return follow(t, app::open_find(t.session, map_of(t))); }});
    out.push_back({.name = "notes",
                   .open = [](seat_test::Table& t) { return follow(t, app::open_notes(t.session, map_of(t))); }});
    out.push_back({.name = "message log",
                   .open = [](seat_test::Table& t) { return follow(t, app::open_message_log(t.session, map_of(t))); }});
    for (Place& place : out) {
        for (const std::string_view leaked : {"leaders, a star looked at before", "report", "audience, demand"}) {
            place.in_short = place.in_short || place.name == leaked;
        }
    }
    return out;
}

}  // namespace same_view
