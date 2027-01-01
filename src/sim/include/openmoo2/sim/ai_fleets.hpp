// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The AI fleet pass of 1.31 (turn step 14, issue #192; docs/re/ai-fleet-planner.md): the tables of the AI data pass
// the fleet planner reads (turn step 5), the per-empire fleet planner (attack and invasion missions, colony ships with
// escorts, defence of threatened stars, transports, idle fleets, gathering) and the monster moves. Pure integer code in
// the original's arithmetic and order on the economy tables of `Ai` (record_table.hpp); movement orders go through
// the movement port (movement.hpp). The models are original/tools/ai_fleet*.py; every table keeps the original's
// layout so it can be compared with them byte for byte.
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/checked_table.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/movement_rules.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kRatingRecord = 21;  // bytes per empire of the rating table

// The data pass tables the fleet planner reads (runtime only, never saved), in the original's layout; the names are
// those of `DATA_TABLES` in original/tools/ai_fleets.py. The default sizes are the original's 72 star and 360 planet
// slots; a larger Remake galaxy (#163) resizes the star and planet dimensions with size_for (the layout stays: only the
// dimension grows, so every row stride below is computed from `stars` / `planets`). A game with more than eight empires
// (#434) resizes the empire dimensions the same way; `rows` knows the places. The ship dimension follows the ship
// table.
struct AiFleetData {
    int stars = 72;                  // star slots of the game
    int planets = 360;               // planet slots of the game
    int ships = kShipSlotCount;      // ship slots of the game
    AiRows rows{};                   // empire slots of the game
    ByteTable strength_neb{8000};    // [ship][empire] u16, no shields
    ByteTable bomb{4000};            // [ship][level 0..3] u16
    ByteTable colony_worth{0x1680};  // [planet][owner] u16
    ByteTable star_value{0x900};     // [star][empire] i32
    ByteTable star_threat{0x900};    // [star][empire] u32
    ByteTable turns{0xA200};         // [a][b][empire] u8
    ByteTable stop_cache{0x28800};   // [a][b][empire] 4 bytes
    ByteTable ship_turns{36000};     // [ship][star] u8
    ByteTable ship_turns2{72000};    // [ship][star] 2 bytes
    ByteTable reach{0x2D000};        // [star][empire][foe][turn] u32
    ByteTable at_star{0x2D000};      // [star][empire][foe][turn] u32
    ByteTable visible{0x240};        // [star][empire] u8
    ByteTable ship_list{1000};       // [k] s16
    ByteTable fleet{0x490};          // [empire][star 0..72] s16
    ByteTable tech{0xA8};            // [empire] 21 bytes
    ByteTable refit_list{0x5DD0};    // [empire] 0xBBA bytes
    ByteTable refit_gain{2000};      // [ship] u32
    ByteTable base_worth{0x1680};    // [empire][planet] u16 (0x17B554)
    int ship_list_count = 0;
    friend bool operator==(const AiFleetData&, const AiFleetData&) = default;

    // Resizes the star, planet, empire and ship dimensions (contents cleared) when the slot counts differ.
    void size_for(int star_slots, int planet_slots, int empire_slots, int ship_slots);
    // Bytes of the travel tables: `turns` and the first of four of `stop_cache`, from star a to b for empire p.
    [[nodiscard]] std::size_t turns_at(int a, int b, int p) const noexcept { return rows.at(pair(a, b), p); }
    [[nodiscard]] std::size_t stop_at(int a, int b, int p) const noexcept { return 4 * rows.at(pair(a, b), p); }
    [[nodiscard]] std::int64_t pair(int a, int b) const noexcept { return std::int64_t{a} * stars + b; }
    // Row strides (0x48, 0x90, 0x92 and 0x2D0 in the original).
    [[nodiscard]] int ship_row() const noexcept { return stars; }             // ship_turns [ship]
    [[nodiscard]] int ship_row2() const noexcept { return stars * 2; }        // ship_turns2 [ship]
    [[nodiscard]] int fleet_row() const noexcept { return (stars + 1) * 2; }  // fleet [empire]
    [[nodiscard]] int worth_row() const noexcept { return planets * 2; }      // base_worth [empire]
};

// Globals of the original the fleet routines read besides the tables.
struct AiFleetEnv {
    int difficulty = 0;
    int num_planets = 0;
    int num_stars = 0;
    bool event9_running = false;  // the event of slot 9 is running (the pass skips empires without the pick +0x8BC)
    // What the empire ratings and the refit gains read (data pass); without them the rating table stays empty.
    const DesignRules* design = nullptr;
    const CombatRules* combat = nullptr;
    const ResearchRules* research = nullptr;
    int stardate = 35000;  // 0x18AFD8: a new monster's +0x61 takes its low word
    // The texts the monster designs copy (player's data, never in the rules): owners 10..14.
    std::array<std::string, 5> monster_names{};
    // The galaxy map of the arrival position of an event's monster: size in map units and the view scale (10 = 1:1;
    // 0 = the scale that shows the whole galaxy).
    int galaxy_width = 0;
    int galaxy_height = 0;
    int map_scale = 0;
    std::function<void(int, int)> declare_war{};  // Diplomacy::declare_war(a, b); empty: only the effect is recorded
    bool colonies_list_seen = false;  // what stands in the bytes nobody writes (AiFleets::set_defence_stale_bytes)
    bool recalculate = true;  // false: a governor's leaving does not recalculate his empire (TurnHooks::battles_alone)
};

// What leaves the fleet pass besides the tables: messages to the players and war declarations.
enum class AiFleetEffectKind : std::uint8_t {
    monster_born = 0x12,  // a = star (message 0x12 to every empire)
    monster_left = 0x13,  // a = star (message 0x13)
    war_declared = 0x80   // a declares war on b (also passed to AiFleetEnv::declare_war)
};
struct AiFleetEffect {
    AiFleetEffectKind kind{};
    int a = 0;
    int b = 0;
    friend bool operator==(const AiFleetEffect&, const AiFleetEffect&) = default;
};

class AiFleets {
public:
    // The roaming monster of owner `type` as the game designs it.
    [[nodiscard]] std::array<std::uint8_t, 0x63> monster_design(int type) const;
    // `ai` owns the economy tables (lent for the step), its data(), strengths() and strength routines; `ms` is a
    // movement shell whose star table is filled from the economy stars here (the extra map point included) and whose
    // other tables are swapped in for each trip plan or move order.
    AiFleets(Ai& ai, MovementState& ms, const MovementRules& mr, const LeaderRules& lr, AiFleetData& fd,
             const AiFleetEnv& env);

    // ---- the data pass tables (ai_fleet_data.py; runs in turn step 5 after Ai::data_pass and strength_pass) ----
    // Fills every table of `AiFleetData`, the stage marks (star +0x41, player +0x59E) and draws the ratings' 100
    // rnd(2); the best free planet search of the ratings may reset outpost bases in the queues.
    void data_tables();
    // 0xDC47C: the empire rating table (`AiFleetData::tech`, 21 bytes per empire) with its rnd(2) draws; the data pass
    // and the research pass (turn step 16) build it.
    void empire_ratings();

    // ---- the pass and the per-empire planner (ai_fleets.py) ----
    void fleet_pass();
    void planner(int p);

    // ---- helpers the battle search of turn step 25 uses (docs/re/turn-sequence.md section 9) ----
    [[nodiscard]] int target_colony_value(int c, int p) const { return colony_value(c, p); }
    void remove_campaign_ship(int slot) { remove_ship(slot); }
    void send_campaign_ship(int slot, int star) { move_to({slot}, star); }
    void officer_to_pool(int leader);               // 0x944A3 through the movement port
    void officer_dismiss(int leader);               // 0x941C6 through the movement port
    [[nodiscard]] int post_star(int leader) const;  // the star a governor is posted at, or -1
    void governor_left(int leader, int star);       // his empire is recalculated without him

    // ---- what random events do to fleets (docs/re/events.md, issue #210) ----
    // 0xA16BF, roaming variant: a monster of owner `type` (10..14) appears some distance from `star` (draws) and flies
    // there. Returns its ship slot, -1 when no slot is free.
    int monster_arrives(int type, int star);
    // One ship of an invader wave (0x643A0): the first one (`leader` -1) appears like an event's monster, the others at
    // the place of the first; it flies to `star` with an experienced crew. Returns its ship slot or -1.
    int invader_arrives(const std::array<std::uint8_t, 0x63>& design, int leader, int star, int crew_level,
                        int crew_experience);
    // 0x100618: one of the empire's ships in flight is lost (a draw per ship); its leader goes to another ship of the
    // same fleet, to the pool or leaves. Returns the ship slot, -1 when the empire has none in flight.
    int lose_ship_in_flight(int empire);
    // What the last call lost, for the turn summary (docs/re/turn-reports.md section 4): ship slot or -1, the byte of
    // its destination, the officer record or -1 and the officer's fate (0 left for good, 1 to the pool, 2 to another
    // ship of the group).
    struct FlightLoss {
        int ship = -1;
        int star = 0;
        int leader = -1;
        int fate = 0;
    };
    [[nodiscard]] const FlightLoss& last_flight_loss() const noexcept { return flight_loss_; }

    // ---- attack missions (ai_fleet_attack.py) ----
    void attack_fleets(int kind, int x);

    // ---- colony ships (ai_fleet_colony.py) ----
    void colonisable_planets();
    void drop_assigned_planets();
    void colony_ships();

    // ---- defence (ai_fleet_defence.py) ----
    void defence();
    // Sign of a/b - c/d for unsigned 32-bit values (0xFEB70; b, d not 0 where reached).
    [[nodiscard]] static int compare_ratios(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);
    // The 72 stack bytes (one per star slot) the original reads as "first covered turn" of a record it never covers
    // while the empire is weak (an undefined value of the original; docs/re/ai-fleet-planner.md section 5). Default
    // 0xFF: defenders go. After a visit of the colonies list they are always the same (bytes_after_colonies_list,
    // #2049).
    [[nodiscard]] static std::span<const std::uint8_t> bytes_after_colonies_list() noexcept;
    void set_defence_stale_bytes(std::span<const std::uint8_t> b) { copy_padded(defence_stale_, b, 0xFF); }
    // The planner's empire and star marks, for running one part alone (tests, case comparisons).
    void set_empire(int p) { p_ = p; }
    [[nodiscard]] ByteTable& star_marks() { return star_marks_; }

    // ---- the rest (ai_fleet_misc.py) ----
    void mark_enemy_stars();
    void invasion_plan();
    void transports();
    void idle_fleets();
    void gather_fleets();
    void monster_moves();

    // the planner's per-empire working tables (the original's globals 0x1A223C..0x1A224E)
    using Colonisable = AiFreePlanet;

    // ---- state for tests and the case comparison ----
    [[nodiscard]] std::vector<Colonisable>& colonisable() { return colonisable_; }
    [[nodiscard]] ByteTable& monster_at() { return monster_at_; }
    // attack part: one fleet's target choice (0xD94B3); `target` = the invasion plan's 10-byte structure or null
    void attack_from(int star, std::array<std::uint8_t, 10>* target, int kind, int x);
    // Stars with colonies of `o` within p's range of `star` whose lane to it is not blocked by a black hole.
    [[nodiscard]] int rival_stars_near(int p, int o, int star) const;
    // The best colony of `victim` the fleet of `empire` at `star` could attack (0xDBB9F; difficulty 2 and above only):
    // planet, its value and the strength ratio in percent (ships and bombs against the defence), which must exceed
    // `min_ratio`. planet -1 = none; changes nothing.
    struct WarTarget {
        int planet = -1;
        int value = 0;
        int ratio = 0;
    };
    [[nodiscard]] WarTarget war_target(int empire, int victim, int min_ratio, int star);
    // 0xDBCC8: the star nearest to the end of the list at which `empire` has at least a quarter of its strength against
    // `rival` within a turn and could attack one of its colonies at better than 150 %; star -1 = none.
    struct NearTarget {
        int star = -1;
        WarTarget target;
    };
    [[nodiscard]] NearTarget near_target(int empire, int rival);
    // Turn step 7 (0x1FD80): every computer empire notes the war target its staging star offers at each human it can
    // reach (player +0x837 planet, +0x847 value, +0x857 ratio, per empire); all other entries are reset.
    void note_war_targets();

    std::vector<AiFleetEffect> effects{};
    // Reads the original would make outside its tables or divisions by zero it would fault on (misc part; 0 for every
    // state seen in play; docs/re/original-bugs.md).
    [[nodiscard]] int misc_faults() const { return misc_faults_; }
    // Test access to the per-empire working state the planner sets before its steps.
    void set_planner_state(int p, std::span<const std::uint8_t> marks, std::span<const std::uint8_t> monsters) {
        p_ = p;
        copy_padded(star_marks_, marks, 0);
        copy_padded(monster_at_, monsters, 0);
    }
    [[nodiscard]] const ByteTable& star_marks() const { return star_marks_; }

private:
    FlightLoss flight_loss_{};
    // ---- shared helpers (ai_fleets.cpp) ----
    [[nodiscard]] EconomyState& st() { return ai_.state(); }
    // The "no stop" marker of the stop caches: the star slot count (0x48 in the original), never a star. 255 means "not
    // computed yet" there, so with 254 stars (255 slots) it is 254, the free map point, which is no star either.
    [[nodiscard]] std::uint8_t no_stop() const { return static_cast<std::uint8_t>(std::min(fd_.stars, 254)); }
    [[nodiscard]] std::array<std::uint8_t, kTripSize> plan_trip(const std::vector<int>& ships, int dest);
    void set_destination(const std::vector<int>& ships, int dest, const std::array<std::uint8_t, kTripSize>& trip);
    [[nodiscard]] int fleet(int p, int star) const;
    void set_fleet(int p, int star, int v);
    [[nodiscard]] int ship_at(int k) const;
    [[nodiscard]] static std::uint32_t rd32(const ByteTable& t, std::size_t off);
    static void wr32(ByteTable& t, std::size_t off, std::uint32_t v);
    [[nodiscard]] static int rd16(const ByteTable& t, std::size_t off);  // signed
    static void wr16(ByteTable& t, std::size_t off, int v);

    // ---- data pass part (ai_fleet_data.cpp) ----
    [[nodiscard]] static std::uint16_t u16_at(const ByteTable& t, std::size_t off);
    static void add32(ByteTable& t, std::size_t off, std::uint32_t v);
    // Counts already made from one star to another (#2096): empires as fast, with the same zone or none in the way, fly
    // alike, so each way is flown once. Key: the speed, and whether a zone of others is at the goal.
    using KnownTrips = std::vector<std::pair<std::uint32_t, int>>;
    [[nodiscard]] int travel_turns(const Movement& mv, int p, int a, int b, int& lane, KnownTrips& known);  // 0xFFBD6
    [[nodiscard]] int turns_with_stop(int p, int a, int b, bool any_star);                                  // 0xD3576
    [[nodiscard]] bool range_ok(int star, int p, int range);                                                // 0xFF5F8
    void stage_points(int p);                                                                               // 0xDBE84
    [[nodiscard]] int weapon_class(int wid) const;
    [[nodiscard]] int refit_gain(int ship) const;     // 0xD33D1
    [[nodiscard]] int cmp_ships(int a, int b) const;  // 0xD3318
    [[nodiscard]] std::pair<int, int> ship_place(int ship);
    void at_star_and_sighting();
    void ship_turns_table();
    void ship_list_and_refits();
    void reach_table();
    void star_value_and_threat();
    // A threat as its table holds it: the original keeps the low 32 bits, so the star in the greatest danger can look
    // like a safe one; with fix.ai.strong_ships it stops at the top (#1735).
    [[nodiscard]] std::uint32_t kept_threat(std::uint64_t threat) const {
        return ai_.rules().fix_strong_ships ? static_cast<std::uint32_t>(std::min<std::uint64_t>(threat, 0xFFFFFFFFU))
                                            : static_cast<std::uint32_t>(threat & 0xFFFFFFFFU);
    }

    // ---- attack part (ai_fleet_attack.cpp) ----
    struct Score {
        std::uint32_t score = 0;
        int category = -1;  // -1 = not written
        bool weak = false;
    };
    [[nodiscard]] bool hostile(int a, int b) const;
    [[nodiscard]] int attitude(int p, int o) const;
    [[nodiscard]] int colony_value(int c, int p) const;
    [[nodiscard]] int shield_level(int c) const;
    [[nodiscard]] int buy_cost(int c, int q, int prog) const;
    [[nodiscard]] std::vector<int> fleet_group(int star) const;
    [[nodiscard]] Score target_score(int c, const std::vector<int>& group, int turns, int x,
                                     std::array<std::uint8_t, 10>* target);
    [[nodiscard]] int weighted_choice(const std::vector<int>& weights);

    // ---- colony part (ai_fleet_colony.cpp) ----
    [[nodiscard]] int table_strength(int ship, int foe, bool nebula) const;  // data pass strength (u16)
    [[nodiscard]] std::uint32_t reach_at(int star, int p, int foe, int turn) const;
    [[nodiscard]] int colony_star(int c) const;
    [[nodiscard]] bool monster_in_orbit(int star) const;
    [[nodiscard]] int other_ship_to(const std::vector<int>& others, int star) const;
    [[nodiscard]] std::pair<int, int> trip_via_colony(const std::vector<int>& ships, int dest);
    void nearest_colony_ship(std::vector<int>& own, int star);
    void threat_at(int star, std::array<std::uint32_t, 10>& tmp, std::array<std::uint32_t, 10>& cum) const;
    [[nodiscard]] std::uint32_t ship_strength_at(int ship, int star);
    [[nodiscard]] bool same_place(int a, int b) const;
    bool escort(std::vector<int>& own, int star, int eta_limit);
    [[nodiscard]] int staging_compare(int a, int b) const;

    // ---- defence part (ai_fleet_defence.cpp) ----
    struct Threat {  // the original's 0x3F-byte record
        int star = 0;
        std::uint32_t mask = 0;  // bit EmpireLayout::side_index: a threatening empire or monster class
        int first = 0xFF;
        std::array<std::uint32_t, 10> threat{};
        std::array<std::uint8_t, wide::kSlots> foe_flag{};
        std::array<std::uint8_t, wide::kSlots> foe_turn{};
    };
    using StarIndex = ByteTable;  // star -> record (0xFF none), one per star slot
    [[nodiscard]] std::vector<Threat> defence_threats(StarIndex& index);
    [[nodiscard]] std::vector<int> defence_ships(const StarIndex& index);
    void drop_hopeless(std::vector<Threat>& recs, bool weak);
    void assign_defenders(std::vector<Threat>& recs, const StarIndex& index, bool weak);
    [[nodiscard]] int fleet_strength_at(int ship, std::uint32_t mask, int star);
    [[nodiscard]] std::pair<int, int> turns_and_hop(int owner, int a, int b, bool any_star);
    [[nodiscard]] std::pair<int, int> ship_turns(int ship, int star);
    [[nodiscard]] int ship_destination(int ship) const;
    [[nodiscard]] std::uint32_t at_star(int star, int e, int foe, int turn) const;
    [[nodiscard]] std::uint32_t reach(int star, int e, int foe, int turn) const;

    // ---- misc part (ai_fleet_misc.cpp) ----
    void remove_ship(int slot);  // shared helper (ai_fleets.cpp): 0xA163A through the movement port
    [[nodiscard]] int dest_star(int ship) const;
    [[nodiscard]] bool has_special11(int ship) const;
    [[nodiscard]] int mark(int idx);
    [[nodiscard]] bool can_order(int ship) const;
    [[nodiscard]] int fleet_slot(int p, int star);
    [[nodiscard]] std::vector<int> collect_fleet(int p, int star);
    [[nodiscard]] std::pair<int, int> best_stop(const std::vector<int>& ships, int star);
    [[nodiscard]] std::uint32_t strength_at(int ship, int star);
    [[nodiscard]] std::array<std::uint32_t, 10> enemy_by_turn(int star) const;
    [[nodiscard]] std::pair<int, int> turns_via(int a, int b, bool any_star);
    [[nodiscard]] int frac_cmp(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);
    [[nodiscard]] std::uint16_t ship_strength(int ship, int foe, bool nebula) const;
    void move_to(const std::vector<int>& ships, int dest);
    [[nodiscard]] int infantry_limit(int c) const;
    int land_troops(int c, int ship);
    [[nodiscard]] int monster_target(int ship, const ByteTable& marked);
    int create_ship(int owner, const std::array<std::uint8_t, 0x63>& design, int x, int y);
    int create_ship_near(int owner, const std::array<std::uint8_t, 0x63>& design, int star);  // 0xA1762
    void idle_one(int dest, std::vector<int>& free, bool slowed);
    void transport_order(int ship, ByteTable& buf);
    // The travel table once more in the order turns_with_stop reads it, [empire][from][to] and [empire][to][from]: its
    // search over all stars read one byte out of every few thousand (#2096). Only while the data tables are built.
    void line_up_turns();
    std::vector<std::uint8_t> turns_from_{};
    std::vector<std::uint8_t> turns_to_{};
    int misc_faults_ = 0;

    Ai& ai_;
    MovementState& ms_;
    const MovementRules& mr_;
    const LeaderRules& lr_;
    AiFleetData& fd_;
    AiFleetEnv env_;
    int p_ = 0;
    std::vector<Colonisable> colonisable_{};
    // Per star slot (sized in the constructor from the game's star table).
    ByteTable star_marks_{};  // 10 per star
    ByteTable monster_at_{};
    ByteTable defence_stale_{};
    // Copies `from` into `to` (keeping to's size) and fills the rest with `fill`.
    static void copy_padded(ByteTable& to, std::span<const std::uint8_t> from, std::uint8_t fill) {
        for (std::size_t i = 0; i < to.size(); ++i) {
            to[i] = i < from.size() ? from[i] : fill;
        }
    }
};

}  // namespace openmoo2::sim
