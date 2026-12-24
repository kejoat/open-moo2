// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the council screen and the outcome of a vote, computed on a copy of the state.
#include "openmoo2/sim/council_view.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {
namespace {

constexpr int pLeaderName = 0x01, pRaceName = 0x15, pRaceId = 0x25, pLastVote = 0xE71, kNameBytes = 20,
              kRaceNameBytes = 16;

// Name fields of the player record.
std::string text_of(const RecordTable& t, int record, int offset) {
    std::string s;
    for (int i = 0; i < kNameBytes - 1 && (offset != pRaceName || i < kRaceNameBytes - 1); ++i) {
        const int c = t.u8(record, offset + i);
        if (c == 0) {
            break;
        }
        s.push_back(static_cast<char>(c));
    }
    return s;
}

std::string name_of(const RecordTable& t, int record) {
    return text_of(t, record, pLeaderName);
}
std::string race_name_of(const RecordTable& t, int record) {
    return text_of(t, record, pRaceName);
}

}  // namespace

// Candidates, voters with their last vote, the tally and the votes needed.
CouncilView council_view(const CouncilState& s, const CouncilRules& rules) {
    CouncilView v;
    v.candidate = s.cand;
    v.candidate_votes = s.cand_votes;
    for (std::size_t i = 0; i < 2; ++i) {
        v.candidate_race[i] = s.players.u8(s.cand[i], pRaceId);
        v.candidate_leader[i] = name_of(s.players, s.cand[i]);
        v.candidate_race_name[i] = race_name_of(s.players, s.cand[i]);
    }
    for (std::size_t i = 0; i < s.voters.size(); ++i) {
        CouncilVoterView w;
        w.empire = s.voters[i];
        w.place = static_cast<int>(i);
        w.race = s.players.u8(w.empire, pRaceId);
        w.votes = i < s.votes.size() ? s.votes[i] : 0;
        w.leader = name_of(s.players, w.empire);
        w.race_name = race_name_of(s.players, w.empire);
        if (w.empire != s.current) {
            const int last = s.players.u8(w.empire, pLastVote);
            w.vote = last == s.cand[0] ? 1 : last == s.cand[1] ? 2 : 0;
        }
        v.voters.push_back(std::move(w));
    }
    if (v.voters.size() > kCouncilSeats) {
        std::ranges::stable_partition(v.voters, [&](const CouncilVoterView& w) { return w.empire != s.current; });
    }
    v.tally = s.tally;
    v.total = s.total;
    v.needed = (s.total * rules.need_mul + rules.need_add) / rules.need_div;
    v.human = s.current;
    v.human_race = s.players.u8(s.current, pRaceId);
    v.human_leader = name_of(s.players, s.current);
    v.human_race_name = race_name_of(s.players, s.current);
    v.stardate_x10 = s.stardate;
    v.human_is_candidate = s.cand[0] == s.current || s.cand[1] == s.current;
    // The human's weight: population / divisor rounded up, as the vote routine counts it.
    CouncilState copy = s;
    v.human_votes = Council(copy, rules).ceil_votes(s.players.i16(s.current, 0xA6));
    return v;
}

// Runs the player's choice on a copy: the count, the winner and the ceremony.
CouncilOutcome council_outcome(const CouncilState& snapshot, const CouncilRules& rules, int choice) {
    CouncilState copy = snapshot;
    Council council(copy, rules);
    council.human_vote(choice);
    council.count_votes();
    CouncilOutcome out;
    out.tally = copy.tally;
    if (copy.session != council_in_session) {
        out.winner = copy.cand[static_cast<std::size_t>(copy.side)];
        out.human_wins = out.winner == copy.current;
        if (out.human_wins) {
            out.ceremony = council_ceremony(copy.rng, copy.voters.size());
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "council view: choice {}: winner {} (player wins: {})", choice, out.winner,
                       out.human_wins);
    return out;
}

}  // namespace openmoo2::sim
