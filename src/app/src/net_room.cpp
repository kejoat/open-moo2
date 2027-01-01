// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The waiting room at the host (net_room.hpp). Looking at it never changes a seat or pumps a line.
#include <algorithm>
#include <utility>

#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/app/net_play.hpp"

namespace openmoo2::app {
namespace {

using Who = NetRoom::Who;
using Block = NetRoom::Block;

NetRoom::Buttons buttons(Who who, bool running) {
    const auto blocked = [](Block why) { return NetRoom::Buttons{why, why, why, why}; };
    if (running) {
        return blocked(Block::turn_running);
    }
    switch (who) {
        case Who::free:
            return {.remove = Block::free, .new_code = Block::none, .mine = Block::none, .play_for = Block::none};
        case Who::here:
            return {.remove = Block::none, .new_code = Block::here, .mine = Block::here, .play_for = Block::here};
        case Who::gone:
            return {.remove = Block::none, .new_code = Block::none, .mine = Block::gone, .play_for = Block::none};
        case Who::mine:
            return blocked(Block::mine);
        // REMOVE in every state in which somebody has the seat, or holds it on the way to it; NEW CODE in every one in
        // which nobody sits there.
        case Who::joining:
            return {.remove = Block::none, .new_code = Block::none, .mine = Block::joining, .play_for = Block::joining};
        case Who::stand_in:
        case Who::back:
            return {.remove = Block::none,
                    .new_code = who == Who::back ? Block::here : Block::none,
                    .mine = Block::stand_in,
                    .play_for = Block::stand_in};
    }
    return blocked(Block::no_game);
}

// The same while the people gather for a game that is not made yet: any seat can become a computer player's, but for
// the first one and as long as two people stay.
NetRoom::Buttons buttons_to_be(Who who, const GameToBe& game, sim::PlayerId seat) {
    const Block place = game.can_remove(seat) ? Block::none : seat == 0 ? Block::mine : Block::two_people;
    switch (who) {
        case Who::free:
            return {.remove = place, .new_code = Block::none, .mine = Block::none, .play_for = Block::no_game};
        case Who::mine:
            return {.remove = place,
                    .new_code = seat == 0 ? Block::mine : Block::none,
                    .play_for = Block::no_game,
                    .choose = Block::none};
        case Who::here:
        case Who::gone:
            return {.remove = Block::none,
                    .new_code = who == Who::gone ? Block::none : Block::here,
                    .mine = who == Who::gone ? Block::gone : Block::here,
                    .play_for = Block::no_game};
        default:
            return {.remove = Block::none, .new_code = Block::none, .mine = Block::joining, .play_for = Block::no_game};
    }
}

}  // namespace

NetRoom NetHost::waiting_room() const {
    NetRoom out;
    if (closed_) {
        return out;
    }
    auto players = running_ ? before_turn_ : table_.roster();
    if (players.people.empty()) {
        return out;
    }
    const bool running = running_ || open_ != nullptr;
    const GameToBe* const next = table_.next_game().get();
    out.to_be = next != nullptr;
    out.can_add = next != nullptr && next->can_add();
    out.computers = players.computers;
    out.random = players.random;
    out.begin = running ? Block::turn_running : next && !next->all_chosen() ? Block::choice : Block::none;
    for (auto& person : players.people) {
        NetRoom::Seat row{.person = std::move(person)};
        const auto it = seats_.find(row.person.empire);
        if (it != seats_.end()) {
            const Seat& seat = it->second;
            const bool here = line_of(it->first) != nullptr;
            const bool his = has_person(seat);
            if (const auto offer = words_.offer_of(seat.door); !his) {
                row.code = words_.word(seat.door);
                row.closed = offer == net::WordHost::Offer::closed;
                row.wrong_codes = words_.wrong_tries(seat.door);
            }
            if (seat.stand_in) {
                row.who = here ? Who::back : Who::stand_in;
            } else if (his) {
                row.who = here && seat.confirmed           ? Who::here
                          : comes(seat) && !seat.confirmed ? Who::joining
                                                           : Who::gone;
                // Whoever has the seat and never sat there, such as with another version: the game waits for them.
                if (!seat.confirmed && (out.begin == Block::none || out.begin == Block::choice)) {
                    out.begin = Block::joining;
                }
            } else {
                row.who = Who::free;
                if (!running) {
                    out.begin = Block::free;
                }
            }
            row.gone_since = seat.gone_since;
            row.ended = his ? seat.ended : net::Ended::no;
            row.other_data = here && seat.other_data;
        }
        row.buttons = next != nullptr ? buttons_to_be(row.who, *next, row.person.empire) : buttons(row.who, running);
        out.seats.push_back(std::move(row));
    }

    for (auto it = refused_.rbegin(); it != refused_.rend() && out.refused.size() < NetRoom::kMostRefusals; ++it) {
        NetRoom::Refusal refusal{.why = it->why, .at = it->at};
        for (const ListDifference& difference : it->differences) {
            auto& kinds = refusal.differences;
            if (difference.refuses() &&
                std::ranges::find(kinds, difference.what, &ListDifference::what) == kinds.end()) {
                kinds.push_back(difference);
            }
        }
        out.refused.push_back(std::move(refusal));
    }
    return out;
}

}  // namespace openmoo2::app
