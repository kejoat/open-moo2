// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the waiting room at the deciding computer may show (#2766). NetHost::waiting_room() gives a fresh copy.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/net/channel.hpp"

namespace openmoo2::app {

struct NetRoom {
    // Joining lasts until the first seat is confirmed. Back means the guest waits for the stand-in to finish.
    enum class Who : std::uint8_t { free, mine, joining, here, gone, stand_in, back };
    // None means the button is available. PLAY FOR still needs the question of S186.
    // `choice`: somebody has not chosen a race yet. `two_people`: a network game has at least so many.
    enum class Block : std::uint8_t {
        none,
        no_game,
        turn_running,
        free,
        mine,
        joining,
        here,
        gone,
        stand_in,
        choice,
        two_people
    };
    struct Buttons {
        Block remove = Block::mine, new_code = Block::mine, mine = Block::mine, play_for = Block::mine;
        Block choose = Block::no_game;  // the race of somebody who plays at this computer, in a game to be made
        friend bool operator==(const Buttons&, const Buttons&) = default;
    };
    struct Seat {
        HostTable::Person person{};
        Who who = Who::mine;
        std::optional<net::Millis> gone_since{};  // on the host's clock, also while somebody plays for them
        net::Ended ended = net::Ended::no;
        bool other_data = false;            // warning from the comparison of the two lists
        std::optional<std::string> code{};  // of a seat that nobody has: to be read out to one person
        bool closed = false;                // no code any more after too many wrong ones, until it is offered anew
        int wrong_codes = 0;                // of this offer
        Buttons buttons{};
        friend bool operator==(const Seat&, const Seat&) = default;
    };
    // What refused them, the first of each kind. The words in it come from a stranger's program: difference_text()
    // alone shows them, whose parts are checked for signs and length when they are read (net_messages.cpp).
    struct Refusal {
        net::Ended why = net::Ended::no;
        std::vector<ListDifference> differences{};
        net::Millis at = 0;                                           // on the host's clock
        friend bool operator==(const Refusal& a, const Refusal& b) {  // the same words
            return a.why == b.why && a.differences == b.differences;
        }
    };
    static constexpr std::size_t kMostRefusals = 4;

    bool to_be = false;    // the game is made with BEGIN (game_to_be.hpp); `empire` is the number of the seat then
    bool can_add = false;  // one more seat in the place of a computer player
    std::vector<Seat> seats{};
    int computers = 0;
    bool random = false;  // nobody is to know how many computer players there are (#705)
    Block begin = Block::no_game;
    bool begun = false;  // the game runs already, and the room lies over its console (HostedGame::waiting_room)
    std::vector<Refusal> refused{};  // newest first
    bool unkept = false;             // the seats cannot be written for the next start (HostedGame::waiting_room)
    bool may_return = false;         // and a seat that was ended since stands there still: its secret counts again then
    // Where the game is open (HostedGame::Where).
    bool can_change = false;  // who may join can be chosen
    bool others = false;      // people of other homes may join as well
    bool alone = false;       // this computer is in no network, so nobody else finds it
    bool lost = false;        // its address is gone, and the person here has to choose another one
    bool failed = false;      // the game cannot be opened at its address now; it is tried again
    bool moved = false;       // it has got another address since the game was opened
    bool shut = false;        // another game was loaded, and with it people of other homes may not join any more
    friend bool operator==(const NetRoom&, const NetRoom&) = default;
};

}  // namespace openmoo2::app
