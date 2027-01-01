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
    enum class Block : std::uint8_t { none, no_game, turn_running, free, mine, joining, here, gone, stand_in };
    struct Buttons {
        Block remove = Block::mine, new_code = Block::mine, mine = Block::mine, play_for = Block::mine;
        friend bool operator==(const Buttons&, const Buttons&) = default;
    };
    struct Seat {
        HostTable::Person person{};
        Who who = Who::mine;
        std::optional<net::Millis> gone_since{};  // on the host's clock, also while somebody plays for them
        net::Ended ended = net::Ended::no;
        bool other_data = false;            // warning from the comparison of the two lists
        std::optional<std::string> code{};  // an invitation for a free seat, from piece 6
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

    std::vector<Seat> seats{};
    int computers = 0;
    Block begin = Block::no_game;
    bool begun = false;  // the game runs already, and the room lies over its console (HostedGame::waiting_room)
    std::vector<Refusal> refused{};  // newest first
    bool unkept = false;             // the seats cannot be written for the next start (HostedGame::waiting_room)
    bool may_return = false;         // and a seat that was ended since stands there still: its secret counts again then
    friend bool operator==(const NetRoom&, const NetRoom&) = default;
};

}  // namespace openmoo2::app
