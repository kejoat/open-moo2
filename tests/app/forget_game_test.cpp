// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Another game starts, and nothing of the last one goes on (app.hpp, Session::forget_game). The older test
// (save_slots_test.cpp) loads a game and looks at a dozen of these values; notes, ships that explore, lists that wait,
// windows, orders to take back and the look of the map were not among them (#1167).
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/turn_record.hpp"

using namespace openmoo2;

// The map behind the windows of a turn stays as the original has it noted: Classic only, by the mode of the program.
TEST_CASE("held map: the Remake never notes the map behind the windows of a turn (#1780)", "[app][turn]") {
    for (const bool classic : {true, false}) {
        for (const auto game : {save::SidecarMode::classic, save::SidecarMode::modern}) {
            CAPTURE(classic, game == save::SidecarMode::classic);
            app::Session s;
            s.program_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
            s.game_mode = game;
            sim::TurnHooks hooks;
            CHECK(app::watch_held_map(s, hooks) == nullptr);  // without a game there is nothing to note
            s.save = std::make_shared<save::SaveFile>();
            CHECK((app::watch_held_map(s, hooks) != nullptr) == classic);
            CHECK(static_cast<bool>(hooks.after_step) == classic);
        }
    }
}

TEST_CASE("another game: nothing of the last one stays in the program", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO("classic " << classic);
        app::Session s;
        s.game_mode = mode;
        s.program_mode = mode;
        // A value in everything a game leaves behind.
        *s.report_tab = 2;
        s.idle_colony_shown = std::uint16_t{3};
        s.turn_box = app::TurnBox{.fleet = true, .number = 6};
        s.turn = std::make_shared<app::TurnRecord>();
        s.last_destination = std::uint16_t{9};
        s.build_waits = {{.empire = 0, .colony = 2, .items = {5}}};
        s.scouts = {{.empire = 0, .ship = 4, .name = 5}};
        s.records = std::make_shared<const sim::EmpireRecords>();
        s.seats = std::make_shared<app::SeatMemory>();
        s.door = std::make_shared<app::Door>(app::Line{}, sim::PlayerId{1});
        s.far_people = {1};
        s.person_numbers[1].planets = {4};
        s.seats_elsewhere = {1};
        s.net_game_id = "0123";
        s.far_news[1] = std::make_shared<const app::SeatNews>();
        s.pending_landing = std::uint16_t{4};
        s.pending_reports = {"a report"};
        s.pending_news.emplace_back();
        s.pending_summary = true;
        s.pending_invaders.emplace();
        s.open_window.emplace();
        s.loaded_windows.emplace_back();
        s.data_notice = "a file is missing";
        s.data_missing = "A.LBX";
        s.lost_told = {"A.LBX"};
        s.map_owed = true;
        s.settlers_wait = {4};
        s.rules_notice = {"rules", "Regeln"};
        s.windows_held = true;
        s.recount_owed = 8U;
        s.names_in = DataLanguage::german;
        s.names_unknown = true;
        s.council_winner = 1;
        s.game_end.emplace();
        s.end_scores.resize(2);
        s.sidecar.emplace();
        s.journal = {"35000 tax 0 10"};
        s.origin = "original-1.31";
        s.origin_sha256 = std::string(64, 'a');
        s.rules_choice_pending = true;
        s.map_camera.scale = 10;
        s.log.add(TurnEvent{.kind = EventKind::event, .turn = 1, .text = "a message"});
        s.log.seen_fleets = {{1, 2}};
        s.notes[0].set({.star = 3, .text = "a note"});
        s.run.active = true;
        s.run.note_english = "a run";
        s.news_events = {TurnEvent{.text = "news"}};
        s.command_count.total = 7;
        s.new_ships_unread.command_points = 3;
        s.new_ships_unread.leaving.emplace_back();
        s.new_ships_unread.map = std::make_shared<sim::HeldMap>();
        s.shown_star = 7;
        *s.colony_scroll = {.below = 5, .list_sort = 2};
        s.design_memory->name_changed = true;
        s.design_memory->filter.bombs = false;

        s.forget_game();

        const app::Session fresh;
        CHECK(*s.report_tab == *fresh.report_tab);
        CHECK_FALSE(s.idle_colony_shown.has_value());
        CHECK_FALSE(s.turn_box.has_value());
        CHECK(s.turn == nullptr);
        CHECK_FALSE(s.last_destination.has_value());
        CHECK(s.build_waits.empty());
        CHECK(s.scouts.empty());
        CHECK_FALSE(s.records);
        CHECK(s.seats == nullptr);
        CHECK(s.door == nullptr);
        CHECK(s.far_people.empty());
        CHECK(s.person_numbers.empty());
        CHECK(s.seats_elsewhere.empty());
        CHECK(s.net_game_id.empty());
        CHECK(s.far_news.empty());
        CHECK_FALSE(s.pending_landing.has_value());
        CHECK(s.pending_reports.empty());
        CHECK(s.pending_news.empty());
        CHECK_FALSE(s.pending_summary);
        CHECK_FALSE(s.pending_invaders.has_value());
        CHECK_FALSE(s.open_window.has_value());
        CHECK(s.loaded_windows.empty());
        CHECK(s.data_notice.empty());
        CHECK(s.data_missing.empty());
        CHECK(s.lost_told.empty());
        CHECK_FALSE(s.map_owed);
        CHECK(s.settlers_wait.empty());
        CHECK(s.rules_notice[0].empty());
        CHECK(s.rules_notice[1].empty());
        CHECK_FALSE(s.windows_held);
        CHECK_FALSE(s.recount_owed.has_value());
        CHECK_FALSE(s.names_in.has_value());
        CHECK_FALSE(s.names_unknown);
        CHECK(s.council_winner == fresh.council_winner);
        CHECK_FALSE(s.game_end.has_value());
        CHECK(s.end_scores.empty());
        CHECK_FALSE(s.sidecar.has_value());
        CHECK(s.journal.empty());
        CHECK(s.origin.empty());
        CHECK(s.origin_sha256.empty());
        CHECK_FALSE(s.rules_choice_pending);
        CHECK(s.map_camera == fresh.map_camera);
        CHECK(s.log.empty());
        CHECK(s.log.seen_fleets.empty());
        CHECK(s.notes[0].empty());
        CHECK_FALSE(s.run.active);
        CHECK(s.run.note_english.empty());
        CHECK(s.news_events.empty());
        CHECK(s.command_count.total == 0);
        CHECK(s.new_ships_unread.command_points == 0);
        CHECK(s.new_ships_unread.leaving.empty());
        CHECK_FALSE(s.new_ships_unread.map);
        CHECK(s.undo.size() == 0);
        CHECK_FALSE(s.replay.recording());
        CHECK(s.shown_star == (classic ? 7 : -1));  // the original keeps the star (#571)
        // As the place in the list of colonies and the note about a design's name (#1454); what is taste stays.
        CHECK(s.colony_scroll->below == (classic ? 5U : 0U));
        CHECK(s.colony_scroll->list_sort == 2);
        CHECK(s.design_memory->name_changed == classic);
        CHECK_FALSE(s.design_memory->filter.bombs);
    }
}
