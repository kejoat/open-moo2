// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Leaders of 1.31 (docs/re/leaders.md, issue #129): levels, the offer roll and pick, hiring and releasing, experience,
// timers, death, assignment to a ship or a colony, hire cost, the AI's decisions and the new-game offers. Pure integer
// code in the original's arithmetic and order (`/` is C division), no I/O and no clock (ADR 0005). The state is the
// original's record layout as bytes (record_table.hpp), so every field can be compared with the model
// (original/tools/leaders.py) byte for byte. A leader is `leader record N` (0..66); texts never appear.
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// The two leaders whose skills every new game draws, a colony leader and a ship officer.
inline constexpr std::array<int, 2> kLeadersWithDrawnSkills{0x29, 0x34};
// The hire value of a leader's record (+0x32): the points of the skills that fit his kind, plus 1, 3 or 4 for every
// extra ability by the cost of its research field (0x946B7, docs/re/new-game-state.md).
[[nodiscard]] int leader_hire_value(const RecordTable& leaders, int record, const LeaderRules& rules,
                                    const ResearchRules& research);
// The bits of the general and of the special skills that some skill has.
[[nodiscard]] std::array<std::uint32_t, 2> leader_skill_bits(const LeaderRules& rules) noexcept;

// What leaves the leader code (the callers that own the colonies and the research handle it). `a` and `b` are the star
// or empire and the empire (recalc_star), the empire (recalc_empire), the empire and the tech (gain_tech).
enum class LeaderEffectKind : std::uint8_t { recalc_star, recalc_empire, gain_tech };
struct LeaderEffect {
    LeaderEffectKind kind{};
    int a = 0;
    int b = 0;
    friend bool operator==(const LeaderEffect&, const LeaderEffect&) = default;
};

// What the AI's assignment of its idle leaders (end of turn step 11, #211) reads besides the leader state: the colony
// and planet tables and the AI data pass's tables of step 5 (7 bytes per colony, AiRows::star_record() per star).
struct LeaderAssignTables {
    const RecordTable* colonies = nullptr;
    const RecordTable* planets = nullptr;
    int num_colonies = 0;
    int num_ships = 0;
    std::span<const std::uint8_t> colony_info{};
    std::span<const std::uint8_t> star_counts{};
};

// The tables and counters the leader routines work on.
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
    // Called at the place where the original runs the effect's routine (recalculation, technology gain); the effect is
    // recorded either way.
    std::function<void(const LeaderEffect&)> on_effect{};
    // The original's tech availability test (research.hpp may_get): (empire, tech) -> may the empire gain it.
    // Empty = every tech may be gained.
    std::function<bool(int, int)> tech_gate{};
};

// The leaders' rules on one LeaderState.
class Leaders {
public:
    // Both references must outlive the object.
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
    // False when no place could be made.
    bool commit(int lid, int player, bool hire);
    // Only a game with its own numbers can have no place for an offered leader (#2117); else `has_place` is true.
    [[nodiscard]] bool has_place(int lid, int player, bool hire) const;
    void withdraw_offer(int lid, int player);
    // A rescue or a gift can take the last place before an offer is answered.
    void withdraw_if_full(int player, bool discovery = false);
    void assign_colony(int player, int lid, int star, int travel);
    void assign_ship(int lid, int ship, int travel);

    // ---- cost ----
    [[nodiscard]] int famous_bonus(int player) const;
    [[nodiscard]] int officer_cost(int player, int lid) const;

    // ---- AI and new game ----
    [[nodiscard]] bool ai_wants_leader(int player, int lid) const;
    bool rescue_marooned(int star, int player);
    void ai_offers();
    // The computer empire `player` sends its idle leaders (leader records from the highest down): an idle officer to
    // the best of its ships without an officer, an officer on a ship to a better ship at the same place, an idle colony
    // leader to the star where its skills count most (docs/re/leaders.md section 11).
    void ai_assign(int player, const LeaderAssignTables& t);
    void initial_offers();
    // One turn's leader steps in the original's order.
    void turn();

private:
    [[nodiscard]] bool own_limits() const;
    // Fields of a leader record.
    [[nodiscard]] int status(int lid) const { return s_.leaders.u8(lid, 0x39); }
    [[nodiscard]] int employer(int lid) const { return s_.leaders.i8(lid, 0x3A); }
    [[nodiscard]] int kind(int lid) const { return s_.leaders.u8(lid, 0x23); }
    [[nodiscard]] int assigned(int lid) const { return s_.leaders.i16(lid, 0x35); }
    [[nodiscard]] int experience(int lid) const { return s_.leaders.u16(lid, 0x24); }
    [[nodiscard]] std::uint32_t skills(int lid) const { return s_.leaders.u32(lid, 0x26); }
    // Limits and picks.
    [[nodiscard]] bool counts_towards_limit(int lid) const;
    [[nodiscard]] bool finds_place(int lid, int player) const;
    void take_offers_back(int player);  // fix.leaders.no_offers_to_fallen (#1425)
    [[nodiscard]] bool out_of_game(int player) const;
    void free_heroes_of_fallen();  // the same switch (#1438)
    [[nodiscard]] std::int64_t turns_played() const { return s_.stardate - r_.start_stardate; }
    [[nodiscard]] bool famous_of(int player) const;
    // Records a side effect for the caller.
    void effect(LeaderEffectKind k, int a, int b = 0) {
        s_.effects.push_back({k, a, b});
        if (s_.on_effect) {
            s_.on_effect({k, a, b});
        }
    }
    // Technology gate of the caller, then the computer players' assignment.
    [[nodiscard]] bool may_gain(int player, int tech) const { return !s_.tech_gate || s_.tech_gate(player, tech); }
    [[nodiscard]] bool better_ship(int best, int ship) const;
    [[nodiscard]] int ship_travel(int lid, int ship) const;
    void ai_assign_officer(int player, int lid, const LeaderAssignTables& t);
    void ai_move_officer(int player, int lid, const LeaderAssignTables& t);
    void ai_assign_colony_leader(int player, int lid, const LeaderAssignTables& t);

    LeaderState& s_;
    const LeaderRules& r_;
};

}  // namespace openmoo2::sim
