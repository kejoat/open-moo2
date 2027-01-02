// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A window that script/window.lua of a mod fills (#2804, docs/design/scripting.md section 13; Remake only). The script
// never sees the game: it can ask for what stands in WindowFacts and for nothing else, and the program fills them from
// the copy of the game that this one person may see (save::copy_for). What comes out are finished parts with the
// program's own names in them; who draws them knows neither script nor game.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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

// The number a script has for an item of a building list: 1 to 48 a building, as in main.lua; the others are 200 and
// the number of the queue's own code: 202 trade goods, 203 housing, 207 a spy, 211 a transport, 212 a colony ship, 215
// freighters, 216 the largest warship, 217 an outpost ship, 250 to 254 his designs. 300 = a ship that is being built or
// refitted already: it has no number with which another one could be ordered.
inline constexpr std::int64_t kItemSpecial = 200;
inline constexpr std::int64_t kItemShip = 300;
[[nodiscard]] std::int64_t item_number(std::int16_t code) noexcept;
// The code for a number that act.build may name; nothing = there is none.
[[nodiscard]] std::optional<std::int16_t> item_code(std::int64_t number) noexcept;

// The lists of OrderFacts, as they are fetched: each at the first question about it, for in a large game all of them
// together take longer than a page may.
enum class OrderPart : std::uint8_t {
    choices,
    colonies,  // what stands in their lists, their buildings and people
    offers,    // of one colony: what it can build, and the price of its first item
    items,
    stars,  // and the fleets in orbit of them
    leaders,
};
inline constexpr std::size_t kOrderParts = 6;

// What a mod that asks for orders may know besides (#2847): the things that its orders can name. Only he whose copy of
// the game it was made from knows them, too.
struct OrderFacts {
    struct Choice {  // a line of the box of the research targets
        std::string name{};
        std::int64_t technology = 0, cost = 0;
        bool chosen = false;
    };
    struct Colony {                             // the same places as in WindowFacts::colonies
        std::vector<std::int64_t> list{};       // its building list, from the first item on
        std::vector<std::int64_t> can_build{};  // rising
        std::vector<std::int64_t> buildings{};  // rising
        std::optional<std::int64_t> price{};    // of the first item, BC; empty = it cannot be bought
        std::array<std::int64_t, 3> people{};   // farmers, workers, scientists
        bool offered = false;                   // `can_build` and `price` were fetched
    };
    struct Star {
        std::string name{};
        std::int64_t colonies = 0, armed = 0;  // his
        bool explored = false;
        bool open = false;  // a mod may send a fleet there: explored, nobody else's colony, no danger that he knows of
    };
    struct Fleet {
        std::int64_t star = 0;  // place in `stars`, from 1
        std::int64_t ships = 0, armed = 0, settlers = 0, transports = 0;
    };
    struct Leader {
        std::string name{};
        std::int64_t level = 0;
        bool governs = false;     // colonies; the others serve on ships
        std::int64_t colony = 0;  // the place of the first of his colonies there, 0 = in the pool or on the way
    };
    static constexpr std::size_t kMostItems = 7;  // places in a building list
    std::int64_t tax = 0;
    std::vector<Choice> choices{};
    std::vector<Colony> colonies{};
    std::vector<Star> stars{};
    std::vector<Fleet> fleets{};
    std::vector<Leader> leaders{};
    std::map<std::int64_t, std::string> items{};  // the names of all items that there are

    // Fills a list that is not there yet; empty = all of them are (made-up facts). `colony` from 1, for the offers.
    std::function<void(OrderFacts&, OrderPart, std::size_t colony)> fetch{};
    std::array<bool, kOrderParts> there{};
    // Before a list is looked at. Costs something once.
    void need(OrderPart part, std::size_t colony = 0);
    void need_all();
};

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
    std::vector<sim::TurnNumbers> turns{};       // the record of his empire, rising
    std::size_t colony_on_screen = 0;            // its place in `colonies` from 1; 0 = the screen shows none of his
    mutable std::optional<OrderFacts> orders{};  // for a mod that asks for orders; grows while it is asked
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
    std::string button{};                   // button: what comes back with a press of it
    std::int64_t number = 0;
    bool operator==(const WindowPart&) const = default;
};

// Letters in one window: as many as fill some twenty screens. A text that is longer has " ... " in its middle, and the
// parts behind a full window are left out.
inline constexpr std::size_t kMostWindowLetters = 20'000;
inline constexpr std::size_t kLongestWindowText = 1'000;  // letters of one text
inline constexpr std::size_t kLongestWindowCell = 60;     // of a cell, a name and the head of a column
// Of a message, a question and an answer of a script, so that each fits its box.
inline constexpr std::size_t kLongestMessage = 600, kLongestQuestion = 300, kLongestAnswer = 60;

// Names of texts of the author that are shown, each with the fewest letters that one of its places has room for:
// what is longer is cut in its middle, and the tool says so (#3023).
using TextRooms = std::map<std::string, std::size_t, std::less<>>;
void note_room(TextRooms& rooms, const std::string& name, std::size_t most);

struct FilledWindow {
    std::vector<WindowPart> parts{};
    scripting::Fault fault = scripting::Fault::none;
    std::string detail{};  // for the log and the author, never for the player: words of the script
    std::uint64_t instructions = 0;
    bool listens = false;     // the text has a function for the moment
    std::uint32_t used = 0;   // one bit for each of Mod::lib that it has run
    std::string wrong_use{};  // for the author (scripting::EngineResult)
    TextRooms texts{};        // the author's texts that its parts name
};
// Runs window.lua of the script once, for its page or, with the name of a screen (kPanelScreens), for its panel there.
// `shown` are the numbers of all persons: the script gets those of facts.person. `language`: of the mod's words, "en"
// or "de".
[[nodiscard]] FilledWindow fill_window(const Mod& mod, std::span<const ShownNumber> shown, const WindowFacts& facts,
                                       std::string_view language, std::string_view panel = {});

// ---- orders for the player (#2847) ----

// One order that the script has named, checked against the facts: every number is a place in a list of them, from 1, or
// what its kind says.
struct WindowOrder {
    enum class Kind : std::uint8_t {
        tax,       // amount = percent
        research,  // thing = a choice
        build,     // thing = a colony, amount = the number of the item
        unbuild,   // thing = a colony, amount = the place in its list, from 1
        buy,       // thing = a colony
        people,    // thing = a colony, from and to = a job (0 farmers, 1 workers, 2 scientists), amount of them
        send,      // thing = a fleet, to = a star
        post,      // thing = a leader, to = a colony, 0 = the pool
        war,       // thing = an empire that he knows
        scrap,     // thing = a fleet
        sell,      // thing = a colony, amount = a building
        dismiss,   // thing = a leader
    };
    Kind kind = Kind::tax;
    std::size_t thing = 0, from = 0, to = 0;
    std::int64_t amount = 0;
    bool operator==(const WindowOrder&) const = default;
};
inline constexpr std::size_t kWindowOrderKinds = 12;
// He cannot take it back, or it costs him something for good: it needs a press and a question of the program.
[[nodiscard]] bool binds(WindowOrder::Kind kind) noexcept;

// Which button was pressed; without a name the turn of the player begins.
struct WindowPress {
    std::string button{};
    std::int64_t number = 0;
};
struct WindowOrders {
    std::vector<WindowOrder> orders{};  // in the order in which they were named; empty after a fault
    scripting::Fault fault = scripting::Fault::none;
    std::string detail{};
    std::uint64_t instructions = 0;
    bool listens = false;
    std::uint32_t used = 0;   // one bit for each of Mod::lib that it has run
    std::string wrong_use{};  // for the author (scripting::EngineResult)
};
// Asks window.lua what it wants ordered. Nothing is ordered here, and nothing that is not in the facts can be named.
// Without `facts.orders` or for a mod that does not ask for the moment in mod.json nothing runs.
[[nodiscard]] WindowOrders ask_orders(const Mod& mod, std::span<const ShownNumber> shown, const WindowFacts& facts,
                                      const WindowPress& press);

}  // namespace openmoo2::mods
