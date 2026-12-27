// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a script of a campaign may ask and order (#159, docs/design/scripting.md): one table of functions with the
// allowed values of every argument, and the one place that checks each call against it. No Lua in here: whatever runs
// the script can only hand over plain values. CampaignAccess is the seam to the campaign, which fills it.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::scripting {

// Version of the list of functions, API_VERSION in a script. Counts up when functions are added; what exists keeps its
// meaning.
inline constexpr int kApiVersion = 1;

// A plain value on its way between script and game. There is no kind for fractions: the simulation has none.
using Value = std::variant<std::monostate, bool, std::int64_t, std::string>;

// Moments a script can react to.
enum class Event : std::uint8_t { turn_start, turn_end, battle_start, battle_round, goal_reached };
inline constexpr std::size_t kEventCount = 5;
[[nodiscard]] std::string_view to_string(Event event) noexcept;

// What the script is told about a moment; fields that do not belong to the event stay empty and are not passed on.
struct EventInfo {
    Event event = Event::turn_start;
    std::int64_t turn = 0;
    std::string place{};     // battles: id of the place, "" if the campaign has no name for it
    std::string attacker{};  // battles: id of the empire, "" for others (monsters)
    std::string defender{};
    std::int64_t round = 0;  // battle_round, from 1
    std::string goal{};      // goal_reached
};

// Every function of the list. Questions first, then commands (from message on).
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
};
inline constexpr std::size_t kFunctionCount = 37;

// Kinds of arguments and results.
enum class Kind : std::uint8_t {
    none,
    boolean,
    integer,   // min to max
    id,        // name given by the author: a to z first, then also digits and _, at most 40 characters
    text_key,  // key of a text of the campaign: parts like an id, joined by dots, at most 120 characters
    choice,    // one of `choices`
};

struct Param {
    std::string_view name{};
    Kind kind = Kind::none;
    std::int64_t min = 0;
    std::int64_t max = 0;
    std::span<const std::string_view> choices{};
};

struct FunctionInfo {
    Function function = Function::turn;
    std::string_view name{};
    bool command = false;
    Param result{};
    std::span<const Param> params{};
    std::string_view help{};
};

// The list, in the order of Function.
[[nodiscard]] std::span<const FunctionInfo> functions() noexcept;
[[nodiscard]] const FunctionInfo& info(Function function) noexcept;

// An order of the script; the values have been checked against the list.
struct Command {
    Function function = Function::message;
    std::vector<Value> args{};
    bool operator==(const Command&) const = default;
};

// The seam to the campaign (campaign/script.hpp fills it). It must be able to answer with every id a script invents.
class CampaignAccess {
public:
    CampaignAccess() = default;
    CampaignAccess(const CampaignAccess&) = delete;
    CampaignAccess& operator=(const CampaignAccess&) = delete;
    virtual ~CampaignAccess() = default;

    // Answers a question; the error is a sentence for the author ("no empire 'x'"). It reaches the log, never the
    // script.
    [[nodiscard]] virtual Expected<Value, std::string> ask(Function question, std::span<const Value> args) const = 0;
    // Why the command would be refused now, empty if it would be accepted. For the log as well. Changes nothing.
    [[nodiscard]] virtual std::string refusal(const Command& command) const = 0;
    // Carries the command out through the game's own checked commands (issuer: campaign). Returns like refusal().
    virtual std::string apply(const Command& command) = 0;
};

// Limits of one event, besides those of the room (room.hpp).
inline constexpr std::size_t kMaxCommands = 64;
inline constexpr std::size_t kMaxMessages = 4;
// As long as in the file of a campaign (campaign.hpp; a test compares them).
inline constexpr std::size_t kMaxIdLength = 40;
inline constexpr std::size_t kMaxTextKeyLength = 120;

// The calls of one event: checks every call, answers questions at once and collects commands. Nothing is applied here,
// so an event that ends with a fault changes nothing.
class ApiSession {
public:
    // `messages_left` and `commands_left`: what the events before it have left of the turn's number.
    explicit ApiSession(const CampaignAccess& access, std::size_t messages_left = kMaxMessages,
                        std::size_t commands_left = kMaxCommands)
        : access_(access), messages_left_(messages_left), commands_left_(commands_left) {}

    // One call of the script. A command returns true, or false when the campaign would refuse it now, the turn has had
    // too many or the map ends with an earlier one (`refused` says why). An error is a mistake of the script, as a
    // sentence. All of these words are fixed ones: those of the game may be in the player's language, and a script that
    // reads them would do something else on another PC.
    [[nodiscard]] Expected<Value, std::string> call(Function function, std::span<const Value> args);
    // Why the last command returned false.
    [[nodiscard]] const std::string& refused() const noexcept { return refused_; }
    [[nodiscard]] const std::vector<Command>& commands() const noexcept { return commands_; }
    // How many of them are messages.
    [[nodiscard]] std::size_t messages() const noexcept { return messages_; }

private:
    const CampaignAccess& access_;
    std::size_t messages_left_;
    std::size_t commands_left_;
    std::vector<Command> commands_;
    std::size_t messages_ = 0;
    bool map_ends_ = false;  // end_map is the last command of an event
    std::string refused_;
    // Words of the game for the author, into the log: the first of an event, a script can ask thousands of times.
    void note(const FunctionInfo& row, std::string_view words);
    bool noted_ = false;
};

// The table of functions as Markdown, for docs/design/scripting.md (a test compares them).
[[nodiscard]] std::string functions_markdown();

}  // namespace openmoo2::scripting
