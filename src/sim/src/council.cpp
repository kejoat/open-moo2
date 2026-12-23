// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/council.hpp"

#include <algorithm>

#include "economy_internal.hpp"

namespace openmoo2::sim {
namespace {

using econ::s16;
using econ::s8;
using econ::td;

// Player record (own names; docs/re/council.md).
constexpr int oElim = 0x24, oControl = 0x28, oPop = 0xA6, oGovernment = 0x1DF, oAntares = 0x1F0, oCouncilWins = 0x1F1,
              oFlag2d = 0x2D, oAttitude = 0x617, oTreaty = 0x627, oTrade = 0x62F, oResearch = 0x637,
              oReputation = 0x6D7, oOpinion = 0x7EE, oWordTable = 0x827, oPickSmall = 0x8B2, oPickCharm = 0x8B3,
              oLastVote = 0xE71, oMaster = 0xE72;

}  // namespace

int Council::alive_count() const {
    int n = 0;
    for (int p = 0; p < s_.num_players; ++p) {
        n += u8(p, oElim) == 0 ? 1 : 0;
    }
    return n;
}

int Council::humans_alive() const {
    int n = 0;
    for (int p = 0; p < s_.num_players; ++p) {
        n += (u8(p, oElim) == 0 && u8(p, oControl) == 100) ? 1 : 0;
    }
    return n;
}

int Council::ceil_votes(int population) const {
    const int pop = s16(population);
    const int q = td(pop, r_.vote_divisor);
    return pop - q * r_.vote_divisor != 0 ? q + 1 : q;
}

int Council::votes_of(int p) const {
    return ceil_votes(s_.players.i16(p, oPop));
}

bool Council::trigger() {
    const int t = turn();
    if (t < r_.first_turn) {
        return false;
    }
    if (!(t >= s16(s_.next_turn) || s_.session == council_none)) {
        return false;
    }
    if (!(alive_count() > r_.min_empires - 1)) {
        return false;
    }
    if (!(s_.marked_stars >= td(s16(s_.star_count), 2))) {
        return false;
    }
    s_.next_turn = s16((s_.stardate - r_.start_stardate + r_.interval) & 0xFFFF);
    return true;
}

int Council::orion_owner_of(const std::array<std::array<int, 2>, 5>& orbits) {
    for (const auto& o : orbits) {
        if (o[0] == -1 || o[0] != 3 || o[1] == -1) {
            continue;
        }
        return o[1] & 0xFF;
    }
    return 0xFF;
}

int Council::leaning_score(int cand, int voter, int other) const {
    auto& pl = s_.players;
    const int tr = u8(voter, oTreaty + cand);
    if (s8(tr) >= 4) {
        return r_.war_score;
    }
    if (tr == 2) {
        return r_.ally_score;
    }
    int s = pl.i8(voter, oAttitude + cand) + pl.i8(voter, oReputation + cand) +
            r_.opinion_weight * pl.i8(voter, oOpinion + cand);
    s -= (pl.i16(voter, oWordTable + 2 * cand) * r_.word_weight) & 0xFFFF;
    if (s8(u8(voter, oTreaty + other)) >= 4) {
        s += r_.war_with_other_bonus;
    }
    if (!r_.no_orion && s8(s_.orion_owner) == cand) {
        s += r_.orion_bonus;
    }
    if (u8(cand, oPickCharm) == 1) {
        s += r_.charm_bonus;
    }
    if (u8(cand, oPickSmall) == 1) {
        s -= r_.pick_malus;
    }
    if (u8(cand, oGovernment) == 3) {
        s += r_.government_bonus;
    }
    if (pl.i8(voter, oLastVote) == cand) {
        s += r_.last_vote_bonus;
    }
    if (u8(voter, oTreaty + cand) == 1) {
        s += r_.pact_bonus;
    }
    if (u8(voter, oTrade + cand) != 0) {
        s += r_.trade_bonus;
    }
    if (u8(voter, oResearch + cand) != 0) {
        s += r_.research_bonus;
    }
    if (u8(cand, oControl) == 100 && s_.difficulty > r_.scale_above_difficulty) {
        s = td(s16(s) * r_.scale_mul, s_.difficulty + r_.scale_mul);
    }
    return s16(s);
}

bool Council::leans(int cand, int voter, int other) {
    const int sc = leaning_score(cand, voter, other);
    return static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(r_.vote_roll))) <= sc;
}

void Council::cast_vote(int vote, int voter) {
    const int a = s_.cand[0];
    const int b = s_.cand[1];
    const auto event = [&](int amount, int subject, int kind) {
        push(CouncilEffectKind::relation_event, {amount, voter, subject, kind});
    };
    if (vote == 0) {
        s_.state = cs_abstain;
        event(r_.abstain_event, b, 0);
        event(r_.abstain_event, a, 0);
        s_.players.w8(voter, oLastVote, 0xFF);
    } else if (vote == 1) {
        s_.state = cs_vote;
        s_.tally[0] = s16(s_.tally[0] + s_.weight);
        s_.side = 0;
        event(r_.like_plus, a, r_.event_for);
        event(r_.dislike_minus, b, r_.event_against);
        s_.players.w8(voter, oLastVote, a);
    } else if (vote == 2) {
        s_.state = vote;
        s_.tally[1] = s16(s_.tally[1] + s_.weight);
        s_.side = 1;
        event(r_.like_plus, b, r_.event_for);
        event(r_.dislike_minus, a, r_.event_against);
        s_.players.w8(voter, oLastVote, b);
    }
}

void Council::setup() {
    const int n = s_.num_players;
    int best = 0;
    for (int p = 0; p < n; ++p) {
        if (u8(p, oElim) == 0) {
            const int w = votes_of(p);
            if (s16(best) < s16(w)) {
                best = w;
                s_.cand[0] = p;
            }
        }
    }
    best = 0;
    for (int p = 0; p < n; ++p) {
        if (u8(p, oElim) == 0 && p != s_.cand[0]) {
            const int w = votes_of(p);
            if (s16(best) < s16(w)) {
                best = w;
                s_.cand[1] = p;
            }
        }
    }
    s_.voters.clear();
    s_.votes.clear();
    for (int p = 0; p < n; ++p) {
        if (u8(p, oElim) == 0 && p != s_.cand[0] && p != s_.cand[1]) {
            s_.voters.push_back(p);
            s_.votes.push_back(s16(votes_of(p)));
        }
    }
    s_.total = 0;
    for (const int w : s_.votes) {
        s_.total = s16(s_.total + w);
    }
    const std::size_t nv = s_.voters.size();
    for (std::size_t round = 0; round < nv; ++round) {
        for (std::size_t i = 0; i + 1 < nv; ++i) {
            if (s_.votes[i] < s_.votes[i + 1]) {
                std::swap(s_.votes[i], s_.votes[i + 1]);
                std::swap(s_.voters[i], s_.voters[i + 1]);
            }
        }
    }
    s_.cand_votes = {s16(ceil_votes(s_.players.i16(s_.cand[0], oPop))),
                     s16(ceil_votes(s_.players.i16(s_.cand[1], oPop)))};
    s_.total = s16(s_.total + s_.cand_votes[0]);
    s_.total = s16(s_.total + s_.cand_votes[1]);
}

void Council::ai_votes() {
    const int a = s_.cand[0];
    const int b = s_.cand[1];
    for (std::size_t i = 0; i < s_.voters.size(); ++i) {
        const int v = s_.voters[i];
        if (v == s_.current || v == a || v == b) {
            continue;
        }
        const bool first = leans(a, v, b);
        const bool second = leans(b, v, a);
        const int vote = first ? (second ? 0 : 1) : (second ? 2 : 0);
        s_.voter = v;
        s_.weight = s_.votes[i];
        cast_vote(vote, v);
    }
    if (a != s_.current) {
        s_.weight = s_.cand_votes[0];
        s_.voter = a;
        cast_vote(s_.cand_votes[0] != 0 ? 1 : 0, a);
    }
    if (b != s_.current) {
        s_.weight = s_.cand_votes[1];
        s_.voter = b;
        cast_vote(s_.cand_votes[1] != 0 ? 2 : 0, b);
    }
}

void Council::human_vote(int choice) {
    const int cur = s_.current;
    s_.weight = ceil_votes(s_.players.i16(cur, oPop));
    s_.voter = cur;
    int vote = 0;
    if (choice == 0) {
        vote = 1;
        s_.chosen = s_.cand[0];
        s_.players.w8(cur, oLastVote, s_.chosen);
    } else if (choice == 1) {
        vote = 2;
        s_.chosen = s_.cand[1];
        s_.players.w8(cur, oLastVote, s_.chosen);
    } else {
        s_.players.w8(cur, oLastVote, 0xFF);
    }
    cast_vote(vote, cur);
    s_.voter = 0xFF;
}

void Council::count_votes() {
    const int need = td(s16(s_.total) * r_.need_mul + r_.need_add, r_.need_div);
    int winner = 0;
    if (s16(s_.tally[0]) >= need) {
        s_.side = 0;
        winner = s_.cand[0];
    } else if (s16(s_.tally[1]) >= need) {
        s_.side = 1;
        winner = s_.cand[1];
    } else {
        s_.state = cs_done;
        return;
    }
    s_.state = cs_done;
    s_.session = winner == s_.current ? council_human_elected : council_other_elected;
    s_.dip_mode = s_.session;
}

bool Council::may_surrender(int a, int to) const {
    return s_.players.i8(to, oMaster) != a && s_.players.i8(a, oMaster) == -1;
}

void Council::surrender(int a, int to) {
    auto& pl = s_.players;
    pl.w8(a, oMaster, to);
    for (int k = s_.num_players - 1; k >= 0; --k) {
        if (a == pl.i8(k, oMaster)) {
            pl.w8(k, oMaster, to);
        }
    }
    if (pl.i8(to, oMaster) != -1) {
        for (int k = s_.num_players - 1; k >= 0; --k) {
            if (to == pl.i8(k, oMaster)) {
                pl.w8(k, oMaster, pl.u8(pl.i8(k, oMaster), oMaster));
            }
        }
    }
}

std::vector<int> council_ceremony(Rng& rng, std::size_t voters) {
    std::array<bool, kCouncilCongratulations> said{};
    std::vector<int> messages(std::min(voters + 1, kCouncilCongratulations));
    for (int& message : messages) {
        std::uint32_t k = 0;
        do {
            k = rng.rnd0(static_cast<std::uint32_t>(kCouncilCongratulations));
        } while (said[k]);
        said[k] = true;
        message = static_cast<int>(k);
    }
    return messages;
}

void Council::answer_result(int answer) {
    if (s_.session == council_in_session) {
        return;
    }
    if (answer == 0) {
        s_.state = cs_done;
        s_.winner = s_.cand[static_cast<std::size_t>(s_.side)];
        if (s_.winner == s_.current) {
            push(CouncilEffectKind::council_win_clips, {s_.winner});
        }
        s_.players.w8(s_.winner, oCouncilWins, 1);
        return;
    }
    if (answer != 1) {
        return;
    }
    s_.state = cs_refused;
    if (s_.session == council_human_elected) {
        s_.chosen = s_.cand[0] == s_.current ? s_.cand[1] : s_.cand[0];
    } else {
        s_.chosen = s_.cand[static_cast<std::size_t>(s_.side)];
    }
    s_.state = cs_done;
    for (int p = 0; p < s_.num_players; ++p) {
        if (p != s_.chosen && p != s_.current && u8(p, oElim) == 0) {
            if (may_surrender(p, s_.chosen)) {
                surrender(p, s_.chosen);
            }
        }
    }
    absorb_vassals();
    for (const auto kind :
         {CouncilEffectKind::end_trade, CouncilEffectKind::end_research, CouncilEffectKind::end_tribute,
          CouncilEffectKind::break_treaty, CouncilEffectKind::declare_war}) {
        push(kind, {s_.chosen, s_.current});
    }
}

void Council::absorb_vassals() {
    const int stars = std::min(s16(s_.star_count), static_cast<int>(s_.star_marks.size()));
    for (int k = stars - 1; k >= 0; --k) {
        for (int p = s_.num_players - 1; p >= 0; --p) {
            const int v = s8(s_.star_marks[static_cast<std::size_t>(k)][static_cast<std::size_t>(p)]);
            if (v != -1) {
                push(CouncilEffectKind::star_handover, {k, p, v});
                s_.star_marks[static_cast<std::size_t>(k)][static_cast<std::size_t>(p)] = 0xFF;
            }
        }
    }
    for (int p = s_.num_players - 1; p >= 0; --p) {
        const int m = s_.players.i8(p, oMaster);
        if (m != -1) {
            push(CouncilEffectKind::absorb, {p, m});
            s_.players.w8(p, oMaster, 0xFF);
        }
    }
}

void Council::init_council() {
    s_.session = council_none;
    s_.winner = -1;
    s_.next_turn = r_.first_turn;
    s_.dip_mode = council_none;
    for (int p = 0; p < s_.num_players; ++p) {
        s_.players.w8(p, oLastVote, 0xFF);
    }
}

int Council::last_winner() const {
    if (s_.winner != -1) {
        return s_.winner;
    }
    int w = -1;
    for (int p = 0; p < s_.num_players; ++p) {
        if (u8(p, oAntares) != 0 || u8(p, oElim) == 0) {
            w = p;
        }
    }
    return w;
}

bool Council::end_check() {
    bool over = false;
    if (s_.mode != 2 && s_.mode != 3 && s_.suppress_end == 0) {
        if (humans_alive() < 1) {
            push(CouncilEffectKind::loser_clip, {});
            push(CouncilEffectKind::score, {s_.current});
            over = true;
        } else if (alive_count() <= 1) {
            const int w = last_winner();
            push(CouncilEffectKind::win_clip, {});
            push(CouncilEffectKind::score, {w});
            over = true;
        } else if (s_.winner == -1) {
            for (int p = s_.num_players - 1; p >= 0; --p) {
                if (u8(p, oAntares) != 0) {
                    push(CouncilEffectKind::antares_clips, {});
                    push(CouncilEffectKind::score, {p});
                    over = true;
                }
            }
        } else if (s_.winner != s_.current) {
            push(CouncilEffectKind::loser_clip, {});
            push(CouncilEffectKind::score, {s_.current});
            over = true;
        } else {
            push(CouncilEffectKind::score, {s_.current});
            over = true;
        }
    }
    for (int p = 0; p < s_.num_players; ++p) {
        s_.players.w8(p, oFlag2d, 0);
    }
    return over;
}

void Council::open() {
    setup();
    s_.session = council_in_session;
    s_.dip_mode = s_.session;
    s_.state = cs_open;
    s_.tally = {0, 0};
    ai_votes();
}

void Council::hold_council(int human_choice, int answer) {
    open();
    human_vote(human_choice);
    count_votes();
    answer_result(answer);
}

}  // namespace openmoo2::sim
