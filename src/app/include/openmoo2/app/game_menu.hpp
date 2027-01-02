// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The game menu behind the GAME button, and Continue / Load of the main menu (#236, docs/re/game-menu.md): connects
// the screens of ui/game_menu.hpp with the save games of save_slots.hpp.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// What the menu needs of the running program; everything may be unset.
struct GameMenuHost {
    std::function<std::pair<int, int>()> volumes{};  // music and effects, percent
    std::function<void(bool effects, int percent, bool released)> set_volume{};
    std::function<void()> keep_volumes{};               // writes them down
    std::function<ui::Transition()> remake_settings{};  // opens the remake's own settings; unset = Classic
};

// The menu over the galaxy map of the running game. `options` and `session` must outlive the screen. Errors name the
// missing data.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_game_menu(const Options& options,
                                                                                Session& session, GameMenuHost host);

// Alt + F9 (`load`) and Alt + F10 on the original's map: asks whether to load the slot used last or to save into it
// (docs/re/game-menu.md "Two keys of the map for the slot used last"). Without such a slot nothing happens.
[[nodiscard]] ui::Transition ask_about_last_slot(const Options& options, Session& session, bool load);

// The load list of the main menu.
// `several`: opened by LOAD in the multi-player set-up, a game of one player is refused with a word where to load it.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_load_list(const Options& options,
                                                                                Session& session, bool several = false);
// The two faults of the original's list for several (#604): a refused slot is named one too low, the dates have no
// month. Each is mended only by its entry of the bug-fix menu.
struct MultiplayerListFixes {
    bool month = false;        // fix.ui.load_list_month
    bool slot_number = false;  // fix.ui.load_slot_number
};
// The list stands before a game, so the choice of the last new Classic game counts; none yet = the original.
[[nodiscard]] MultiplayerListFixes multiplayer_list_fixes(const std::optional<std::vector<std::string>>& chosen);
// The number the notice names for the refused row `row` (0 = the first slot).
[[nodiscard]] int refused_slot_number(const MultiplayerListFixes& fixes, std::size_t row) noexcept;
// The date line of a slot; `month` is the data's short name of it.
[[nodiscard]] std::string multiplayer_list_date(const MultiplayerListFixes& fixes, std::string_view month, int day,
                                                int year, int hour, int minute);
// Classic: the original's own list behind that button (docs/re/hotseat.md, #586).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_multiplayer_load_list(const Options& options,
                                                                                            Session& session);
// Classic: what LOAD of the set-up says when no slot holds a game for several; empty = the list opens.
[[nodiscard]] std::string no_multiplayer_save(const Session& session);

// Which buttons of the main menu have something to load: Continue needs a game in the auto-save slot, Load any save.
struct MainMenuSaves {
    bool can_continue = false;
    bool can_load = false;
};
[[nodiscard]] MainMenuSaves main_menu_saves(const Session& session);
// Loads this save from the main menu, as a click on its row in the load list does.
[[nodiscard]] ui::Transition open_saved_game(const Options& options, Session& session,
                                             const std::filesystem::path& file);
// When the second is over in which one click waits for files that another program holds; empty = it has not waited yet.
using ClickWait = std::optional<std::chrono::steady_clock::time_point>;
// One step of Continue (docs/design/save-games.md "What Continue opens"): what it asks, and what it opens when nothing
// is left to ask. After a YES the save he took is the one the next step compares with, so nothing that may be newer
// than what is opened goes unnamed.
struct ContinueStep {
    enum class Ask : std::uint8_t {
        nothing,  // `opens` is opened; not ready = there is nothing to open
        newer,    // `newer` was written after `opens`, or may have been; without `opens` a NO only goes on asking
        further,  // `further` is a further state of the game in `opens`
        damaged,  // `other` cannot be loaded: `opens` instead?
        held,     // `other` cannot be read just now
    };
    Ask ask = Ask::nothing;
    SaveSlot opens{};
    SaveSlot other{};
    std::optional<NewerState> newer{};
    std::optional<FurtherState> further{};
    std::filesystem::path own{};   // slot 10 or CLOSED: what Continue has by itself
    std::filesystem::path left{};  // what `opens` takes the place of when he agrees to a question about a damaged save
    bool picked = false;           // `opens` is a save he said YES to
    std::string answers{};         // what he has said so far (no_to, settled_by)
    ClickWait until{};             // of the click that led here
};
// Both are a click and wait up to a second while another program holds any save they read (#2904); in Classic for none.
[[nodiscard]] ContinueStep first_step(const Session& session);
// After the answer to `before`. Not for a NO about a damaged save: that ends Continue.
[[nodiscard]] ContinueStep next_step(const Session& session, const ContinueStep& before, bool yes);
// Continue: loads the auto-save slot, or the newer save of a closed window (continue_slot). In the Remake the player is
// asked first about everything else that may have been written later, one question after the other.
[[nodiscard]] ui::Transition continue_game(const Options& options, Session& session);

// The player leaves the program from inside a game: the game goes to the auto-save slot first, as in the original. An
// error is shown in a question whether to leave anyway. Nothing is saved without a game or in a headless run without a
// save folder.
[[nodiscard]] ui::Transition leave_program(const Options& options, Session& session);

// The same on another way out of a running game: saved first, then `then`; when it cannot be saved the player is asked.
// `stay` = what a no to that does; without it the question only closes.
[[nodiscard]] ui::Transition leave_saved(const Options& options, Session& session,
                                         const std::function<ui::Transition()>& then,
                                         const std::function<ui::Transition()>& stay = {});

// QUIT where no game runs: at once, but for a campaign in the editor that could not be saved (#1638), which is asked
// for.
[[nodiscard]] ui::Transition quit_program(Session& session);

// The window is closed (#603): the game is saved (write_closing_save). Null = the program ends; else the same question
// as above, which has to be shown. `may_ask`: somebody can answer it. A run by a machine is never asked, nor when the
// system ends the program: then the log says what was lost. `standing`: lives as long as the question.
[[nodiscard]] std::unique_ptr<ui::Screen> close_program(const Options& options, Session& session, bool may_ask,
                                                        std::shared_ptr<void> standing = {});

}  // namespace openmoo2::app
