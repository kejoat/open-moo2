// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The messages of the turn summary as the original words them (docs/re/info-screen.md "Turn summary"): a record of the
// message queue becomes text parts, each one a format of the R strings with its values. The names a save holds
// (empires, stars, ships, officers) are filled in here; the caller adds the texts of the player's data. Pure,
// read-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {

// One value of a summary format.
struct SummaryValue {
    enum class Kind : std::uint8_t {
        number,        // `value`
        name,          // `name`
        planet,        // `name` = the star, `value` = the planet's place 1..5 (the first place is a word)
        r_string,      // R string `value`; `name` fills its %s when it has one
        building,      // building `value`
        item,          // production item `value` (a code below 0); a ship refit carries its `name`
        ship_class,    // hull class `value`
        technologies,  // technology `value`, and `other` when it is not 0
        race,          // `name` = the race of an empire as its record has it
    };
    Kind kind = Kind::number;
    int value = 0;
    int other = 0;
    std::string name{};
    friend bool operator==(const SummaryValue&, const SummaryValue&) = default;
};

// Texts of the program instead of a format of the game, as `r_string` below 0: -1 is the plain value (#1301).
inline constexpr int kOwnSettlersStarClosed = -2;  // number, planet
inline constexpr int kOwnSettlersColonyGone = -3;  // number, planet
inline constexpr int kOwnSpyWithoutRoom = -4;      // planet
inline constexpr int kOwnElectionWar = -5;         // race

// One format with its values in the order of the format; the parts of a message follow each other without a blank (the
// formats of the later parts start with blanks).
struct SummaryPart {
    int r_string = 0;
    std::vector<SummaryValue> values{};
    friend bool operator==(const SummaryPart&, const SummaryPart&) = default;
};

// The text parts of one message.
struct SummaryMessage {
    std::vector<SummaryPart> parts{};  // empty: a kind the original prints nothing for
    int colony = -1;                   // the viewer's colony a click on the message opens, -1 = none
    friend bool operator==(const SummaryMessage&, const SummaryMessage&) = default;
};

// What the sentence of a message tells (save::copy_for, #1567): the records it names, by number, and the message with
// nothing but that. A message can hold more: who killed a spy although nobody knows it, which ship of a stranger was
// lost. Two messages with the same sentence have the same `told`, but for the number of a stranger's ship.
struct SummaryRecords {
    std::vector<int> empires{}, stars{}, planets{}, leaders{};
    std::vector<int> ships{}, ship_classes{}, ship_prices{}, ship_owners{};  // whose name, class, price, owner it tells
    MessageRecord told{};
};

// `spy_word_first` = the Italian word order of the message about a killed spy.
[[nodiscard]] SummaryMessage summary_message(const TurnState& state, int viewer, const MessageRecord& record,
                                             bool spy_word_first = false);
// What summary_message() reads for the message. summary_message() says the same about `told`.
[[nodiscard]] SummaryRecords summary_records(const TurnState& state, int viewer, const MessageRecord& record);

}  // namespace openmoo2::sim
