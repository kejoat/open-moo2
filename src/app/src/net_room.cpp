// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The waiting room at the host (net_room.hpp). Looking at it never changes a seat or pumps a line.
#include <algorithm>
#include <utility>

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
            return {.remove = Block::free, .new_code = Block::free, .mine = Block::none, .play_for = Block::none};
        case Who::here:
            return {.remove = Block::none, .new_code = Block::here, .mine = Block::here, .play_for = Block::here};
        case Who::gone:
            return {.remove = Block::none, .new_code = Block::none, .mine = Block::gone, .play_for = Block::none};
        case Who::mine:
            return blocked(Block::mine);
        case Who::joining:
            return blocked(Block::joining);
        case Who::stand_in:
        case Who::back:
            return blocked(Block::stand_in);
    }
    return blocked(Block::no_game);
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
    out.computers = players.computers;
    out.begin = running ? Block::turn_running : Block::none;
    for (auto& person : players.people) {
        NetRoom::Seat row{.person = std::move(person)};
        const auto it = seats_.find(row.person.empire);
        if (it != seats_.end()) {
            const Seat& seat = it->second;
            const bool here = line_of(it->first) != nullptr;
            if (seat.stand_in) {
                row.who = here ? Who::back : Who::stand_in;
            } else if (seat.taken) {
                row.who = here ? Who::here : Who::gone;
            } else if (here) {
                row.who = Who::joining;
                if (out.begin == Block::none) {
                    out.begin = Block::joining;
                }
            } else {
                row.who = Who::free;
                if (!running) {
                    out.begin = Block::free;
                }
            }
            row.gone_since = seat.gone_since;
            row.ended = seat.taken ? seat.ended : net::Ended::no;
            row.other_data = here && seat.other_data;
        }
        row.buttons = buttons(row.who, running);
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
