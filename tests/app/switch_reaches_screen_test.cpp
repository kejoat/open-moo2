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

#include "../../src/app/src/battle_questions.hpp"
#include "../../src/app/src/build_screen_parts.hpp"
#include "../../src/app/src/fleet_handlers.hpp"
#include "../../src/app/src/ship_design_flow.hpp"
#include "../../src/app/src/switch_asks.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/forecast.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kSpySkill = 44, kFormat = 5;  // how the value of a skill is printed (leader_rules.hpp)

// The switches this file asks for. Each is turned on alone, so a screen that listens to the wrong one is found.
const std::vector<std::string>& switches() {
    static const std::vector<std::string> kIds{"fix.ui.spy_points",
                                               "fix.ui.serious_reports",
                                               "fix.ui.scrap_message",
                                               "fix.ui.fleet_scroll_bar",
                                               "fix.ui.relocate_unexplored",
                                               "fix.ui.race_traits_all",
                                               "fix.ui.message_to_colony",
                                               "fix.ui.planets_both_ships",
                                               "fix.ui.planet_numbers",
                                               "fix.ui.hidden_ship_counts",
                                               "fix.ui.unseen_guard",
                                               "fix.ui.star_and_planet_icons",
                                               "fix.ui.values_in_sentences",
                                               "fix.ui.build_time",
                                               "opt.ui.refit_price_shown",
                                               "fix.popup.freighter_box",
                                               "fix.popup.colony_numbers",
                                               "fix.ui.troop_numbers",
                                               "fix.ui.battle_report_names",
                                               "fix.ui.no_transport_text",
                                               "fix.ui.panel_after_order",
                                               "fix.ui.list_put_back",
                                               "fix.fleets.settlers_together",
                                               "fix.events.monster_end_told",
                                               "fix.ui.panel_place",
                                               "fix.ui.planets_send_choice",
                                               "fix.ui.unexplored_star_name",
                                               "fix.ui.refused_boarding_list",
                                               "fix.ui.captured_label",
                                               "fix.ui.system_question_side",
                                               "fix.ui.trip_report",
                                               "fix.leaders.discovery_first",
                                               "opt.research.keep_surplus",
                                               "opt.colony.repeat_settlement_base"};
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

// The first colony of the viewer, and what the build screen shows of it.
std::uint16_t own_colony(const app::Session& s) {
    const auto& colonies = s.save->colonies;
    const auto own = std::ranges::find_if(
        colonies, [&](const save::Colony& c) { return c.used() && c.owner == s.viewer && c.raw[6] == 0; });
    REQUIRE(own != colonies.end());
    return static_cast<std::uint16_t>(own - colonies.begin());
}

sim::BuildScreenView build_view(const app::Session& s) {
    auto view = app::read_build_view(s, own_colony(s));
    INFO((view ? std::string{} : view.error()));
    REQUIRE(view.has_value());
    return std::move(*view);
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
          [](app::Session& g) { return app::session_view_options(g).owners_at_brown_stars; }},
         {"fix.ui.build_time", [](app::Session& g) { return build_view(g).real_build_time; }},
         {"opt.ui.refit_price_shown", [](app::Session& g) { return !build_view(g).refit_price_words[0].empty(); }},
         {"fix.popup.freighter_box", [](app::Session& g) { return app::freighter_box_fixed(g); }},
         {"fix.popup.colony_numbers", [](app::Session& g) { return app::colony_numbers_fixed(g); }},
         {"fix.ui.troop_numbers", [](app::Session& g) { return app::troop_numbers_whole(g); }},
         {"fix.ui.battle_report_names", [](app::Session& g) { return app::battle_report_names_fixed(g); }},
         {"fix.ui.no_transport_text", [](app::Session& g) { return app::no_transport_string(g) == 0xE3; }},
         // The second ship of the grid stays behind: the repair shows it, the original the first of the table.
         {"fix.ui.panel_after_order", [](app::Session& g) { return app::shown_after_order(g, {3, 5}, 1, 0) == 5; }},
         {"fix.ui.list_put_back", [](app::Session& g) { return !app::list_leaves_hand_behind(g); }},
         {"fix.fleets.settlers_together", [](app::Session& g) { return app::settlers_asked_together(g); }},
         {"fix.events.monster_end_told", [](app::Session& g) { return app::every_monster_end_told(g); }},
         {"fix.ui.panel_place", [](app::Session& g) { return app::panel_place_fixed(g); }},
         {"fix.ui.race_traits_all", [](app::Session& g) { return app::traits_all_fixed(g); }},
         {"fix.ui.message_to_colony", [](app::Session& g) { return app::message_to_colony_fixed(g); }},
         {"fix.ui.planets_both_ships", [](app::Session& g) { return app::planets_both_ships_fixed(g); }},
         {"fix.ui.planets_send_choice", [](app::Session& g) { return app::send_choice_fixed(g); }},
         {"fix.ui.unexplored_star_name", [](app::Session& g) { return app::unexplored_names_hidden(g); }},
         {"fix.ui.refused_boarding_list", [](app::Session& g) { return app::boarding_list_fixed(g); }},
         {"fix.ui.captured_label", [](app::Session& g) { return app::captured_label_fixed(g); }},
         {"fix.ui.system_question_side", [](app::Session& g) { return app::system_question_side_fixed(g); }},
         {"fix.ui.trip_report", [](app::Session& g) { return app::trip_report_fixed(g); }},
         {"fix.leaders.discovery_first", [](app::Session& g) { return app::heroes_join_first(g); }},
         {"opt.research.keep_surplus", [](app::Session& g) { return app::surplus_kept(g); }}});
}

// Classic loads a game of the Remake with its switches; the price of a refit is no part of the rules (#2674).
TEST_CASE("switches of screens: Classic never names the price of a refit", "[app][rules][classic]") {
    app::Session s = made_up_game();
    choose(s, {"opt.ui.refit_price_shown"});
    CHECK_FALSE(build_view(s).refit_price_words[0].empty());
    s.program_mode = save::SidecarMode::classic;
    CHECK(build_view(s).refit_price_words[0].empty());
    CHECK(build_view(s).refit_price_words[1].empty());
    // The same on the design screen (#2737): the original's own read-out, whatever the game has switched on.
    CHECK_FALSE(app::design_screen_rules(s)->design.refit_price_shown);
    CHECK(app::play_rules(s)->design.refit_price_shown);  // the game itself keeps its switch
    s.program_mode = save::SidecarMode::modern;
    CHECK(app::design_screen_rules(s)->design.refit_price_shown);
}

// Only the Remake's screen counts the race's traits; the rules of the game itself never do (#2313).
TEST_CASE("switches of screens: the design screen counts the race's traits in the Remake alone",
          "[app][rules][classic]") {
    app::Session s = made_up_game();
    CHECK(app::design_screen_rules(s)->design.race_traits_shown);
    CHECK(app::design_screen_rules(s)->design.race_parsecs == app::play_rules(s)->movement.fast_ships_bonus);
    CHECK_FALSE(app::play_rules(s)->design.race_traits_shown);
    s.program_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::design_screen_rules(s)->design.race_traits_shown);
    CHECK(app::design_screen_rules(s)->design.race_parsecs == 0);
}

TEST_CASE("switches of screens: the notice about a full colony table names the build list that waits (#2474)",
          "[app][rules]") {
    constexpr std::size_t kQueue = 0x115, kBaseReady = 0x136 + sim::kColonyBaseBuilding;
    app::Session s = made_up_game();
    const std::uint16_t colony = own_colony(s);
    // A finished settlement base waits, and `next` is the first item of the list.
    const auto base_and = [&s, colony](int next) {
        auto game = std::make_shared<save::SaveFile>(*s.save);
        auto& raw = game->colonies[colony].raw;
        raw[kBaseReady] = 1;
        raw[kQueue] = static_cast<std::uint8_t>(next);
        raw[kQueue + 1] = 0;
        s.save = std::move(game);
    };
    const std::uint8_t star = s.save->planets[s.save->colonies[colony].planet].star;
    base_and(sim::kColonyBaseBuilding);
    check_each(s, {{"opt.colony.repeat_settlement_base",
                    [star](app::Session& g) { return app::list_waits_with_base(g, star); }}});
    choose(s, {"opt.colony.repeat_settlement_base"});
    CHECK_FALSE(app::list_waits_with_base(s, static_cast<std::uint8_t>(star == 0 ? 1 : 0)));
    base_and(7);  // another building: the list goes on
    CHECK_FALSE(app::list_waits_with_base(s, star));
}

TEST_CASE("switches of screens: a new game's choices, and the two that the build screen asks together",
          "[app][rules]") {
    app::Session s = made_up_game();
    // Chosen for a new game as the Rules window keeps it; each switch sets its own field and no other one.
    const std::vector<std::string> ids{"opt.newgame.post_warp_start",
                                       "opt.newgame.room_for_ships",
                                       "fix.research.repair_tech_offer",
                                       "fix.ui.last_race_text",
                                       "fix.ui.no_last_race_button_multiplayer",
                                       "fix.ui.race_selection_custom_button"};
    for (const std::string& on : ids) {
        CAPTURE(on);
        save::NewGameStateInput in;
        s.new_game_rule_options = {on};
        app::set_new_game_switches(s.new_game_rule_options, in);
        CHECK(in.post_warp_start == (on == ids[0]));
        CHECK(in.room_for_ships == (on == ids[1]));
        CHECK(in.no_repair_offer == (on == ids[2]));
        CHECK((app::last_race_halves(s) == sim::Halves::fixed) == (on == ids[3]));
        CHECK(app::last_race_hidden_for_several(s) == (on == ids[4]));
        CHECK(app::custom_button_keeps_label(s) == (on == ids[5]));
    }
    // The build screen counts its colony again unless both repairs are on.
    for (const bool list : {false, true}) {
        for (const bool memory : {false, true}) {
            CAPTURE(list, memory);
            std::vector<std::string> on;
            if (list) {
                on.emplace_back("fix.ui.list_put_back");
            }
            if (memory) {
                on.emplace_back("fix.economy.job_memory");
            }
            choose(s, on);
            CHECK(app::build_screen_counts_again(s) == !(list && memory));
        }
    }
}

TEST_CASE("switches of screens: the right button in a battle right after loading (#2343)", "[app][rules]") {
    app::Session s = made_up_game();
    // Classic before any map has opened: only the repair lets the button turn a ship.
    s.program_mode = save::SidecarMode::classic;
    s.game_mode = save::SidecarMode::classic;
    s.right_button = false;
    const auto choose_classic = [&s](std::vector<std::string> ids) {
        choose(s, std::move(ids));
        s.sidecar->mode = save::SidecarMode::classic;
    };
    choose_classic({});
    CHECK_FALSE(app::turn_battle_right_button(s));
    choose_classic({"fix.ui.captured_label"});
    CHECK_FALSE(app::turn_battle_right_button(s));
    choose_classic({"fix.ui.right_button_after_load"});
    CHECK(app::turn_battle_right_button(s));
    // After a map, and always in the Remake, it works without the repair.
    choose_classic({});
    s.right_button = true;
    CHECK(app::turn_battle_right_button(s));
    s.right_button = false;
    s.program_mode = save::SidecarMode::modern;
    CHECK(app::turn_battle_right_button(s));
}

TEST_CASE("build time: the build screen says the turns of the colonies list and the colony screen (#1706)",
          "[app][rules]") {
    constexpr std::size_t kIndustry = 0xE9, kUpkeep = 0xF0, kQueue = 0x115, kProgress = 0x125, kBought = 0x12C;
    app::Session s = made_up_game();
    choose(s, {"fix.ui.build_time"});
    const std::uint16_t colony = own_colony(s);
    const auto rules = app::play_rules(s);
    int even = 0;
    for (const std::uint8_t building : {std::uint8_t{2}, std::uint8_t{4}, std::uint8_t{7}, std::uint8_t{35}}) {
        for (int industry = 0; industry <= 60; ++industry) {
            for (const int upkeep : {0, 3}) {
                auto game = std::make_shared<save::SaveFile>(*s.save);
                auto& raw = game->colonies[colony].raw;
                const auto word = [&raw](std::size_t at, int value) {
                    raw[at] = static_cast<std::uint8_t>(value & 0xFF);
                    raw[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
                };
                word(kIndustry, industry);
                raw[kUpkeep] = static_cast<std::uint8_t>(upkeep);
                word(kQueue, building);
                word(kProgress, 0);
                word(kBought, 0);
                s.save = game;
                const sim::BuildScreenView view = build_view(s);
                const sim::BuildItemFacts* facts = view.find_facts(building);
                REQUIRE(facts != nullptr);
                const std::int32_t told = ui::shown_build_time(view, facts->cost);
                INFO("building " << int{building} << ", cost " << facts->cost << ", industry " << industry
                                 << ", upkeep " << upkeep);
                CHECK(told == ui::shown_turns_left(view, facts->cost));
                const auto list = save::to_colonies_list_view(*s.save, s.viewer, rules->economy, "test",
                                                              app::session_view_options(s));
                REQUIRE(list.has_value());
                const auto row = std::ranges::find(list->rows, colony, &sim::ColoniesListRow::colony);
                REQUIRE(row != list->rows.end());
                // The list and the panel keep a mark of their own for "never" in the Remake (#2205).
                const auto shown = [](int turns) { return turns == sim::kStalledTurns ? int{sim::kNoTurns} : turns; };
                CHECK(told == shown(row->turns));
                const auto panel = save::to_colony_panel_view(*s.save, rules->economy, colony, s.viewer, "test",
                                                              app::session_view_options(s));
                REQUIRE(panel.has_value());
                CHECK(told == shown(panel->head.turns));
                even += industry > upkeep && facts->cost % (industry - upkeep) == 0 ? 1 : 0;
            }
        }
    }
    CHECK(even > 10);
}

TEST_CASE("blackout and long counts reach the screens only as their switch and mode say (#2204, #2205)",
          "[app][rules]") {
    app::Session s = made_up_game();
    const std::uint16_t colony = own_colony(s);
    auto game = std::make_shared<save::SaveFile>(*s.save);
    // Event 25, the production blackout, runs at the star of the colony.
    const std::size_t event = save::kEventOffset - save::kTailOffset + std::size_t{25} * 9;
    game->tail[event + 1] = 4;
    game->tail[event + 3] = game->planets[game->colonies[colony].planet].star;
    game->tail[event + 4] = 0;
    s.save = game;
    choose(s, {"fix.ui.build_time"});
    CHECK(build_view(s).blackout);
    CHECK(app::session_view_options(s).blackout_stops_turns);
    CHECK(app::session_view_options(s).long_turns);
    choose(s, {});
    CHECK_FALSE(build_view(s).blackout);
    CHECK_FALSE(app::session_view_options(s).blackout_stops_turns);
    s.game_mode = save::SidecarMode::classic;
    s.program_mode = save::SidecarMode::classic;
    s.sidecar.reset();
    CHECK_FALSE(build_view(s).blackout);
    CHECK_FALSE(app::session_view_options(s).blackout_stops_turns);
    CHECK_FALSE(app::session_view_options(s).long_turns);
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

namespace {

// Star 0 has never been seen by the viewer, who has an officer who knows the galaxy; a monster stands there.
constexpr std::uint8_t kMonsterOwner = 14;
void guard_at_an_unknown_star(app::Session& s) {
    constexpr std::size_t kLoreByte = 0xE75, kExploredByte = 0x33;
    auto game = std::make_shared<save::SaveFile>(*s.save);
    game->players[s.viewer].raw[kLoreByte] = 1;
    game->stars[0].raw[kExploredByte] = 0;
    const auto free = std::ranges::find_if(game->ships, [](const save::Ship& ship) { return !ship.used(); });
    REQUIRE(free != game->ships.end());
    const auto own = std::ranges::find_if(
        game->ships, [&](const save::Ship& ship) { return ship.used() && ship.owner == s.viewer && ship.mode == 0; });
    REQUIRE(own != game->ships.end());
    own->raw[save::kShipKindOffset] = 0;  // one armed ship of his own to mark
    *free = *own;
    free->owner = kMonsterOwner;
    free->mode = 0;
    free->star_or_trip = 0;
    free->x = game->stars[0].x;
    free->y = game->stars[0].y;
    s.save = std::move(game);
}

}  // namespace

TEST_CASE("switches of screens: the forecast counts the guard the star's box names (#1834)", "[app][rules]") {
    app::Session s = made_up_game();
    guard_at_an_unknown_star(s);
    s.comforts.battle_forecast = true;
    std::vector<std::uint16_t> marked;
    for (std::size_t slot = 0; slot < s.save->ships.size(); ++slot) {
        const save::Ship& ship = s.save->ships[slot];
        if (ship.used() && ship.owner == s.viewer && ship.raw[save::kShipKindOffset] == 0) {
            marked.push_back(static_cast<std::uint16_t>(slot));
        }
    }
    REQUIRE_FALSE(marked.empty());
    choose(s, {});
    CHECK(app::panel_forecast(s, marked, 0).empty());
    choose(s, {"fix.ui.unseen_guard"});
    CHECK_FALSE(app::panel_forecast(s, marked, 0).empty());
}

TEST_CASE("switches of screens: the star's box as the program opens it shows the guard (#1834, needs MOO2_LBX_DIR)",
          "[app][rules][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = made_up_game();
    guard_at_an_unknown_star(s);
    s.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(s);
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        choose(s, repaired ? std::vector<std::string>{"fix.ui.unseen_guard"} : std::vector<std::string>{});
        sim::StarSystemView view;
        const auto art = app::system_box_art(s, *s.save, 0, s.viewer, {}, &view);
        REQUIRE(art);
        CHECK(std::ranges::count_if(view.fleets, [](const sim::SystemFleet& f) { return f.owner == kMonsterOwner; }) ==
              (repaired ? 1 : 0));
    }
}

TEST_CASE(
    "switches of screens: the Remake has its own boxes of the ship design, Classic the original's (#2989, needs "
    "MOO2_LBX_DIR)",
    "[app][ship_design][classic][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = made_up_game();
    s.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(s);
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool remake = mode == save::SidecarMode::modern;
        CAPTURE(remake);
        s.program_mode = mode;
        auto opened = app::open_ship_design_screen(s);
        INFO((opened ? std::string{} : opened.error()));
        REQUIRE(opened);
        auto& design = dynamic_cast<ui::ShipDesignScreen&>(**opened);
        const auto click = [&design](render::Point at, ui::MouseButton button = ui::MouseButton::left) {
            ui::InputEvent e;
            e.pos = at;
            e.button = button;
            for (const auto type :
                 {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                e.type = type;
                design.handle(e);
            }
        };
        click({300, 175});
        REQUIRE(design.weapon_box() != nullptr);
        CHECK(design.weapon_box()->own == remake);
        // A right click on a weapon: its picture comes out of the player's data, in Classic nothing does.
        for (const ui::DesignBoxField& f : design.weapon_box()->fields()) {
            if (f.hit.kind == ui::DesignBoxHit::Kind::row &&
                design.weapon_box()->rows[static_cast<std::size_t>(f.hit.index)].weapon > 0) {
                click({f.rect.x + 4, f.rect.y + 4}, ui::MouseButton::right);
                break;
            }
        }
        CHECK((design.picture_window() != nullptr) == remake);
        ui::Surface surface;
        design.draw(surface);
        ui::InputEvent escape;
        escape.type = ui::InputEvent::Type::key_down;
        escape.key = ui::Key::escape;
        design.handle(escape);
        if (remake) {
            design.handle(escape);  // the first one closed the picture
        }
        REQUIRE(design.weapon_box() == nullptr);
        click({480, 100});
        REQUIRE(design.part_box() != nullptr);
        CHECK(design.part_box()->own == remake);
        CHECK_FALSE(design.presets());  // the program offers the filling only in the Remake (Comforts::look)
    }
}
