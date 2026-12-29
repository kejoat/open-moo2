// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the council screens show (docs/re/council.md sections 2 and 3, docs/re/council-screens.md, issue #207): the two
// candidates, every voter with the vote the AI cast, the tallies, the human's own weight, and the result for each
// choice the human can make. Built from a snapshot of the council state taken after the AI votes (TurnHooks::
// council_vote); texts are the player's own (leader names from the player records).
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/council.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kCouncilSeats = 6;  // of the chamber, beside the two candidates

// One voter on the council screen.
struct CouncilVoterView {
    int empire = 0;
    int race = 0;   // race number (the picture of its seat)
    int votes = 0;  // the weight of its vote
    int vote = -1;  // 0 abstained, 1 first candidate, 2 second candidate, -1 not cast yet (the human)
    std::string leader{};
    std::string race_name{};  // as the empire's record has it: the messages print this, also for a custom race
    int place = 0;            // from 0 in the original's order, most votes first (see CouncilView::voters)
    friend bool operator==(const CouncilVoterView&, const CouncilVoterView&) = default;
};

// Everything the council screen shows.
struct CouncilView {
    std::array<int, 2> candidate{};
    std::array<int, 2> candidate_race{};
    std::array<int, 2> candidate_votes{};  // the candidates' own weights
    std::array<std::string, 2> candidate_leader{};
    std::array<std::string, 2> candidate_race_name{};
    // In the original's order: most votes first, the human among them when he is no candidate. More voters than the
    // chamber has seats (only in a game for more than 8 empires) take them in turns: then the human, who votes after
    // all others, comes last and sits there in the last round.
    std::vector<CouncilVoterView> voters{};
    std::array<int, 2> tally{};  // the votes counted so far (the AI empires and the candidates)
    int total = 0;               // all votes of the meeting
    int needed = 0;              // votes a candidate needs: (total * 2 + 2) / 3
    int human = 0;               // the empire of the human
    int human_votes = 0;         // his weight
    int human_race = 0;          // his race number
    std::string human_leader{};  // his leader's name
    std::string human_race_name{};
    std::int64_t stardate_x10 = 0;  // stardate x 10 of the meeting (the year in the ruling's message)
    bool human_is_candidate = false;
    friend bool operator==(const CouncilView&, const CouncilView&) = default;
};

// Builds the screen data from a state; changes nothing.
[[nodiscard]] CouncilView council_view(const CouncilState& snapshot, const CouncilRules& rules);

// What the count gives for the human's choice (0 first candidate, 1 second, 2 abstain): the winner's empire or -1 for
// no result, and the tallies. Works on a copy; the snapshot stays as it is.
struct CouncilOutcome {
    int winner = -1;
    std::array<int, 2> tally{};
    bool human_wins = false;
    std::vector<int> ceremony{};  // when he does: the message of every figure if he accepts (council_ceremony)
};
[[nodiscard]] CouncilOutcome council_outcome(const CouncilState& snapshot, const CouncilRules& rules, int choice);

}  // namespace openmoo2::sim
