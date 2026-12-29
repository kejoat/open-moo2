// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// End of the game, part 2 (docs/re/council.md section 8, issue #129): the final score, the star owner mark the council
// trigger counts, and the bodies of elimination, absorption and star hand-over. Pure integer code in the original's
// arithmetic and order, no I/O and no clock (ADR 0005). The state is the original's record layout as bytes, compared
// with the model (original/tools/endgame.py). Routines of other subsystems (colony hand-over, star refresh, ship and
// colony removal, leader release, tech gain, fleet screens) are recorded as effects in call order.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/sim/council_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim {

// What the end-of-game bodies ask other parts of the game to do.
enum class EndEffectKind : std::uint8_t {
    fleet_update_a,
    fleet_update_b,
    colony_destroy,   // colony, -1
    ship_remove,      // ship
    leader_release,   // leader
    gain_tech,        // empire, tech
    colony_transfer,  // colony, new owner
    star_refresh,     // star
    leader_to_pool,   // leader
};
// // One effect with its arguments.
struct EndEffect {
    EndEffectKind kind{};
    std::vector<std::int32_t> v{};
    friend bool operator==(const EndEffect&, const EndEffect&) = default;
};

// The parts of one empire's final score: words of 16 bits like the original's, a negative time as its bits. With
// EndgameRules::whole_numbers the parts and the sum are kept in full, with their sign, and only the score itself stops
// at the ends of 16 bits, because the hall of fame's file has no more room for it.
struct FinalScore {
    int conquest = 0, tech = 0, antares = 0, orion = 0, council = 0, captured = 0, people = 0, time = 0, total = 0,
        percent = 0, score = 0;
};

// // The tables and counts the routines work on.
struct EndgameState {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    RecordTable colonies{kColonyRecord, kColonySlotCount};
    RecordTable planets{kPlanetRecord, kPlanetSlotCount};
    RecordTable stars{kStarRecord, kStarSlotCount};
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    RecordTable ships{kShipRecord, kShipSlotCount};
    int num_players = 0;
    int num_colonies = 0;
    int num_ships = 0;
    int num_stars = 0;
    int current = 0;      // the empire whose turn it is
    int galaxy_size = 0;  // 0 small .. 4 huge
    std::int64_t stardate = 35000;
    // The race-pick cost record (an entry of the race table archive, from the player's own data; 64 bytes).
    std::array<std::uint8_t, 64> race_costs{};
    // The absorbing empire's tech availability test (research may_get): (master, tech) -> bool.
    std::function<bool(int, int)> may_get{};
    // Runs every effect where the original calls the other subsystem (the turn loop lends the tables back for it);
    // unset: the effects are only listed.
    std::function<void(const EndEffect&)> apply{};
    std::vector<EndEffect> effects{};
};

// // The routines over an EndgameState.
class Endgame {
public:
    Endgame(EndgameState& state, const EndgameRules& rules) : s_(state), r_(rules) {}

    // ---- final score ----
    // The race's picks and the score percentage they leave.
    [[nodiscard]] std::array<int, 10> pick_states(const std::array<std::uint8_t, 31>& picks) const;
    [[nodiscard]] static std::array<int, 32> pick_flags(const std::array<std::uint8_t, 31>& picks);
    [[nodiscard]] int race_modifier(int empire) const;
    // Sums that go into the score.
    [[nodiscard]] int colony_population(int empire) const;
    [[nodiscard]] int conquest_points(int empire) const;
    [[nodiscard]] std::array<int, 2> tech_counts(int empire) const;  // finished areas, set flag bytes
    [[nodiscard]] FinalScore final_score(int empire) const;

    // ---- star owner marks ----
    // Who owns a star on the map.
    [[nodiscard]] PerEmpire<int> star_colony_counts(int star, bool restrict_to_visible) const;
    [[nodiscard]] int star_mark(int star) const;
    void ship_icons_update();
    [[nodiscard]] int marked_stars() const;

    // ---- spies ----
    [[nodiscard]] int spy_count(int p, int o) const { return s_.players.u8_of(p, 0xE57, o) & 0x3F; }
    // Spy counts, the low 6 bits of the byte.
    void spy_set_count(int p, int o, int n);
    void spy_return_home(int a, int b);

    // ---- elimination, absorption, hand-over ----
    // Remove an empire, merge it into another, hand one star over.
    void empire_eliminate(int empire);
    void absorb_empire(int empire, int master);
    void star_handover(int star, int empire, int new_owner);

private:
    // Records an effect and runs it at once when a runner is set.
    void push(EndEffectKind k, std::vector<std::int32_t> v = {}) {
        s_.effects.push_back({k, std::move(v)});
        if (s_.apply) {
            s_.apply(EndEffect(s_.effects.back()));
        }
    }

    EndgameState& s_;
    const EndgameRules& r_;
};

}  // namespace openmoo2::sim
