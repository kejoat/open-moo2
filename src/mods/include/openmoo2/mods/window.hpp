// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A window that script/window.lua of a mod fills (#2804, docs/design/scripting.md section 13; Remake only). The script
// never sees the game: it can ask for what stands in WindowFacts and for nothing else, and the program fills them from
// the copy of the game that this one person may see (save::copy_for). What comes out are finished parts with the
// program's own names in them; who draws them knows neither script nor game.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/mods/script.hpp"
#include "openmoo2/scripting/page.hpp"
#include "openmoo2/sim/empire_record.hpp"

namespace openmoo2::mods {

// What the player's data call money and research points: "BC" and "RP" in the English ones, "MC" and "FP" in the
// German. An author writes {money} and {research} in any text that a player reads in a game.
struct Units {
    std::string money{"BC"};
    std::string research{"RP"};
};
// The text with both put in; everything else in braces stays.
[[nodiscard]] std::string with_units(std::string_view text, const Units& units);

// Everything a window can learn. Lists have the numbers 1, 2, 3 ... for the script: never the number of a record, for
// gaps between those tell how much there is that the player does not know (docs/design/player-copy.md). All names
// UTF-8.
struct WindowFacts {
    struct Colony {
        std::string name{};
        std::int64_t population = 0, most_population = 0, production = 0, food = 0, research = 0, income = 0;
    };
    // An empire the player knows. What he does not know of it is empty, never 0.
    struct Empire {
        std::string name{};
        std::optional<std::uint8_t> relation{};  // place in the list of answers of game.relation
        std::optional<std::int64_t> trade{}, research{}, spies{};
    };
    std::int64_t turn = 1;    // the one he plays, from 1
    std::uint8_t person = 0;  // whose eyes these are, from 0: which of the shown numbers are his
    std::string own_name{};   // of his people
    Units units{};
    sim::TurnNumbers now{};  // his empire
    std::int64_t treasury = 0;
    std::vector<Colony> colonies{};
    std::vector<Empire> empires{};
    std::vector<sim::TurnNumbers> turns{};  // the record of his empire, rising
    std::size_t colony_on_screen = 0;       // its place in `colonies` from 1; 0 = the screen shows none of his
};

// One part as it is drawn.
struct WindowPart {
    using Kind = scripting::PagePart::Kind;
    struct Cell {
        std::string text{};
        bool number = false;  // stands at the right of its column, a dash for an unknown one, too
        bool operator==(const Cell&) const = default;
    };
    Kind kind = Kind::heading;
    std::string text{};                     // heading, text and the words of a bar: one line, its places filled
    std::vector<std::string> columns{};     // table
    std::vector<std::vector<Cell>> rows{};  // table: each as long as `columns`
    std::optional<std::int64_t> value{};    // bar; empty = not known
    std::int64_t most = 1;                  // bar
    bool operator==(const WindowPart&) const = default;
};

// Letters in one window: as many as fill some twenty screens. A text that is longer has " ... " in its middle, and the
// parts behind a full window are left out.
inline constexpr std::size_t kMostWindowLetters = 20'000;
inline constexpr std::size_t kLongestWindowText = 1'000;  // letters of one text
inline constexpr std::size_t kLongestWindowCell = 60;     // of a cell, a name and the head of a column

struct FilledWindow {
    std::vector<WindowPart> parts{};
    scripting::Fault fault = scripting::Fault::none;
    std::string detail{};  // for the log and the author, never for the player: words of the script
    std::uint64_t instructions = 0;
    bool listens = false;  // the text has a function for the moment
};
// Runs window.lua of the script once, for its page or, with the name of a screen (kPanelScreens), for its panel there.
// `shown` are the numbers of all persons: the script gets those of facts.person. `language`: of the mod's words, "en"
// or "de".
[[nodiscard]] FilledWindow fill_window(const Mod& mod, std::span<const ShownNumber> shown, const WindowFacts& facts,
                                       std::string_view language, std::string_view panel = {});

}  // namespace openmoo2::mods
