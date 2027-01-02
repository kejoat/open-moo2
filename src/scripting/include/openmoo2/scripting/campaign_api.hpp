// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a script of a campaign or of a mod may ask and order (#159, #2801, docs/design/scripting.md): one table of
// functions with the allowed values of every argument, and the one place that checks each call against it. No Lua in
// here: whatever runs the script can only hand over plain values. GameAccess is the seam to the game, which the
// campaign and the mods fill.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::scripting {

// Whose script it is. A campaign names empires and places by the ids of its map, a mod only empires, by their number. A
// window (script/window.lua of a mod, #2804) names neither: it knows only what one person may see.
enum class Owner : std::uint8_t { campaign, mod, window };
inline constexpr std::size_t kOwnerCount = 3;

// Who has a function or a moment: one bit for each Owner. What a row does not name a kind of script for, that kind does
// not have, so a new kind begins with nothing.
enum class For : std::uint8_t { nobody = 0, campaigns = 1, mods = 2, both = 3, windows = 4, all = 7 };
[[nodiscard]] constexpr bool includes(For scripts, Owner owner) noexcept {
    return ((static_cast<unsigned>(scripts) >> static_cast<unsigned>(owner)) & 1U) != 0;
}

// Version of the list of functions, API_VERSION in a script: each kind has its own. Counts up when functions are
// added; what exists keeps its meaning. A saved game goes on with the version its scripts began with: each row says
// since which one it is there, so an older script finds exactly the list it was written for.
inline constexpr std::array<int, kOwnerCount> kApiVersions{1, 5, 4};
[[nodiscard]] constexpr int newest_version(Owner owner) noexcept {
    return kApiVersions[static_cast<std::size_t>(owner)];
}
// Whether such a script has use("NAME") for files of its own (#2953): those of mods since the version of then, those of
// campaigns are one file.
[[nodiscard]] constexpr bool has_use(Owner owner, int version) noexcept {
    return (owner == Owner::mod && version >= 5) || (owner == Owner::window && version >= 4);
}

// The answers of a question to a person (act.ask): keys of texts, and the one that counts when he gives none.
struct Answers {
    std::vector<std::string> keys{};
    std::string closed{};
    friend bool operator==(const Answers&, const Answers&) = default;
};
inline constexpr std::size_t kMostAnswers = 4;

// A plain value on its way between script and game. There is no kind for fractions: the simulation has none.
using Value = std::variant<std::monostate, bool, std::int64_t, std::string, Answers>;

// Moments a script can react to.
enum class Event : std::uint8_t {
    turn_start,
    turn_end,
    battle_start,
    battle_round,
    goal_reached,
    page,
    panel,
    answered,
    colony_founded,
    colony_lost,
    technology_known,
    battle_fought,
    press,    // a button of its window was pressed (#2847)
    my_turn,  // the player's turn begins, and the mod may act by itself
};
inline constexpr std::size_t kEventCount = 14;
[[nodiscard]] std::string_view to_string(Event event) noexcept;
// Whether such a script can listen to the moment, with the newest list or with an older one: a mod to the start and the
// end of a turn, to the answer to its question and to what happens (is_happening), a window only to being filled, as a
// page or as a panel, and to the two moments in which it may order something for the player.
[[nodiscard]] bool has_event(Owner owner, Event event) noexcept;
[[nodiscard]] bool has_event(Owner owner, Event event, int version) noexcept;
// The moments of a mod that come as often as something happens: none in one turn, a hundred in another (#2802).
[[nodiscard]] constexpr bool is_happening(Event event) noexcept {
    return event >= Event::colony_founded && event <= Event::battle_fought;
}

// What the script is told about a moment; fields that do not belong to the event stay empty and are not passed on.
struct EventInfo {
    Event event = Event::turn_start;
    std::int64_t turn = 0;
    std::string place{};     // battles: id of the place, "" if the campaign has no name for it
    std::string attacker{};  // battles: id of the empire, "" for others (monsters)
    std::string defender{};
    std::int64_t round = 0;   // battle_round, from 1
    std::string goal{};       // goal_reached
    std::string screen{};     // panel: the screen it stands beside
    std::int64_t colony = 0;  // panel: the colony on that screen, its place in the list of his own; 0 = none of his
    // For mods: empires, stars and the places of a planet at its star are counted from 1; 0 = nobody, or none of these.
    std::int64_t who = 0;    // what happens; answered: the empire that was asked
    std::string question{};  // answered: the keys of act.ask
    std::string answer{};
    std::int64_t star = 0;
    std::int64_t planet = 0;
    bool outpost = false;
    std::int64_t technology = 0;
    std::int64_t attacks = 0;  // battle_fought
    std::int64_t defends = 0;
    std::int64_t winner = 0;
    std::int64_t left_out = -1;  // turn_end of a mod: moments of this turn that it was not told; -1 = no such field
    std::string button{};        // press: the name that the script gave the button
    std::int64_t number = 0;     // press: the number beside it
};

// Every function of the list. Questions first, then commands (from message on), then the parts of a window (from
// heading on). Then what came with the orders for the player (#2847): questions, orders, parts. Last the questions of a
// mod's rule script about single things (#2951), from every_star on; several have the name of a window's question.
enum class Function : std::uint8_t {
    turn,
    map,
    difficulty,
    flag,
    counter,
    goal_state,
    eliminated,
    treasury,
    income,
    colonies,
    population,
    systems,
    fleet_strength,
    owns_star,
    explored,
    ships_at,
    buildings,
    has_technology,
    has_leader,
    in_contact,
    at_war,
    treaty,
    empires,
    person,
    shown,
    own,
    own_at,
    colony,
    met_empires,
    relation,
    dealings,
    random,
    message,
    show_goal,
    end_goal,
    set_flag,
    add,
    end_map,
    give_money,
    give_technology,
    give_leader,
    give_building,
    reveal_star,
    set_treaty,
    lock_treaty,
    declare_war,
    change_relation,
    tell,
    show,
    give_research,
    add_people,
    set_special,
    ask,
    heading,
    text,
    table,
    column,
    row,
    bar,
    number,
    word,
    empire_name,
    colony_name,
    tax_now,
    choices,
    choice,
    item,
    can_build,
    has_building,
    price,
    people_at,
    fleets,
    fleet,
    stars,
    star,
    leaders,
    leader,
    tax,
    research,
    build,
    unbuild,
    buy,
    people,
    send,
    post,
    war,
    scrap,
    sell,
    dismiss,
    button,
    choice_name,
    item_name,
    star_name,
    leader_name,
    every_star,
    any_star,
    explored_by,
    ships_in_orbit,
    planet,
    special,
    colony_at,
    workers_at,
    people_of,
    building_at,
    item_at,
    empire_fleets,
    empire_fleet,
    empire_ships,
    empire_ship,
    design,
    empire_leaders,
    empire_leader,
    leader_serves,
    between,
    travellers,
    traveller,
};
inline constexpr std::size_t kFunctionCount = 116;
// Whether it asks for a single star, planet, colony, ship or leader of the whole game (#2951).
[[nodiscard]] constexpr bool is_sight(Function function) noexcept {
    return function >= Function::every_star && function <= Function::traveller;
}
// What a question costs in instructions: one that may look through all stars or ships, and one that reads a single
// value.
inline constexpr std::uint32_t kQuestionPrice = 200, kLookPrice = 40;

// Kinds of arguments and results.
enum class Kind : std::uint8_t {
    none,
    boolean,
    integer,   // min to max
    id,        // name given by the author: a to z first, then also digits and _, at most 40 characters
    text_key,  // key of a text of the campaign: parts like an id, joined by dots, at most 120 characters
    choice,    // one of `choices`
    empire,    // campaign: an id; mod: the number of an empire, from 1; a window cannot name one
    answers,   // 1 to kMostAnswers keys of texts, each another one, and which of them is the one for "closed"
};
// The largest number a script of a mod may write for an empire; whether the game has it is the game's answer.
inline constexpr std::int64_t kMostEmpireNumber = 99;
// What a planet can have that is nothing but a value of it (act.set_special), in the order of sim::PlanetSpecial.
inline constexpr std::array<std::string_view, 4> kPlanetSpecials{"none", "gold", "gems", "artifacts"};
// What game.special can answer: those, and what belongs to the game and no order can set.
inline constexpr std::array<std::string_view, 8> kPlanetFinds{"none",    "gold",        "gems",     "artifacts",
                                                              "natives", "lost_colony", "guardian", "other"};

struct Param {
    std::string_view name{};
    Kind kind = Kind::none;
    std::int64_t min = 0;
    std::int64_t max = 0;
    std::span<const std::string_view> choices{};
    bool or_nil = false;  // nil is a value, too: not known
};

struct FunctionInfo {
    Function function = Function::turn;
    std::string_view name{};
    bool command = false;
    Param result{};
    std::span<const Param> params{};
    std::string_view help{};
    For scripts = For::campaigns;
    bool part = false;  // names a part of a window and is no order: `page` instead of `act`
    int since = 1;      // the version of its list in which it came
    // An order for the player that he cannot take back or that costs him something for good: only behind a button,
    // alone, and behind a question of the program.
    bool binds = false;
    std::uint32_t price = kQuestionPrice;  // of a question or an order; the parts of a window have one of their own
    [[nodiscard]] constexpr bool is_for(Owner owner) const noexcept { return includes(scripts, owner); }
    [[nodiscard]] constexpr bool is_for(Owner owner, int version) const noexcept {
        return is_for(owner) && since <= version;
    }
};

// Where a script finds the function: "game", "act" or "page".
[[nodiscard]] std::string_view table_of(const FunctionInfo& row) noexcept;

// The list, in the order of Function.
[[nodiscard]] std::span<const FunctionInfo> functions() noexcept;
[[nodiscard]] const FunctionInfo& info(Function function) noexcept;

// An order of the script; the values have been checked against the list.
struct Command {
    Function function = Function::message;
    std::vector<Value> args{};
    bool operator==(const Command&) const = default;
};

// The seam to the game (campaign/script.hpp and mods/script.hpp fill it). It must be able to answer with every id and
// every number a script invents.
class GameAccess {
public:
    GameAccess() = default;
    GameAccess(const GameAccess&) = delete;
    GameAccess& operator=(const GameAccess&) = delete;
    virtual ~GameAccess() = default;

    // Answers a question; the error is a sentence for the author ("no empire 'x'"). It reaches the log, never the
    // script.
    [[nodiscard]] virtual Expected<Value, std::string> ask(Function question, std::span<const Value> args) const = 0;
    // Why the command would be refused now, empty if it would be accepted. For the log as well. Changes nothing.
    [[nodiscard]] virtual std::string refusal(const Command& command) const = 0;
    // Carries the command out through the game's own checked commands. Returns like refusal().
    virtual std::string apply(const Command& command) = 0;
};

// Limits of one event, besides those of the room (room.hpp).
inline constexpr std::size_t kMaxCommands = 64;
inline constexpr std::size_t kMaxMessages = 4;
inline constexpr std::size_t kMaxModMessages = 1;   // of a mod's script; one more is no error but `false`
inline constexpr std::size_t kMaxModQuestions = 1;  // the same; of a turn, which the game looks after
// As long as in the file of a campaign (campaign.hpp; a test compares them).
inline constexpr std::size_t kMaxIdLength = 40;
inline constexpr std::size_t kMaxTextKeyLength = 120;
// Whether the text is a name as Kind::id allows it.
[[nodiscard]] bool is_id(std::string_view text) noexcept;

class PageBuilder;  // page.hpp

// The moments in which a window may order something for the player.
enum class OrderMoment : std::uint8_t { press, my_turn };

// The calls of one event: checks every call, answers questions at once and collects commands. Nothing is applied here,
// so an event that ends with a fault changes nothing.
class ApiSession {
public:
    // `messages_left` and `commands_left`: what the events before it have left of the turn's number.
    explicit ApiSession(const GameAccess& access, std::size_t messages_left = kMaxMessages,
                        std::size_t commands_left = kMaxCommands, Owner owner = Owner::campaign,
                        std::optional<int> version = std::nullopt)
        : access_(access),
          messages_left_(messages_left),
          commands_left_(commands_left),
          owner_(owner),
          version_(version.value_or(newest_version(owner))) {}
    // Of a window: its parts go to `page`, and there is no order at all.
    ApiSession(const GameAccess& access, PageBuilder& page)
        : access_(access),
          messages_left_(0),
          commands_left_(0),
          owner_(Owner::window),
          version_(newest_version(Owner::window)),
          page_(&page) {}
    // Of a window that may order something for the player: there are no parts. What binds needs a press, and stands
    // alone in it.
    ApiSession(const GameAccess& access, OrderMoment moment)
        : access_(access),
          messages_left_(0),
          commands_left_(kMaxCommands),
          owner_(Owner::window),
          version_(newest_version(Owner::window)),
          orders_(moment) {}

    // One call of the script. A command returns true, or false when the campaign would refuse it now, the turn has had
    // too many or the map ends with an earlier one (`refused` says why). An error is a mistake of the script, as a
    // sentence. All of these words are fixed ones: those of the game may be in the player's language, and a script that
    // reads them would do something else on another PC.
    [[nodiscard]] Expected<Value, std::string> call(Function function, std::span<const Value> args);
    // The line of the script at which the call stands and its file ("lib/words.lua"), told by who reads the script;
    // 0 = not known. The trial of the tool names them (#3022).
    void at_line(std::uint32_t line, std::string_view file = {}) {
        line_ = line;
        file_ = file;
    }
    [[nodiscard]] std::uint32_t line() const noexcept { return line_; }
    [[nodiscard]] const std::string& file() const noexcept { return file_; }
    // Why the last command returned false.
    [[nodiscard]] const std::string& refused() const noexcept { return refused_; }
    [[nodiscard]] const std::vector<Command>& commands() const noexcept { return commands_; }
    // How many of them are messages.
    [[nodiscard]] std::size_t messages() const noexcept { return messages_; }

private:
    const GameAccess& access_;
    std::size_t messages_left_;
    std::size_t commands_left_;
    Owner owner_;
    int version_;  // of the list of functions
    PageBuilder* page_ = nullptr;
    std::optional<OrderMoment> orders_{};  // of a window
    std::vector<Command> commands_;
    std::size_t messages_ = 0;
    std::size_t questions_ = 0;
    bool map_ends_ = false;  // end_map is the last command of an event
    std::string refused_;
    // Why a window may not give this order now; empty = it may.
    [[nodiscard]] std::string_view order_out_of_place(const FunctionInfo& row) const noexcept;
    // Words of the game for the author, into the log: the first of an event, a script can ask thousands of times.
    void note(const FunctionInfo& row, std::string_view words);
    bool noted_ = false;
    std::uint32_t line_ = 0;
    std::string file_;
};

// The table of functions of such a script as Markdown, for docs/design/scripting.md (a test compares them).
[[nodiscard]] std::string functions_markdown(Owner owner = Owner::campaign);

}  // namespace openmoo2::scripting
