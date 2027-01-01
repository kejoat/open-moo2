// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The net under the main loop (#1179, docs/design/save-games.md "An error ends the program"): an error nobody catches
// there ends the program, but the last whole state of the running game is saved first, to a file of its own
// (kErrorSaveName). No other save is touched: such an error usually comes from the game itself and comes again.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"

namespace openmoo2::app {

struct SeatMemory;

// Declare it after everything the saving uses; it acts when it goes away because of an exception.
class LastSave {
public:
    // Writes the session's game and returns why it could not; unset = this run saves nothing by itself.
    using Save = std::function<std::string(const Session&)>;

    LastSave(Session& session, Save save);
    LastSave(const LastSave&) = delete;
    LastSave& operator=(const LastSave&) = delete;
    LastSave(LastSave&&) = delete;
    LastSave& operator=(LastSave&&) = delete;
    ~LastSave();

    // Once in every round, after input and ticks and before the drawing: the game is whole, and is remembered.
    void game_is_whole();
    // Puts the last whole state into the session and saves it. For the end of the program only: what the round has done
    // since is gone. Never throws, an error is logged.
    void save_now() noexcept;
    // The Windows session ends while a turn is being worked out (#2121): makes the session ready for the save of the
    // closed window. A turn that has happened counts, unless it ended the game or several people play (the next one
    // has not sat down yet); then, and after a failed one, the game is the one before the turn.
    void take_for_closing(TurnStands turn);
    // The loop is over and has saved what there was to save.
    void loop_ended() noexcept { ended_ = true; }

private:
    // The game itself is never changed in place: an order and a turn put another save into the session at their end, a
    // load and a new game other `own_files`. Beside it stands what a turn changes together with it.
    struct Whole {
        std::shared_ptr<const save::SaveFile> save{};  // null = no game is open, or it is over
        std::shared_ptr<const OwnFiles> own_files{};
        OpenWindow window{};  // the windows that waited, the length of the journal and of the recording
        std::vector<WaitingWindows> loaded_windows{};
        std::shared_ptr<const CampaignGame> campaign{};
        std::shared_ptr<const std::vector<mods::GameScript>> mod_scripts{};
        std::vector<BuildWait> build_waits{};
        std::vector<Scout> scouts{};
        std::shared_ptr<const sim::EmpireRecords> records{};
        std::optional<sim::InvaderPrices> invader_prices{};
        int council_winner = -1;
        std::map<std::uint16_t, std::shared_ptr<const SeatNews>> far_news{};
        std::set<std::uint16_t> seats_elsewhere{};  // an order can take somebody out of the game (LeaveGame)
        std::uint16_t viewer = 0;
        bool turn_of_save = false;  // a turn a save had brought in its middle was under way
        // Several humans at one computer: whose view the session held, with the logs of all.
        std::shared_ptr<const SeatMemory> seats{};
        MessageLog log{};
    };
    // True = a turn a save had brought in its middle was dropped: that save holds something else then.
    bool put_back();
    void save_whole();

    Session& session_;
    Save save_;
    Whole whole_{};
    int errors_before_;  // exceptions under way when it was made
    bool ended_ = false;
};

}  // namespace openmoo2::app
