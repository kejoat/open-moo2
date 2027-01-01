// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The keys of the comforts (#234, docs/design/comfort-features.md): which key means what on which screen, and the list
// the help page shows. Pure, so tests need no window. A key that the original gives a meaning on a screen is never
// taken there: the letters work on the galaxy map only (its own buttons), everywhere else the function keys do.
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

// What the Remake's extra keys can do.
enum class ComfortAction : std::uint8_t {
    help,
    colonies,
    planets,
    fleets,
    leaders,
    races,
    info,
    research,
    end_turn,
    next_colony,  // the next colony that builds nothing
    next_fleet,   // the next own fleet that waits at a star without orders
    quick_save,
    quick_load,
    message_log,  // the message log (#293)
    run_turns,    // end turns one after the other until something wants the player (#294)
    mark_all,     // the ships of the shown fleet (#296): all, none, those able to fight, one class
    mark_none,
    mark_armed,
    mark_class,
    same_destination,  // the marked ships go where the last ones were sent
    build_lists,       // the player's build lists (#295)
    find,              // find a star, colony, fleet or leader by name (#298)
    notes,             // the list of the player's notes (#304)
    star_note,         // the note of the star whose box is open (#304)
    explore,           // the marked ships explore by themselves, or stop (#301)
    design_fill,       // weapons and systems for the ship on the design screen (#1053)
    fill_designs,      // on the build screen: sensible ships for the free design slots (#700)
    undo,              // take back the last order of the turn (#302)
    replay,            // watch the game again (#300)
    encyclopedia,      // the encyclopedia, at the page of an open help box (#305)
    battle_wait_all,   // the own ships that have not acted yet let the enemy's act first (#699)
    battle_tab_own,    // the next tab of the own side of a battle's panel (#1015), and of the target's
    battle_tab_target,
    next_track,  // another piece of music (#1882)
    mod_pages,   // the pages of the mods of this game (#2804)
    mod_panels,  // their panels beside the open screen (#2846)
};

// True for the screens of a running game that close with Escape and leave nothing unfinished: the galaxy map, the lists
// and the boxes over the map. From them the keys may go to another screen. Not: dialogs with a question, the build
// screen (an uncommitted queue), battles, the turn.
[[nodiscard]] bool is_main_screen(std::string_view screen) noexcept;
// The boxes over the galaxy map that leave it usable: the box of a star and the fleet panel. A letter they do not use
// themselves is the map's (Remake, #1804; the original does the same with its own letters).
[[nodiscard]] bool is_map_box(std::string_view screen) noexcept;
// The battles of a turn: F9 works there too, with the switch `save_in_battle` (#439).
[[nodiscard]] bool is_battle_screen(std::string_view screen) noexcept;
// Where F5 saves: wherever closing the window does, so also in the windows of a turn, at the council and between two
// people (#1133). Not in a film nor while turns run by themselves: there it does what every key does.
[[nodiscard]] bool is_save_screen(std::string_view screen) noexcept;
// The screens of a turn on which orders are given: U takes one back there (#302).
[[nodiscard]] bool is_order_screen(std::string_view screen) noexcept;

// True for the screens where the encyclopedia's key works: the main screens except the leaders (H hires there in the
// original) and the help boxes over them (#305).
[[nodiscard]] bool is_book_screen(std::string_view screen) noexcept;

// What a key press means as a comfort on the screen named `screen` (Screen::name); nullopt = the screen gets the key.
[[nodiscard]] std::optional<ComfortAction> comfort_action(std::string_view screen, const InputEvent& event,
                                                          const ComfortFeatures& on) noexcept;

// The screens of the original whose list the wheel scrolls; with the comfort `wheel_lists` off they get no wheel event.
[[nodiscard]] bool is_wheel_list(std::string_view screen) noexcept;

// The screen an action opens ("" for the actions that open none).
[[nodiscard]] std::string_view screen_of(ComfortAction action) noexcept;

// One line of the help page (UTF-8). `on` null = always listed.
struct KeyHelp {
    std::string_view keys_english;
    std::string_view keys_german;
    std::string_view english;
    std::string_view german;
    bool ComfortFeatures::* on = nullptr;
    // The action whose keys the line names (KeyAction::id); empty = found by the keys themselves. A name that is no
    // action of the player's own keys keeps the line as it is (#883).
    std::string_view action = {};
};
[[nodiscard]] std::span<const KeyHelp> key_help() noexcept;
// KeyHelp::action of the line that only a campaign has.
inline constexpr std::string_view kCampaignKeyLine = "campaign_goals";
// The same of the lines that only a game with scripts of mods has.
inline constexpr std::string_view kModPagesKeyLine = "mod_pages";
inline constexpr std::string_view kModPanelsKeyLine = "mod_panels";

}  // namespace openmoo2::ui
