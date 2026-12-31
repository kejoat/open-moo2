// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The running game of a session, kept while another one is put in its place: a load (save_slots.cpp) or a new game
// (new_game.cpp) that fails half way puts it back.
#include <utility>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// What a load changes in the session, to put back when it fails half way: all that Session::forget_game clears, but for
// the notice about a missing file (data_notice, data_missing), which may be about this very load.
struct RunningGame {
    explicit RunningGame(const Session& s)
        : save(s.save),
          save_name(s.save_name),
          report_tab(s.report_tab),
          own_files(s.own_files),
          invader_prices(s.invader_prices),
          viewer(s.viewer),
          idle_shown(s.idle_colony_shown),
          idle_left_out(s.idle_left_out),
          turn(s.turn),
          seats(s.seats),
          door(s.door),
          far_people(s.far_people),
          person_numbers(s.person_numbers),
          seats_elsewhere(s.seats_elsewhere),
          far_news(s.far_news),
          net_game_id(s.net_game_id),
          campaign(s.campaign),
          mod_scripts(s.mod_scripts),
          landing(s.pending_landing),
          reports(s.pending_reports),
          news(s.pending_news),
          summary(s.pending_summary),
          invaders(s.pending_invaders),
          open_window(s.open_window),
          loaded_windows(s.loaded_windows),
          council_winner(s.council_winner),
          effects(s.pending_effects),
          game_end(s.game_end),
          end_scores(s.end_scores),
          game_mode(s.game_mode),
          in_game(s.in_game),
          sidecar(s.sidecar),
          rules_choice(s.rules_choice_pending),
          rules_window(s.rules_window),
          rules_notice(s.rules_notice),
          rules_told(s.rules_told),
          surplus_gone(s.surplus_gone),
          journal(s.journal),
          origin(s.origin),
          origin_sha256(s.origin_sha256),
          map_camera(s.map_camera),
          map_light(s.map_light),
          script_misses(s.script_misses),
          map_zoom(s.map_zoom),
          last_destination(s.last_destination),
          build_waits(s.build_waits),
          scouts(s.scouts),
          records(s.records),
          log(s.log),
          notes(s.notes),
          news_events(s.news_events),
          undo(s.undo),
          replay(s.replay),
          run(s.run),
          turn_box(s.turn_box),
          command_count(s.command_count),
          new_ships(s.new_ships_unread),
          remembered_jobs(s.remembered_jobs),
          lost_told(s.lost_told),
          map_owed(s.map_owed),
          settlers_wait(s.settlers_wait),
          windows_held(s.windows_held),
          recount_owed(s.recount_owed),
          names_in(s.names_in),
          names_unknown(s.names_unknown),
          shown_star(s.shown_star),
          colony_scroll(s.colony_scroll),
          design_memory(s.design_memory),
          panel_width(*s.panel_width) {}
    void restore(Session& s) && {
        s.save = std::move(save);
        s.save_name = std::move(save_name);
        s.report_tab = std::move(report_tab);
        s.own_files = std::move(own_files);
        s.invader_prices = invader_prices;
        s.viewer = viewer;
        s.idle_colony_shown = idle_shown;
        s.idle_left_out = std::move(idle_left_out);
        s.turn = std::move(turn);
        s.seats = std::move(seats);
        s.door = std::move(door);
        s.far_people = std::move(far_people);
        s.person_numbers = std::move(person_numbers);
        s.seats_elsewhere = std::move(seats_elsewhere);
        s.far_news = std::move(far_news);
        s.net_game_id = std::move(net_game_id);
        s.campaign = std::move(campaign);
        s.mod_scripts = std::move(mod_scripts);
        s.pending_landing = landing;
        s.pending_reports = std::move(reports);
        s.pending_news = std::move(news);
        s.pending_summary = summary;
        s.pending_invaders = invaders;
        s.open_window = std::move(open_window);
        s.loaded_windows = std::move(loaded_windows);
        s.council_winner = council_winner;
        s.pending_effects = std::move(effects);
        s.game_end = std::move(game_end);
        s.end_scores = std::move(end_scores);
        s.game_mode = game_mode;
        s.in_game = in_game;
        s.sidecar = std::move(sidecar);
        s.rules_choice_pending = rules_choice;
        s.rules_window = std::move(rules_window);
        s.rules_notice = std::move(rules_notice);
        s.rules_told = std::move(rules_told);  // the load failed, so its sentence was not shown
        s.surplus_gone = std::move(surplus_gone);
        s.journal = std::move(journal);
        s.origin = std::move(origin);
        s.origin_sha256 = std::move(origin_sha256);
        s.map_camera = map_camera;
        s.map_light = map_light;
        s.script_misses = script_misses;
        s.map_zoom = map_zoom;
        s.last_destination = last_destination;
        s.build_waits = std::move(build_waits);
        s.scouts = std::move(scouts);
        s.records = std::move(records);
        s.log = std::move(log);
        s.notes = std::move(notes);
        s.news_events = std::move(news_events);
        s.undo = std::move(undo);
        s.replay = std::move(replay);
        s.run = std::move(run);
        s.turn_box = turn_box;
        s.command_count = command_count;
        s.new_ships_unread = new_ships;
        s.remembered_jobs = remembered_jobs;
        s.lost_told = std::move(lost_told);
        s.map_owed = map_owed;
        s.settlers_wait = std::move(settlers_wait);
        s.windows_held = windows_held;
        s.recount_owed = recount_owed;
        s.names_in = names_in;
        s.names_unknown = names_unknown;
        s.shown_star = shown_star;
        s.colony_scroll = std::move(colony_scroll);
        s.design_memory = std::move(design_memory);
        *s.panel_width = panel_width;
    }

    decltype(Session::save) save;
    decltype(Session::save_name) save_name;
    decltype(Session::report_tab) report_tab;
    decltype(Session::own_files) own_files;
    decltype(Session::invader_prices) invader_prices;
    decltype(Session::viewer) viewer;
    decltype(Session::idle_colony_shown) idle_shown;
    decltype(Session::idle_left_out) idle_left_out;
    decltype(Session::turn) turn;
    decltype(Session::seats) seats;
    decltype(Session::door) door;
    decltype(Session::far_people) far_people;
    decltype(Session::person_numbers) person_numbers;
    decltype(Session::seats_elsewhere) seats_elsewhere;
    decltype(Session::far_news) far_news;
    std::string net_game_id;
    decltype(Session::campaign) campaign;
    decltype(Session::mod_scripts) mod_scripts;
    decltype(Session::pending_landing) landing;
    decltype(Session::pending_reports) reports;
    decltype(Session::pending_news) news;
    bool summary;
    decltype(Session::pending_invaders) invaders;
    decltype(Session::open_window) open_window;
    decltype(Session::loaded_windows) loaded_windows;
    int council_winner;
    decltype(Session::pending_effects) effects;
    decltype(Session::game_end) game_end;
    decltype(Session::end_scores) end_scores;
    decltype(Session::game_mode) game_mode;
    bool in_game;
    decltype(Session::sidecar) sidecar;
    decltype(Session::rules_choice_pending) rules_choice;
    decltype(Session::rules_window) rules_window;
    decltype(Session::rules_notice) rules_notice;
    decltype(Session::rules_told) rules_told;
    decltype(Session::surplus_gone) surplus_gone;
    decltype(Session::journal) journal;
    decltype(Session::origin) origin;
    decltype(Session::origin_sha256) origin_sha256;
    decltype(Session::map_camera) map_camera;
    decltype(Session::map_light) map_light;
    decltype(Session::script_misses) script_misses;
    decltype(Session::map_zoom) map_zoom;
    decltype(Session::last_destination) last_destination;
    decltype(Session::build_waits) build_waits;
    decltype(Session::scouts) scouts;
    decltype(Session::records) records;
    decltype(Session::log) log;
    decltype(Session::notes) notes;
    decltype(Session::news_events) news_events;
    decltype(Session::undo) undo;
    decltype(Session::replay) replay;
    decltype(Session::run) run;
    decltype(Session::turn_box) turn_box;
    decltype(Session::command_count) command_count;
    decltype(Session::new_ships_unread) new_ships;
    decltype(Session::remembered_jobs) remembered_jobs;
    decltype(Session::lost_told) lost_told;
    bool map_owed;
    decltype(Session::settlers_wait) settlers_wait;
    bool windows_held;
    std::optional<std::uint32_t> recount_owed;
    std::optional<DataLanguage> names_in;
    bool names_unknown;
    decltype(Session::shown_star) shown_star;
    decltype(Session::colony_scroll) colony_scroll;
    decltype(Session::design_memory) design_memory;
    std::int32_t panel_width;
};

}  // namespace openmoo2::app
