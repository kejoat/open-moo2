// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What script/window.lua of a mod says should stand in a window (#2804, docs/design/scripting.md section 13): parts one
// below the other, each put together from single plain values. No place, no colour, no picture, and no text of the
// script: a text is named by its place in the mod's own texts, a name of the game is a number in a list of what the
// player knows. The program writes and draws everything.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/scripting/campaign_api.hpp"
#include "openmoo2/scripting/script_host.hpp"

namespace openmoo2::scripting {

// One value in a place of a text or in a cell of a table.
struct PageValue {
    enum class Kind : std::uint8_t {
        unknown,  // the player does not know it: a dash, never 0
        number,
        word,    // `word` names a text of the mod
        empire,  // `number`: 0 = the player's own, else its place in the list of those he knows, from 1
        colony,  // `number`: its place in the list of his own, from 1
        choice,  // the same for a line of his research targets, a star and a leader
        star,
        leader,
        item,  // `number`: of an item of a building list (mods/window.hpp)
    };
    Kind kind = Kind::unknown;
    std::int64_t number = 0;
    std::string word{};
    bool operator==(const PageValue&) const = default;
};

struct PagePart {
    enum class Kind : std::uint8_t { heading, text, table, bar, button };
    Kind kind = Kind::heading;
    std::string word{};                          // names its text; a table has none
    std::vector<PageValue> places{};             // the values for {1}, {2} ... of that text
    std::vector<std::string> columns{};          // table: the names of the texts at their heads
    std::vector<std::vector<PageValue>> rows{};  // table: the cells from the left, never more than columns
    PageValue value{};                           // bar
    std::string button{};                        // button: the name and the number that come back with a press of it
    std::int64_t number = 0;
    std::int64_t most = 1;  // bar: the value that fills it
    bool operator==(const PagePart&) const = default;
};
using Page = std::vector<PagePart>;

inline constexpr std::size_t kMostPageParts = 200;
inline constexpr std::size_t kMostPageColumns = 8;
inline constexpr std::size_t kMostPageRows = 500;  // of all tables of the page together
inline constexpr std::size_t kMostPagePlaces = 9;  // {1} to {9} of one text
inline constexpr std::size_t kMostPageButtons = 40;

// Puts the parts together and keeps them in their limits. Knows no Lua and no game.
class PageBuilder {
public:
    // One call with arguments that have been checked against the list of functions. Returns why not, "" = taken.
    [[nodiscard]] std::string add(Function part, std::span<const Value> args);
    [[nodiscard]] const Page& page() const noexcept { return page_; }
    [[nodiscard]] Page take() noexcept { return std::move(page_); }

private:
    [[nodiscard]] std::string begin(PagePart part);
    [[nodiscard]] std::string put(PageValue value);
    Page page_{};
    std::size_t rows_ = 0;
    std::size_t buttons_ = 0;
};

// A window gets as much work as one moment of a mod's script, and no order and no message.
inline constexpr Limits kWindowLimits{.instructions = 500'000,
                                      .instructions_per_turn = 500'000,
                                      .messages_per_turn = 0,
                                      .commands_per_turn = 0,
                                      .owner = Owner::window};

// A panel beside a screen (#2846) has a fixed share, whatever others there are: the eight that can stand beside one
// screen do no more work together than one script of a mod may do in a turn.
inline constexpr Limits kPanelLimits{.instructions = 150'000,
                                     .instructions_per_turn = 150'000,
                                     .messages_per_turn = 0,
                                     .commands_per_turn = 0,
                                     .owner = Owner::window};

// What a window may order for the player (#2847) with one press or at one start of his turn.
inline constexpr Limits kOrderLimits{.instructions = 500'000,
                                     .instructions_per_turn = 500'000,
                                     .messages_per_turn = 0,
                                     .commands_per_turn = kMaxCommands,
                                     .owner = Owner::window};

struct FilledPage {
    Page page{};            // empty after a fault
    EngineResult result{};  // what went wrong, and the work
    bool listens = false;   // the text has a function for this moment
};
// Runs the text and its function for the moment, `page` or `panel`. Nothing of it stays: every filling starts from
// nothing. What the game throws comes out of here as out of ScriptEngine::run; Fault::machine = this PC cannot run it
// now.
[[nodiscard]] FilledPage fill_page(ScriptEngine& engine, const ScriptText& text, const GameAccess& facts,
                                   const EventInfo& moment);

// The orders of one press or one start of a turn. Nothing is given here: they are only what the script has named.
struct CollectedOrders {
    std::vector<Command> orders{};  // empty after a fault
    EngineResult result{};
    bool listens = false;
};
// Runs the text and its function for the moment, `press` or `my_turn`, as fill_page() does for the others.
[[nodiscard]] CollectedOrders collect_orders(ScriptEngine& engine, const ScriptText& text, const GameAccess& facts,
                                             const EventInfo& moment);

}  // namespace openmoo2::scripting
