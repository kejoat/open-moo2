# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Galactic council and end of the game of Master of Orion II 1.31 as a Python model (issue #115).

Own names throughout. State = the diplomacy table (`diplomacy.Dip`: up to eight 0xEA9-byte player records) plus the
council globals (`Council`). Every function mirrors one routine of the original and is verified against it with the
routine oracle (original/tools/oracle/check_council.py: whole player table, globals and random state compared, plus a
negative control). Rules and offsets: docs/re/council.md. Routines that only draw screens, play clips or hand a
vassal's belongings over are reported through `Dip.effects` (tuples whose first item names the effect).

The model has no game data. All rule values are numbers read from the code (own words in docs/re/council.md).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable

import diplomacy as D
from diplomacy import Dip, s8, s16, s32, cdiv

# --- player record offsets of the council (own names) -----------------------------------------------------------------
O_POP = D.O_POP            # s16 total population
O_VOTE = 0xE71             # u8: empire this one voted for last time (0xFF none)
O_MASTER = 0xE72           # u8: empire this one surrendered to (0xFF none)
O_ORION = 0x1EF            # u8: captured the Orion planet
O_ANTARES = 0x1F0          # u8: defeated the race 13 home world
O_COUNCIL_WINS = 0x1F1     # u8: won by council vote
O_FLAG2D = 0x2D            # u8 cleared for every empire at the end of the turn-end check

# --- council state values (global 0x1920E2) --------------------------------------------------------------------------
NO_COUNCIL, IN_SESSION, HUMAN_ELECTED, OTHER_ELECTED = 0, 1, 2, 3

# --- own state names of the council screen (global 0x1920DE) ---------------------------------------------------------
ST_OPEN, ST_SPEECH, ST_VOTE, ST_ABSTAIN, ST_RESULT, ST_NONE, ST_REFUSED, ST_DONE = 0, 1, 2, 3, 4, 5, 6, 99

# --- rule values (numbers read from the code) -------------------------------------------------------------------------
FIRST_COUNCIL_TURN = 25          # turns before the first meeting (the test is "turn > 24")
COUNCIL_INTERVAL = 25            # turns to the next meeting
MIN_EMPIRES = 3                  # alive empires needed (test "> 2")
VOTE_ROLL = 200                  # draw 1..200 against the score
WAR_SCORE = -1                   # score against a candidate the voter is at war with (never wins the draw)
ALLY_SCORE = 200                 # score for an ally (always wins the draw)
LIKE_PLUS, DISLIKE_MINUS = 24, -12   # attitude events of a vote: for the chosen candidate, against the other
ABSTAIN_EVENT = -6               # attitude event of an abstention, against each candidate
EV_VOTE_FOR, EV_VOTE_AGAINST = 0x10, 9   # event kinds


def u8(v: int) -> int:
    return v & 0xFF


def ceil10(pop: int) -> int:
    """Votes of a population: pop / 10 rounded up (C division on the signed 16-bit population)."""
    pop = s16(pop)
    q = cdiv(pop, 10)
    return q + 1 if pop - q * 10 != 0 else q


@dataclass
class Council:
    """The council globals (0x1920xx) and what the models of the galaxy tables supply."""
    session: int = NO_COUNCIL        # 0x1920E2 u16
    winner: int = -1                 # 0x1920E0 s16, -1 none (set when a result is accepted)
    next_turn: int = 25              # 0x1920E4 s16 (turn number of the next meeting)
    cand: list = field(default_factory=lambda: [0, 0])      # 0x1920D8 / D9: the two candidates
    side: int = 0                    # 0x1920DD: which candidate leads / won
    state: int = 0                   # 0x1920DE: screen state
    chosen: int = 0                  # 0x1920DC: the candidate the player sides with after a refusal
    voter: int = 0xFF                # 0x1920DA: the voter being processed
    weight: int = 0                  # 0x1920D4: its votes
    total: int = 0                   # 0x1920D6: all votes
    tally: list = field(default_factory=lambda: [0, 0])     # 0x1920C8 / CA
    cand_votes: list = field(default_factory=lambda: [0, 0])    # 0x1920B4 / B6 candidates' own votes
    voters: list = field(default_factory=list)              # 0x192030 ids (sorted by votes)
    votes: list = field(default_factory=list)               # 0x192020 votes of those
    current: int = 0                 # 0x19199C current empire (the human whose turn it is)
    difficulty: int = 0              # 0x191CB0
    mode: int = 0                    # 0x191F3A game mode byte (0 single player, 1, 2/3 multiplayer)
    suppress_end: int = 0            # 0x1A4E74 end-of-game suppression byte
    star_count: int = 0              # 0x19199A
    marked_stars: int = 0            # stars whose owner mark (+0x14) is not 0xFF
    orion_owner: int = 0xFF          # owner of the first colonised normal planet of star 0 (0xFF none)
    stardate: int = 35000            # 0x18AFD8 (dword)
    star_marks: list = field(default_factory=list)          # per star 8 bytes (star record +0x67 + empire): hand-over marks

    @property
    def turn(self) -> int:
        return s32(self.stardate - 35000)


# --- small helpers ---------------------------------------------------------------------------------------------------
def alive(d: Dip) -> list:
    return [p for p in range(d.n) if d.u8(p, D.O_ELIM) == 0]


def alive_count(d: Dip) -> int:
    """0xE502A: empires not eliminated."""
    return len(alive(d))


def humans_alive(d: Dip) -> int:
    """0xE505E: empires not eliminated with player type 100."""
    return sum(1 for p in range(d.n) if d.u8(p, D.O_ELIM) == 0 and d.u8(p, D.O_CTL) == 100)


def votes_of(d: Dip, p: int) -> int:
    """0x15B90: the votes of empire p."""
    return ceil10(d.i16(p, O_POP))


# --- 0x168AF: does a council meet this turn ---------------------------------------------------------------------------
def trigger(d: Dip, c: Council) -> bool:
    """End-of-turn check (single-player mode only, see turn_end_check). True = a council convenes (0x15239 follows)
    and `next_turn` moves 25 turns ahead."""
    t = c.turn
    cnt = alive_count(d)
    if not (t >= FIRST_COUNCIL_TURN):
        return False
    if not (t >= s16(c.next_turn) or c.session == NO_COUNCIL):
        return False
    if not cnt > MIN_EMPIRES - 1:
        return False
    if not c.marked_stars >= cdiv(s16(c.star_count), 2):
        return False
    c.next_turn = s16((c.stardate - 0x889F) & 0xFFFF)
    return True


# --- 0x78398: owner of the Orion planet (star 0) ----------------------------------------------------------------------
def orion_owner_of(planet_orbits: list) -> int:
    """planet_orbits: for star 0 the five orbit slots as (planet_kind, colony_owner or -1) with kind -1 for empty.
    First slot with a normal planet (kind 3) that has a colony gives that colony's owner; else 0xFF."""
    for kind, owner in planet_orbits[:5]:
        if kind == -1:
            continue
        if kind != 3:
            continue
        if owner == -1:
            continue
        return owner & 0xFF
    return 0xFF


# --- 0x16021: does voter v back candidate cand (other = the second candidate) ----------------------------------------
def leaning_score(d: Dip, c: Council, cand: int, voter: int, other: int) -> int:
    """The score the draw is compared with (before the draw). Signed 16-bit like the original's DX."""
    tr = d.u8(voter, D.O_TREATY, cand)
    if s8(tr) >= 4:
        return WAR_SCORE
    if tr == 2:
        return ALLY_SCORE
    s = d.i8(voter, D.O_ATT, cand) + d.i8(voter, D.O_REP, cand) + 2 * d.i8(voter, D.O_V7EE, cand)
    s -= (d.i16(voter, 0x827, cand) * 20) & 0xFFFF
    if s8(d.u8(voter, D.O_TREATY, other)) >= 4:
        s += 100
    if (c.orion_owner if c.orion_owner < 0x80 else c.orion_owner - 0x100) == cand:
        s += 40
    if d.u8(cand, D.O_PICK_CHARM) == 1:
        s += 40
    if d.u8(cand, D.O_PICK_B2) == 1:
        s -= 100
    if d.u8(cand, D.O_GOV) == 3:
        s += 30
    if d.i8(voter, O_VOTE) == cand:
        s += 50
    if d.u8(voter, D.O_TREATY, cand) == 1:
        s += 50
    if d.u8(voter, D.O_TRADE, cand) != 0:
        s += 25
    if d.u8(voter, D.O_RESEARCH, cand) != 0:
        s += 25
    if d.u8(cand, D.O_CTL) == 100 and c.difficulty > 2:
        s = cdiv(s16(s) * 6, c.difficulty + 6)
    return s16(s)


def leans(d: Dip, c: Council, cand: int, voter: int, other: int) -> bool:
    """Draws whether the voter follows its leaning towards the candidate."""
    sc = leaning_score(d, c, cand, voter, other)
    return d.rnd(VOTE_ROLL) <= sc


# --- 0x161E4: one vote is cast ---------------------------------------------------------------------------------------
def cast_vote(d: Dip, c: Council, vote: int, voter: int) -> None:
    """vote 0 = abstain, 1 = first candidate, 2 = second. Uses c.weight for the votes of the voter."""
    a, b = c.cand
    if vote == 0:
        c.state = ST_ABSTAIN
        D.relation_event(d, ABSTAIN_EVENT, voter, b, 0)
        D.relation_event(d, ABSTAIN_EVENT, voter, a, 0)
        d.set8(voter, O_VOTE, 0, 0xFF)
    elif vote == 1:
        c.state = ST_VOTE
        c.tally[0] = s16(c.tally[0] + c.weight)
        c.side = 0
        D.relation_event(d, LIKE_PLUS, voter, a, EV_VOTE_FOR)
        D.relation_event(d, DISLIKE_MINUS, voter, b, EV_VOTE_AGAINST)
        d.set8(voter, O_VOTE, 0, a)
    elif vote == 2:
        c.state = vote
        c.tally[1] = s16(c.tally[1] + c.weight)
        c.side = 1
        D.relation_event(d, LIKE_PLUS, voter, b, EV_VOTE_FOR)
        D.relation_event(d, DISLIKE_MINUS, voter, a, EV_VOTE_AGAINST)
        d.set8(voter, O_VOTE, 0, b)


# --- 0x156D4 (logic part): candidates, voters, votes ----------------------------------------------------------------
def setup(d: Dip, c: Council) -> None:
    n = d.n
    best = 0
    for p in range(n):
        if d.u8(p, D.O_ELIM) == 0:
            w = votes_of(d, p)
            if s16(best) < s16(w):
                best = w
                c.cand[0] = p
    best = 0
    for p in range(n):
        if d.u8(p, D.O_ELIM) == 0 and p != c.cand[0]:
            w = votes_of(d, p)
            if s16(best) < s16(w):
                best = w
                c.cand[1] = p
    c.voters = [p for p in range(n) if d.u8(p, D.O_ELIM) == 0 and p != c.cand[0] and p != c.cand[1]]
    c.votes = [s16(votes_of(d, p)) for p in c.voters]
    c.total = 0
    for w in c.votes:
        c.total = s16(c.total + w)
    # bubble sort, descending by votes, stable
    nv = len(c.voters)
    for _ in range(nv):
        for i in range(nv - 1):
            if c.votes[i] < c.votes[i + 1]:
                c.votes[i], c.votes[i + 1] = c.votes[i + 1], c.votes[i]
                c.voters[i], c.voters[i + 1] = c.voters[i + 1], c.voters[i]
    c.cand_votes = [s16(ceil10(d.i16(c.cand[0], O_POP))), s16(ceil10(d.i16(c.cand[1], O_POP)))]
    c.total = s16(c.total + c.cand_votes[0])
    c.total = s16(c.total + c.cand_votes[1])


# --- 0x15EBC: the AI empires vote (the human's vote 0x1633C follows) ------------------------------------------------
def ai_votes(d: Dip, c: Council) -> None:
    a, b = c.cand
    for i in range(len(c.voters)):
        v = c.voters[i]
        if v == c.current or v == a or v == b:
            continue
        first = leans(d, c, a, v, b)
        second = leans(d, c, b, v, a)
        if first:
            vote = 0 if second else 1
        else:
            vote = 2 if second else 0
        c.voter = v
        c.weight = c.votes[i]
        cast_vote(d, c, vote, v)
    if a != c.current:
        c.weight = c.cand_votes[0]
        c.voter = a
        cast_vote(d, c, 1 if c.cand_votes[0] != 0 else 0, a)
    if b != c.current:
        c.weight = c.cand_votes[1]
        c.voter = b
        cast_vote(d, c, 2 if c.cand_votes[1] != 0 else 0, b)


# --- 0x1633C: the human's vote ---------------------------------------------------------------------------------------
def human_vote(d: Dip, c: Council, choice: int) -> None:
    """choice = the button of the vote dialog: 0 first candidate, 1 second, 2 abstain."""
    cur = c.current
    c.weight = ceil10(d.i16(cur, O_POP))
    c.voter = cur
    if choice == 0:
        vote = 1
        c.chosen = c.cand[0]
        d.set8(cur, O_VOTE, 0, c.chosen)
    elif choice == 1:
        vote = 2
        c.chosen = c.cand[1]
        d.set8(cur, O_VOTE, 0, c.chosen)
    else:
        vote = 0
        d.set8(cur, O_VOTE, 0, 0xFF)
    cast_vote(d, c, vote, cur)
    c.voter = 0xFF


# --- 0x15DF8: the result -----------------------------------------------------------------------------------------------
def count_votes(d: Dip, c: Council) -> None:
    need = cdiv(s16(c.total) * 2 + 2, 3)
    if s16(c.tally[0]) >= need:
        c.side = 0
        winner = c.cand[0]
    elif s16(c.tally[1]) >= need:
        c.side = 1
        winner = c.cand[1]
    else:
        c.state = ST_DONE
        return
    c.state = ST_DONE
    c.session = HUMAN_ELECTED if winner == c.current else OTHER_ELECTED
    d.mode = c.session


# --- 0xE4CD2 / 0xE4D06: surrender chain ---------------------------------------------------------------------------------
def may_surrender(d: Dip, a: int, to: int) -> bool:
    if d.i8(to, O_MASTER) != a and d.i8(a, O_MASTER) == -1:
        return True
    return False


def surrender(d: Dip, a: int, to: int) -> None:
    """a surrenders to `to`: everybody who surrendered to a now serves `to`'s master chain."""
    d.set8(a, O_MASTER, 0, to)
    for k in range(d.n - 1, -1, -1):
        if a == d.i8(k, O_MASTER):
            d.set8(k, O_MASTER, 0, to)
    if d.i8(to, O_MASTER) != -1:
        for k in range(d.n - 1, -1, -1):
            if to == d.i8(k, O_MASTER):
                d.set8(k, O_MASTER, 0, d.u8(d.i8(k, O_MASTER), O_MASTER))


# --- 0x1660B: the human answers the result ----------------------------------------------------------------------------
def answer_result(d: Dip, c: Council, answer: int) -> None:
    """Only when a candidate won (session 2 or 3). answer = the button of the dialog: 0 accepts, the council's choice
    stands and the game ends (winner recorded, council win flag, clips for the winner); 1 refuses: every other AI empire
    surrenders to the chosen candidate, the chosen candidate cancels every agreement with the human and declares war;
    anything else (closing the dialog) changes nothing."""
    if c.session == IN_SESSION:
        return
    if answer == 0:
        c.state = ST_DONE
        c.winner = c.cand[c.side]
        if c.winner == c.current:
            d.effects.append(("council_win_clips", c.winner))
        d.set8(c.winner, O_COUNCIL_WINS, 0, 1)
        return
    if answer != 1:
        return
    c.state = ST_REFUSED
    if c.session == HUMAN_ELECTED:
        c.chosen = c.cand[1] if c.cand[0] == c.current else c.cand[0]
    else:
        c.chosen = c.cand[c.side]
    c.state = ST_DONE
    for p in range(d.n):
        if p != c.chosen and p != c.current and d.u8(p, D.O_ELIM) == 0:
            if may_surrender(d, p, c.chosen):
                surrender(d, p, c.chosen)
    absorb_vassals(d, c)
    for fn in (D.end_trade, D.end_research, D.end_tribute, D.break_treaty, D.declare_war):
        fn(d, c.chosen, c.current)


# --- 0xE4DC9: the turn step that merges surrendered empires -------------------------------------------------------------
def absorb_vassals(d: Dip, c: Council) -> None:
    """For every star and empire with a hand-over mark the star handover runs (recorded, clears the mark), then for every
    empire that surrendered (master byte set) the absorption runs (recorded, clears the byte): ships, tech, colonies,
    spies and the treasury pass to the master and the empire counts as eliminated. Both bodies are galaxy code: effects
    only."""
    for k in range(min(s16(c.star_count), len(c.star_marks)) - 1, -1, -1):
        for p in range(d.n - 1, -1, -1):
            v = s8(c.star_marks[k][p])
            if v != -1:
                d.effects.append(("star_handover", k, p, v))
                c.star_marks[k][p] = 0xFF
    for p in range(d.n - 1, -1, -1):
        m = d.i8(p, O_MASTER)
        if m != -1:
            d.effects.append(("absorb", p, m))
            d.set8(p, O_MASTER, 0, 0xFF)


# --- 0x4D78E (part): new-game values ---------------------------------------------------------------------------------
def init_council(d: Dip, c: Council) -> None:
    c.session, c.winner, c.next_turn = NO_COUNCIL, -1, 0x19
    d.mode = NO_COUNCIL
    for p in range(d.n):
        d.set8(p, O_VOTE, 0, 0xFF)


# --- 0x139E8: who counts as the winner when at most one empire is left ----------------------------------------------
def last_winner(d: Dip, c: Council) -> int:
    if c.winner != -1:
        return c.winner
    w = -1
    for p in range(d.n):
        if d.u8(p, O_ANTARES) != 0 or d.u8(p, D.O_ELIM) == 0:
            w = p
    return w


# --- 0x13870 (end part): the end-of-game checks of a turn ---------------------------------------------------------------
def end_check(d: Dip, c: Council) -> int:
    """After the turn is processed. Returns 1 when the game is over (score screen follows, global 0x191A08 = 10).
    Effects: ("loser_clip",), ("win_clip",), ("antares_clips",) and ("score", p) in the order the original does them."""
    over = 0
    if c.mode not in (2, 3) and c.suppress_end == 0:
        if humans_alive(d) < 1:
            d.effects.append(("loser_clip",))
            d.effects.append(("score", c.current))
            over = 1
        elif alive_count(d) <= 1:
            w = last_winner(d, c)
            d.effects.append(("win_clip",))
            d.effects.append(("score", w))
            over = 1
        elif c.winner == -1:
            for p in range(d.n - 1, -1, -1):
                if d.u8(p, O_ANTARES) != 0:
                    d.effects.append(("antares_clips",))
                    d.effects.append(("score", p))
                    over = 1
        elif c.winner != c.current:
            d.effects.append(("loser_clip",))
            d.effects.append(("score", c.current))
            over = 1
        else:
            d.effects.append(("score", c.current))
            over = 1
    for p in range(d.n):
        d.set8(p, O_FLAG2D, 0, 0)
    return over


# --- the whole meeting (0x15239 loop) -------------------------------------------------------------------------------------
def hold_council(d: Dip, c: Council, human_choice: int = 2, answer: int = 0) -> None:
    """One meeting: set-up, session flag, votes of the AI empires, the human's vote, the result and the human's
    answer. (The screen texts and the waiting for clicks are not modelled.)"""
    setup(d, c)
    c.session = IN_SESSION
    d.mode = c.session
    c.state = ST_OPEN
    c.tally = [0, 0]
    ai_votes(d, c)
    human_vote(d, c, human_choice)
    count_votes(d, c)
    answer_result(d, c, answer)
