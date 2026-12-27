// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The repairs of screens: the switch chosen in the Rules window reaches its own screen, and no other switch does
// (#1193). What a repair changes is tested beside each screen, where it is simply told "on"; that the program tells it
// so when the player ticked it is asked here. Three need no game data, the rest open the real screens (MOO2_LBX_DIR).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/fleet_handlers.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kSpySkill = 44, kFormat = 5;  // how the value of a skill is printed (leader_rules.hpp)

// The switches this file asks for. Each is turned on alone, so a screen that listens to the wrong one is found.
const std::vector<std::string>& switches() {
    static const std::vector<std::string> kIds{
        "fix.ui.spy_points",         "fix.ui.serious_reports",     "fix.ui.scrap_message",
        "fix.ui.fleet_scroll_bar",   "fix.ui.relocate_unexplored", "fix.ui.race_traits_all",
        "fix.ui.message_to_colony",  "fix.ui.planets_both_ships",  "fix.ui.planet_numbers",
        "fix.ui.hidden_ship_counts", "fix.ui.unseen_guard",        "fix.ui.star_and_planet_icons",
        "fix.ui.values_in_sentences"};
    return kIds;
}

// A made-up game of five empires; an own building was scrapped for want of money in its last turn.
app::Session made_up_game() {
    auto built = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(built.has_value());
    const auto own =
        std::ranges::find_if(built->colonies, [](const save::Colony& c) { return c.used() && c.owner == 0; });
    REQUIRE(own != built->colonies.end());
    const std::vector<std::pair<int, sim::Message>> told{
        {0, sim::colony_message(sim::ColonyNote::scrapped, own->planet)}};
    save::write_queued_messages(*built, told);
    // Two of his ships are a colony ship and an outpost ship.
    std::vector<std::uint8_t> kinds{1, 4};
    for (save::Ship& ship : built->ships) {
        if (!kinds.empty() && ship.owner == 0 && ship.mode == 0) {
            ship.raw[save::kShipKindOffset] = kinds.back();
            kinds.pop_back();
        }
    }
    REQUIRE(kinds.empty());
    app::Session s;
    s.rules = std::make_shared<const content::GameRules>(test::rules());
    s.save = std::make_shared<const save::SaveFile>(std::move(*built));
    s.save_name = "test";
    s.game_mode = save::SidecarMode::modern;
    s.program_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures{};
    s.options.turn_summary = true;
    s.options.serious_reports = true;
    return s;
}

// Chooses exactly these switches for the game.
void choose(app::Session& s, std::vector<std::string> ids) {
    save::Sidecar settings;
    settings.mode = save::SidecarMode::modern;
    settings.options = std::move(ids);
    s.sidecar = std::move(settings);
}

using Asked = std::map<std::string, std::function<bool(app::Session&)>>;

// Every screen is repaired with its own switch and with no other one.
void check_each(app::Session& s, const Asked& screens) {
    for (const std::string& on : switches()) {
        choose(s, {on});
        for (const auto& [id, repaired] : screens) {
            INFO("switched on: " << on << ", asked: " << id);
            CHECK(repaired(s) == (id == on));
        }
    }
    choose(s, {});
    for (const auto& [id, repaired] : screens) {
        INFO("nothing switched on, asked: " << id);
        CHECK_FALSE(repaired(s));
    }
}

}  // namespace

TEST_CASE("switches of screens: spies in points, serious reports, fleets, what the views tell", "[app][rules]") {
    app::Session s = made_up_game();
    check_each(
        s,
        {{"fix.ui.spy_points",
          [](app::Session& g) {
              return app::shown_leader_rules(g).skills[kSpySkill][kFormat] !=
                     app::play_rules(g)->leaders.skills[kSpySkill][kFormat];
          }},
         {"fix.ui.serious_reports", [](app::Session& g) { return app::summary_opens(g, *g.save); }},
         {"fix.ui.scrap_message", [](app::Session& g) { return app::fleets_hooks(g).fix_scrap_message; }},
         {"fix.ui.values_in_sentences", [](app::Session& g) { return app::fleets_hooks(g).fix_values_in_sentences; }},
         {"fix.ui.fleet_scroll_bar", [](app::Session& g) { return app::fleets_hooks(g).fix_scroll_bar; }},
         {"fix.ui.relocate_unexplored", [](app::Session& g) { return app::fleets_hooks(g).fix_relocate_all; }},
         {"fix.ui.planet_numbers", [](app::Session& g) { return app::session_view_options(g).planet_numbers; }},
         {"fix.ui.hidden_ship_counts", [](app::Session& g) { return app::session_view_options(g).count_seen_ships; }},
         {"fix.ui.unseen_guard", [](app::Session& g) { return app::session_view_options(g).name_unseen_guards; }},
         {"fix.ui.star_and_planet_icons",
          [](app::Session& g) { return app::session_view_options(g).owners_at_brown_stars; }}});
}

TEST_CASE("switches of screens: information, races and planets (needs MOO2_LBX_DIR)", "[app][rules][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = made_up_game();
    s.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(s);
    const auto opened = [](auto screen) {
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen);
        return std::move(*screen);
    };
    // A click on the message of the summary page leads to the colony, or only back to the map.
    const auto leads_to_colony = [&opened](app::Session& g) {
        const auto screen = opened(app::open_info_screen(g, static_cast<int>(ui::InfoPage::summary)));
        for (std::int32_t y = 60; y < 420; y += 4) {
            ui::InputEvent e;
            e.button = ui::MouseButton::left;
            e.pos = {320, y};
            for (const auto type :
                 {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                e.type = type;
                const ui::Transition t = screen->handle(e);
                if (t.kind != ui::Transition::Kind::stay) {
                    return t.kind == ui::Transition::Kind::push && t.next && t.next->name() == "colony";
                }
            }
        }
        const bool line_found = false;
        INFO("no line of the summary takes a click");
        CHECK(line_found);
        return false;
    };
    check_each(s, {{"fix.ui.race_traits_all",
                    [&](app::Session& g) {
                        const auto screen = opened(app::open_info_screen(g));
                        return dynamic_cast<const ui::InfoScreen&>(*screen).state().all_traits;
                    }},
                   {"fix.ui.spy_points",
                    [&](app::Session& g) {
                        const auto screen = opened(app::open_diplomacy_screen(g));
                        return dynamic_cast<const ui::RacesScreen&>(*screen).state().spy_points;
                    }},
                   {"fix.ui.planets_both_ships",
                    [&](app::Session& g) {
                        const auto screen = opened(app::open_planets_list(g));
                        return !dynamic_cast<const ui::PlanetsListScreen&>(*screen).state().both_kinds_faults;
                    }},
                   {"fix.ui.message_to_colony", leads_to_colony}});
    // The kind of ship chosen for SEND stays after an order only with its switch. The outpost button takes its key only
    // with the repair for both kinds of ships.
    for (const bool on : {false, true}) {
        INFO("the choice stays: " << on);
        std::vector<std::string> ids{"fix.ui.planets_both_ships"};
        if (on) {
            ids.emplace_back("fix.ui.planets_send_choice");
        }
        choose(s, ids);
        const auto screen = opened(app::open_planets_list(s));
        const auto& list = dynamic_cast<const ui::PlanetsListScreen&>(*screen);
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = 'o';
        (void)screen->handle(e);
        REQUIRE(list.state().ship_button == 1);
        ++s.revision;  // as after any order
        (void)screen->tick();
        CHECK(list.state().ship_button == (on ? 1 : 0));
    }
}
