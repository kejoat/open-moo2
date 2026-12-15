// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Leaders of 1.31 (docs/re/leaders.md, issue #129): levels, the offer roll and pick, hiring and releasing, experience,
// timers, death, assignment to a ship or a colony, hire cost, the AI's decisions and the new-game offers. Pure integer
// code in the original's arithmetic and order (`/` is C division), no I/O and no clock (ADR 0005). The state is the
// original's record layout as bytes (record_table.hpp), so every field can be compared with the model
// (original/tools/leaders.py) byte for byte. A leader is `leader record N` (0..66); texts never appear.
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// What leaves the leader code (the callers that own the colonies and the research handle it). `a` and `b` are the star
// or empire and the empire (recalc_star), the empire (recalc_empire), the empire and the tech (gain_tech).
enum class LeaderEffectKind : std::uint8_t { recalc_star, recalc_empire, gain_tech };
struct LeaderEffect {
    LeaderEffectKind kind{};
    int a = 0;
    int b = 0;
    friend bool operator==(const LeaderEffect&, const LeaderEffect&) = default;
};

struct LeaderState {
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    RecordTable ships{kShipRecord, kShipSlotCount};
    RecordTable stars{kStarRecord, kStarSlotCount};
    int num_players = 0;
    int num_stars = 0;
    std::int64_t stardate = 35000;
    Rng rng{};
    std::vector<LeaderEffect> effects{};
    // The original's tech availability test (research.hpp may_get): (empire, tech) -> may the empire gain it.
    // Empty = every tech may be gained.
    std::function<bool(int, int)> tech_gate{};
};

class Leaders {
public:
    Leaders(LeaderState& state, const LeaderRules& rules) : s_(state), r_(rules) {}

    // ---- levels ----
    [[nodiscard]] int level_of_experience(int experience, bool famous) const;
    [[nodiscard]] int officer_level(int lid) const;   // famous flag of the employer's race pick
    [[nodiscard]] int level_for_roll(int lid) const;  // an unemployed leader counts without the flag

    // ---- counting and the offer roll ----
    [[nodiscard]] int count_kind(int player, int kind) const;
    [[nodiscard]] int offer_chance(int player) const;
    [[nodiscard]] bool offer_candidate(int lid) const;
    [[nodiscard]] int offer_pick(int player);
    int offer_make(int player);
    void offer_roll(int player);

    // ---- experience, release, timers, death ----
    void add_experience(int player, int lid, int amount);
    void experience_pass();
    void reset_experience(int lid);
    void release(int lid);
    void timers();
    void unassign(int lid);
    void die(int lid);
    void clear_limbo();

    // ---- hiring and assignment ----
    void gift_techs(int player, int lid);
    void commit(int lid, int player, bool hire);
    void assign_colony(int player, int lid, int star, int travel);
    void assign_ship(int lid, int ship, int travel);

    // ---- cost ----
    [[nodiscard]] int famous_bonus(int player) const;
    [[nodiscard]] int officer_cost(int player, int lid) const;

    // ---- AI and new game ----
    [[nodiscard]] bool ai_wants_leader(int player, int lid) const;
    bool rescue_marooned(int star, int player);
    void ai_offers();
    void initial_offers();
    // One turn's leader steps in the original's order.
    void turn();

private:
    [[nodiscard]] int status(int lid) const { return s_.leaders.u8(lid, 0x39); }
    [[nodiscard]] int employer(int lid) const { return s_.leaders.i8(lid, 0x3A); }
    [[nodiscard]] int kind(int lid) const { return s_.leaders.u8(lid, 0x23); }
    [[nodiscard]] int assigned(int lid) const { return s_.leaders.i16(lid, 0x35); }
    [[nodiscard]] int experience(int lid) const { return s_.leaders.u16(lid, 0x24); }
    [[nodiscard]] std::uint32_t skills(int lid) const { return s_.leaders.u32(lid, 0x26); }
    [[nodiscard]] bool counts_towards_limit(int lid) const;
    [[nodiscard]] std::int64_t turns_played() const { return s_.stardate - r_.start_stardate; }
    [[nodiscard]] bool famous_of(int player) const;
    void effect(LeaderEffectKind k, int a, int b = 0) { s_.effects.push_back({k, a, b}); }
    [[nodiscard]] bool may_gain(int player, int tech) const { return !s_.tech_gate || s_.tech_gate(player, tech); }

    LeaderState& s_;
    const LeaderRules& r_;
};

}  // namespace openmoo2::sim
