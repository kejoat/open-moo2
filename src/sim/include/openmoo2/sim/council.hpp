// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Galactic council and the end-of-game check of 1.31 (docs/re/council.md, issue #129): when a meeting convenes, the
// set-up, the AI empires' votes, the human's vote, the result, the answer, surrender and absorption, and the end check
// of a turn. Pure integer code in the original's arithmetic and order (`/` is C division), no I/O and no clock (ADR
// 0005). The state is the player table in the original's layout (record_table.hpp) plus the council globals, compared
// with the model (original/tools/council.py) value for value. The diplomacy routines the council calls (attitude
// events, ending agreements, declaring war) belong to the diplomacy port: here they are recorded as effects, and the
// routines that only draw screens or play clips are effects too.
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "openmoo2/sim/council_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// What a council meeting asks other parts of the game to do.
enum class CouncilEffectKind : std::uint8_t {
    relation_event,  // amount, other empire, subject empire, kind
    end_trade,       // a, b
    end_research,    // a, b
    end_tribute,     // a, b
    break_treaty,    // a, b
    declare_war,     // a, b
    council_win_clips,
    star_handover,  // star, empire, new owner
    absorb,         // empire, master
    loser_clip,
    win_clip,
    antares_clips,
    score,  // empire
};
// One effect with its arguments.
struct CouncilEffect {
    CouncilEffectKind kind{};
    std::vector<std::int32_t> v{};
    friend bool operator==(const CouncilEffect&, const CouncilEffect&) = default;
};

// Council session values (global "session"): 0 none yet, 1 in session, 2 the human was elected, 3 somebody else.
enum CouncilSession : int {
    council_none = 0,
    council_in_session = 1,
    council_human_elected = 2,
    council_other_elected = 3
};
// Screen state values the model keeps so it can be compared.
enum CouncilScreen : int {
    cs_open = 0,
    cs_speech = 1,
    cs_vote = 2,
    cs_abstain = 3,
    cs_result = 4,
    cs_none = 5,
    cs_refused = 6,
    cs_done = 99
};

// The globals and the player table of a council meeting.
struct CouncilState {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    int num_players = 0;
    Rng rng{};
    int dip_mode = 0;  // the diplomacy mode global shared with the session value
    int session = council_none;
    int winner = -1;
    int next_turn = 25;
    std::array<int, 2> cand{};
    int side = 0;
    int state = 0;
    int chosen = 0;
    int voter = 0xFF;
    int weight = 0;
    int total = 0;
    std::array<int, 2> tally{};
    std::array<int, 2> cand_votes{};
    std::vector<int> voters{};
    std::vector<int> votes{};
    int current = 0;  // the human whose turn it is
    int difficulty = 0;
    int mode = 0;  // game mode byte: 0 single player, 1, 2 / 3 multiplayer
    int suppress_end = 0;
    int star_count = 0;
    int galaxy_size = 0;  // 0 small .. 3 huge
    int marked_stars = 0;
    int orion_owner = 0xFF;
    std::int64_t stardate = 35000;
    std::vector<PerEmpire<std::uint8_t>> star_marks{};  // per star: hand-over marks by empire
    std::vector<CouncilEffect> effects{};
};

// The stars of the original's galaxies, small to huge. Not from the rule tables: a mod with more stars in a galaxy is
// one of those the rule below is for (a test compares them with the original's table).
inline constexpr std::array<int, 4> kUsualStars{20, 36, 54, 71};
// How many stars with a colony that the human knows of a meeting needs: half of all (0x168AF), or with
// opt.council.as_early_as_usual half of those the original's galaxy of this size has, when there are more (#1430).
[[nodiscard]] int council_stars_needed(int stars, int galaxy_size, bool as_early_as_usual) noexcept;

// The elected human's ceremony (0x169C9): the congratulation (0 .. 13) of the other candidate and of every voter, drawn
// with the game's generator until one comes that nobody has said yet.
inline constexpr std::size_t kCouncilCongratulations = 14;
[[nodiscard]] std::vector<int> council_ceremony(Rng& rng, std::size_t voters);

// The council over a state; diplomacy and screen work comes out as effects.
class Council {
public:
    // Runs an effect at once, where the original calls the routine: a vote changes what the next voters read.
    using Apply = std::function<void(const CouncilEffect&)>;

    // Without `apply` the effects are only listed in the state.
    Council(CouncilState& state, const CouncilRules& rules, Apply apply = {})
        : s_(state), r_(rules), apply_(std::move(apply)) {}

    // Counts and votes.
    [[nodiscard]] int alive_count() const;
    [[nodiscard]] int humans_alive() const;
    [[nodiscard]] int turn() const { return static_cast<int>(s_.stardate - r_.start_stardate); }
    [[nodiscard]] int next_meeting(int turn_now) const;
    [[nodiscard]] int votes_of(int player) const;
    [[nodiscard]] int ceil_votes(int population) const;
    [[nodiscard]] int votes_needed() const;  // of `total`, to be elected

    // True when a council convenes this turn (and next_turn moves ahead).
    // The steps of a meeting, in order, then the end-of-game check.
    [[nodiscard]] bool trigger();
    // Owner of the Orion planet: the five orbit slots of star 0 as (planet kind or -1, colony owner or -1).
    [[nodiscard]] static int orion_owner_of(const std::array<std::array<int, 2>, 5>& orbits);

    // The voting itself and what follows it.
    [[nodiscard]] int leaning_score(int cand, int voter, int other) const;
    [[nodiscard]] bool leans(int cand, int voter, int other);
    void cast_vote(int vote, int voter);
    void setup();
    void ai_votes();
    void human_vote(int choice);
    void count_votes();
    // Surrender of the losers and vassals.
    [[nodiscard]] bool may_surrender(int a, int to) const;
    void surrender(int a, int to);
    void answer_result(int answer);
    void absorb_vassals();
    void init_council();
    [[nodiscard]] int last_winner() const;
    // The end-of-game checks of a turn; true when the game is over.
    [[nodiscard]] bool end_check();
    // The meeting up to the votes of the AIs, the rest with the human's vote and answer, and both in one.
    void open();
    void finish(int human_choice, int answer);
    void hold_council(int human_choice, int answer);

private:
    // Effects go to `apply` when set, else into the list.
    void push(CouncilEffectKind k, std::vector<std::int32_t> v) {
        CouncilEffect e{k, std::move(v)};
        if (apply_) {
            apply_(e);
        } else {
            s_.effects.push_back(std::move(e));
        }
    }
    [[nodiscard]] int u8(int p, int off) const { return s_.players.u8(p, off); }
    // A sum of votes or of opinions: the original keeps 16 bits of it, the Remake all.
    [[nodiscard]] int kept(std::int64_t sum) const;
    // Entry `o` of an array per empire.
    [[nodiscard]] int u8(int p, int off, int o) const { return s_.players.u8_of(p, off, o); }

    CouncilState& s_;
    const CouncilRules& r_;
    Apply apply_;
};

}  // namespace openmoo2::sim
