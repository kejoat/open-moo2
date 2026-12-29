// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Fleet movement of 1.31 (docs/re/fleet-movement.md, issue #139): the per-turn movement pass, the position after one
// turn of a trip, the arrival, the supply range, the trip planner and the move order, the recomputed arrival times, the
// retreat pass and the supply recall. Pure integer code in the original's arithmetic and order (`/` is C division,
// truncating toward zero), no I/O and no clock (ADR 0005). The state is the original's record layout as bytes
// (record_table.hpp), so every field can be compared with the model (original/tools/movement.py) byte for byte.
// Rule values come from movement.rules and leaders.rules (movement_rules.hpp, leader_rules.hpp). A star number
// below the star table's slot count (72 in the original, more in a larger Remake galaxy, #163) is a star; the shell's
// star table has one extra record after the game's slots, and the record at index `num_stars` is a free point on the
// map.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/movement_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

inline constexpr int kMovementStarSlots = kStarSlotCount + 1;  // the extra map point record included
inline constexpr int kTripSize = 14;                           // bytes of the trip structure of the planner

// One nebula picture: top-left corner in map units, size in cells of 3 units, one value per cell (> `nebula_solid`
// = nebula). The pictures are not in a save; they come from the player's own data files.
struct MovementNebula {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    std::vector<std::uint8_t> cells{};  // w * h values
};

// What leaves the movement code (callers that own the special star, ship lists, messages handle it).
enum class MovementEffectKind : std::uint8_t {
    special_star,         // v = {owner}
    ship_refresh,         // v = {}
    leader_post_cleared,  // v = {}
    monster_left,         // v = {ship byte +0x10}
    owner_left,           // v = {owner}
    message               // v = {owner, star, reason, ships lost, leaders lost}
};
struct MovementEffect {
    MovementEffectKind kind{};
    std::vector<std::int32_t> v{};
    friend bool operator==(const MovementEffect&, const MovementEffect&) = default;
};

// The tables the movement routines work on, in the original's layout.
struct MovementState {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    RecordTable ships{kShipRecord, kShipSlotCount};
    RecordTable stars{kStarRecord, kMovementStarSlots};
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    RecordTable colonies{kColonyRecord, kColonySlotCount};
    RecordTable planets{kPlanetRecord, kPlanetSlotCount};
    int num_ships = 0;
    int num_stars = 0;
    int num_players = 0;
    int num_colonies = 0;
    std::vector<MovementNebula> nebulae{};
    // false = made from a save, which does not hold the nebulae, and nobody has filled them in yet: a trip counted now
    // would meet none (#1432, #1433, #2261). Movement says so once. Who reads no trips of a copy sets it, too.
    bool nebulae_asked = true;
    int game_mode = 0;                // 2 and 3 clear the "arrived" marks of the stars at the start of each pass
    int restrict_mode = 0;            // 2, 4, 6: moves to a star need the fast-ships trait (hyperspace flux event)
    PerEmpire<std::uint8_t> moved{};  // the empire has a ship that arrived
    std::vector<MovementEffect> effects{};
    Rng rng{};

    // Copies the game's star table in (the shell keeps one record more: it grows with a larger galaxy); the extra
    // record is cleared when `clear_rest`.
    void take_stars(const RecordTable& game_stars, bool clear_rest = false);
    // Copies the game's part back.
    void give_back_stars(RecordTable& game_stars) const;
};

// Where a ship stands after one turn of a trip.
struct StepResult {
    int x = 0;
    int y = 0;
    bool hit_nebula = false;
    bool in_zone = false;
};

// Called when a trip is counted while the nebulae are missing; the app's tests fail there. nullptr = the log alone.
void on_missing_nebulae(void (*call)()) noexcept;

// Fleet movement over a MovementState.
class Movement {
public:
    Movement(MovementState& state, const MovementRules& rules, const LeaderRules& leaders)
        : s_(state), r_(rules), lr_(leaders) {}

    // ---- the step of one turn, arrival and the movement pass (section "The per-turn step", "The movement pass") ----
    // Floor of the square root, the largest result is 0xFFFF.
    [[nodiscard]] static int isqrt32(std::int64_t v) noexcept;
    [[nodiscard]] bool in_nebula(int x, int y) const;
    [[nodiscard]] bool in_zone(int owner, int x, int y, int star) const;
    [[nodiscard]] bool nebula_between(int x0, int y0, int x1, int y1) const;
    [[nodiscard]] StepResult step_position(int owner, int x, int y, int dest, int steps, bool check_nebula) const;
    void arrive(int ship, int dest);
    void movement_pass();

    // ---- supply range ----
    [[nodiscard]] static int parsecs_between(int x1, int y1, int x2, int y2) noexcept;
    [[nodiscard]] int ship_range(int ship) const;
    [[nodiscard]] bool near_supply(int star, int player, int range) const;
    [[nodiscard]] bool star_supplied(int star, int player, int range) const;
    [[nodiscard]] bool range_ok(int star, int player, int range) const;
    [[nodiscard]] bool path_near_black_hole(int x0, int y0, int x1, int y1) const;
    [[nodiscard]] int nearest_colony_star(int player, int dest) const;

    // ---- leaders, speed and range of an empire ----
    [[nodiscard]] int officer_level(int lid) const;
    [[nodiscard]] int officer_bonus(int ship) const;
    [[nodiscard]] int best_drive(int player) const;
    void update_range(int player);
    [[nodiscard]] int empire_speed(int player) const;
    void update_empires();

    // ---- the trip planner and the move order ----
    [[nodiscard]] int star_at(int x, int y) const;
    // The 14-byte trip structure (nullopt when the original's trip loop would not end within `kTripLimit` steps).
    [[nodiscard]] std::optional<std::array<std::uint8_t, kTripSize>> plan_trip(const std::vector<int>& ships,
                                                                               int dest) const;
    void set_destination(const std::vector<int>& ships, int dest, const std::array<std::uint8_t, kTripSize>& trip);
    // false = the original's trip loop would not end.
    // `jumps_too`: also ships in a wormhole or a gate, as the original, which counts them along the straight line.
    [[nodiscard]] bool recompute_etas(int skip_owner, bool jumps_too = true);
    void follow_pilots();
    [[nodiscard]] std::optional<int> turns_to(int ship, int dest) const;

    // ---- retreat and supply recall ----
    void remove_ship(int slot);
    // An officer goes back to the hire pool (0x944A3) or leaves the game (0x941C6).
    void leader_release(int lid);
    void leader_dismiss(int lid);
    // false = a trip loop of the planner would not end.
    // `monsters_too` false: roaming monsters had their roll whether they leave already
    // (fix.events.monster_leaves_once).
    [[nodiscard]] bool retreat_pass(bool monsters_too = true);
    [[nodiscard]] bool recall_pass();

    static constexpr int kTripLimit = 100000;  // steps of one planner loop before it counts as endless

private:
    // The model's loop guard: more steps than this is an endless loop of the original.
    MovementState& s_;
    const MovementRules& r_;
    const LeaderRules& lr_;

    void lose_leader(int ship, std::array<int, 3>& stat, bool release_first);
    [[nodiscard]] bool known(int player, int tech) const;
};

}  // namespace openmoo2::sim
