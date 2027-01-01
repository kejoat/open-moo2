// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows of mods in a running game (#2804, docs/design/scripting.md section 13; Remake only): what the person at
// the computer may know as plain facts for script/window.lua, the page it fills, the list of the scripts of this game
// and the end of one by hand. Nothing here changes the game or a save but the last.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "mod_order_facts.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/ui/game_scripts_screen.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"

namespace openmoo2::app {

// ---- the seam: the only place that looks at a game for a window ----

// Everything window.lua can learn, taken from the copy of the game this person gets (save::copy_for) and from the
// record of his own turns. What the copy has blank or only for show is left empty here, never handed on as 0. Nothing
// behind this function has the game. `colony`: the record of the one on the screen, for a panel beside it; the script
// gets its place in the list of his own, or nothing. `keys`: also the facts for a mod that asks for orders (#2847), and
// the records behind all lists, which stay with the program. It has to live as long as the facts.
[[nodiscard]] Expected<mods::WindowFacts, std::string> window_facts(const Session& session,
                                                                    std::optional<std::uint16_t> colony = {},
                                                                    WindowKeys* keys = nullptr);

// ---- the pages ----

// The pages that are filled: kept until the game, its scripts or the language are others, so nobody waits twice and a
// script does its work once. A fault of a window.lua stands until the game is loaded again.
struct ModPages {
    struct One {
        std::string mark{};   // of its script
        bool fault = false;   // in its page or in a panel: none of its windows is filled any more
        bool silent = false;  // its text has no function for a page
        std::weak_ptr<const save::SaveFile> game{};
        std::weak_ptr<const std::vector<mods::GameScript>> scripts{};
        std::uint16_t viewer = 0;
        Language language = Language::english;
        std::vector<Scout> scouts{};
        std::int64_t turn = 1;
        std::vector<mods::WindowPart> parts{};
        bool filled = false;
    };
    std::vector<One> all{};
    std::uint32_t runs = 0;  // how often a text has run, for the tests
};

// Whether windows of mods may open at all: a game is running and was not left for the main menu, the Remake, a game
// with one person, no campaign, no turn in the middle, and the question about the scripts answered.
[[nodiscard]] bool mod_windows_open(const Session& session);
// Whether a window of this script had a fault in this game; notes one, for its author in the log, too.
[[nodiscard]] bool window_failed(const Session& session, const mods::GameScript& script);
void note_window_fault(Session& session, const mods::GameScript& script, const mods::FilledWindow& window);
// Finished parts as the screen draws them.
[[nodiscard]] std::vector<ui::ModPagePart> drawn_parts(std::span<const mods::WindowPart> parts);
// Whether this script has a page that can be opened now.
[[nodiscard]] bool has_mod_page(const Session& session, std::size_t script);
// The page of a script, filled when it is not yet. A fault, a page without parts and a PC that cannot run it just now
// are told in a sentence of the program in its place.
[[nodiscard]] ui::ModPage mod_page(Session& session, std::size_t script);

// ---- the windows ----

// The key of the pages on the map: the one page there is, else the list. False = the game has no script, and the key
// does nothing.
[[nodiscard]] bool has_mod_windows(const Session& session);
[[nodiscard]] ui::Transition open_mod_windows(Session& session);
// The list of this game's scripts; `mods` opens the window Mods from it.
[[nodiscard]] ui::Transition open_game_scripts(Session& session);
[[nodiscard]] std::vector<ui::GameScriptRow> game_script_rows(const Session& session);
// Ends a script in this game for good, as a no to the question at a load does. What it has changed stays.
void end_mod_script(Session& session, std::size_t script);
// The question before it, in the player's language (UTF-8).
[[nodiscard]] std::string end_script_question(const Session& session, const mods::GameScript& script);

}  // namespace openmoo2::app
