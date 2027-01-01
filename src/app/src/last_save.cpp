// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The save after an error (last_save.hpp): the last whole state is remembered, put back and written.
#include "openmoo2/app/last_save.hpp"

#include <algorithm>
#include <exception>
#include <utility>

#include "battle_log.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/seats.hpp"

namespace openmoo2::app {
namespace {

// A turn that works on its copy of the game. Not one that waits on the map for a file, nor one that a save brought and
// that has not come to its place yet: these two stand in a save as they were read.
bool turn_runs(const Session& session) {
    return session.turn && !session.turn->kept && !session.turn->replaying;
}

// The one of the program: the box that tells of the error opens after the session is gone.
AfterError& told() noexcept {
    static AfterError after;
    return after;
}

}  // namespace

const AfterError& after_error() noexcept {
    return told();
}

LastSave::LastSave(Session& session, Save save)
    : session_(session), save_(std::move(save)), errors_before_(std::uncaught_exceptions()) {
    told() = {};
    game_is_whole();
}

void LastSave::game_is_whole() {
    if (!save_) {
        return;
    }
    // The end of a game that could not be shown is held (#1146): the game stays open, and closing saves it, too. A game
    // that another computer calculates is saved there.
    if (!session_.in_game || session_.door || (session_.game_end && !session_.windows_held) || !session_.save) {
        whole_ = {};
        return;
    }
    // Copied only when somebody else sits down or the game has changed: it holds a log for every human.
    const bool same_seat =
        whole_.seats && session_.seats && whole_.save == session_.save && whole_.viewer == session_.viewer &&
        whole_.seats->at_computer == session_.seats->at_computer && whole_.seats->fallen == session_.seats->fallen;
    if (!session_.seats) {
        whole_.seats.reset();
    } else if (!same_seat) {
        whole_.seats = std::make_shared<const SeatMemory>(*session_.seats);
        whole_.log = session_.log;
    }
    // A window that is open and not read yet: a save goes back behind it (#554).
    const OpenWindow* const unread = unread_window(session_);
    whole_.window = unread != nullptr ? *unread : before_window(session_);
    whole_.save = session_.save;
    whole_.own_files = session_.own_files;
    whole_.loaded_windows = session_.loaded_windows;
    whole_.campaign = session_.campaign;
    whole_.mod_scripts = session_.mod_scripts;
    whole_.build_waits = session_.build_waits;
    whole_.scouts = session_.scouts;
    whole_.records = session_.records;
    whole_.invader_prices = session_.invader_prices;
    whole_.council_winner = session_.council_winner;
    whole_.far_news = session_.far_news;
    whole_.seats_elsewhere = session_.seats_elsewhere;
    whole_.viewer = session_.viewer;
    whole_.turn_of_save = turn_runs(session_) && session_.turn->again;
}

bool LastSave::put_back() {
    if (session_.save != whole_.save) {
        OPENMOO2_LOG_INFO("app", "the game is taken as it was before the last change");
    }
    session_.save = whole_.save;
    session_.loaded_windows = whole_.loaded_windows;
    session_.campaign = whole_.campaign;
    session_.mod_scripts = whole_.mod_scripts;
    session_.build_waits = whole_.build_waits;
    session_.scouts = whole_.scouts;
    session_.records = whole_.records;
    session_.invader_prices = whole_.invader_prices;
    session_.council_winner = whole_.council_winner;
    session_.far_news = whole_.far_news;
    session_.seats_elsewhere = whole_.seats_elsewhere;
    session_.viewer = whole_.viewer;
    session_.journal.resize(std::min(session_.journal.size(), whole_.window.journal));
    if (whole_.seats) {
        session_.seats = std::make_shared<SeatMemory>(*whole_.seats);
        session_.log = whole_.log;
    }
    session_.open_window = whole_.window;
    session_.open_window->after = session_.save;  // so its lists and its place in the recording count
    // A turn that stands in a battle or at a question works on a copy of the game: it did not happen. One that a save
    // brought and that has not come to its place yet goes back as it was read, as does one that waits for a file.
    bool other = whole_.turn_of_save;  // it may be over since, in the round that failed
    if (turn_runs(session_)) {
        other = other || session_.turn->again;
        OPENMOO2_LOG_INFO("app", "the game is taken as it was before the turn");
        session_.turn.reset();  // the thread of the turn has its own pointer
    }
    // Everybody at this computer is done, also when the turn is over since: loading would run it at once, with the same
    // error. One of them can go on and end his turn again.
    const std::vector<save::Seat> humans = save::living_seats(*session_.save);
    if (!session_.turn && played_by_seats(session_) && !humans.empty() &&
        std::ranges::all_of(humans, &save::Seat::done)) {
        const bool lives = std::ranges::find(humans, session_.viewer, &save::Seat::empire) != humans.end();
        auto open = std::make_shared<save::SaveFile>(*session_.save);
        save::set_turn_done(*open, lives ? session_.viewer : humans.front().empire, false);
        session_.save = std::move(open);
        session_.open_window->before = session_.open_window->after = session_.save;
    }
    if (turn_record_lines(session_).empty()) {
        forget_battle_lines(session_);
    }  // else the save has the turn, and with it the lines it has written
    return other;
}

void LastSave::save_whole() {
    AfterError& after = told();
    if (!save_ || !whole_.save || whole_.own_files != session_.own_files) {
        // Another game was loaded or begun in this round: the one before was left by the player, this one is in its
        // file.
        OPENMOO2_LOG_INFO("app", "after the error: no game is open that could be saved");
        return;
    }
    after.game = AfterError::Game::lost;  // until it is known better
    const bool other = put_back();
    if (campaign_forbids_saving(session_)) {
        after.game = AfterError::Game::never;
        OPENMOO2_LOG_INFO("app", "after the error: the campaign allows no saving, the game is gone");
        return;
    }
    if (!other && nothing_played(session_)) {
        after.game = AfterError::Game::unchanged;
        after.file = session_.own_files->loaded_from;
    } else {
        session_.own_files->waited_for.clear();  // here a moment of waiting is worth it again
        after.why = save_(session_);
        if (after.why.empty()) {
            after.game = AfterError::Game::saved;
            after.file = error_save_path(session_);
        }
    }
    if (after.game == AfterError::Game::lost) {
        OPENMOO2_LOG_ERROR("app", "after the error: the game could not be saved: {}", after.why);
    } else {
        OPENMOO2_LOG_INFO("app", "after the error: the game is in {}{}", log::path_str(after.file),
                          after.game == AfterError::Game::unchanged ? ", nothing was played since it was loaded" : "");
    }
}

void LastSave::take_for_closing(TurnStands turn) {
    if (turn == TurnStands::paused) {
        return;  // saved as with the window of the question open
    }
    if (turn == TurnStands::happened && !session_.game_end && !played_by_seats(session_)) {
        session_.turn.reset();  // over: its record belongs into no save; the thread of the turn has its own pointer
        return;
    }
    if (whole_.save && whole_.own_files == session_.own_files) {
        (void)put_back();
        session_.game_end.reset();  // of the turn that did not happen: no score for it
        session_.end_scores.clear();
    }
}

void LastSave::save_now() noexcept {
    ended_ = true;  // once is enough
    try {
        save_whole();
    } catch (const std::exception& e) {
        OPENMOO2_LOG_ERROR("app", "after the error: the game could not be saved: {}", e.what());
    } catch (...) {
        OPENMOO2_LOG_ERROR("app", "after the error: the game could not be saved, the reason is unknown");
    }
}

LastSave::~LastSave() {
    if (!ended_ && std::uncaught_exceptions() > errors_before_) {
        OPENMOO2_LOG_ERROR("app", "an error ends the program; its text follows");
        save_now();
    }
}

}  // namespace openmoo2::app
