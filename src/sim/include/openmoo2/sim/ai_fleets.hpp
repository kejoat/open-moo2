// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The AI fleet pass of 1.31 (turn step 14, issue #192; docs/re/ai-fleet-planner.md): the tables of the AI data pass
// the fleet planner reads (turn step 5), the per-empire fleet planner (attack and invasion missions, colony ships with
// escorts, defence of threatened stars, transports, idle fleets, gathering) and the monster moves. Pure integer code in
// the original's arithmetic and order on the economy tables of `Ai` (record_table.hpp); movement orders go through
// the movement port (movement.hpp). The models are original/tools/ai_fleet*.py; every table keeps the original's
// layout so it can be compared with them byte for byte.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/movement_rules.hpp"

namespace openmoo2::sim {

inline constexpr int kFleetShipSlots = 500;

// The data pass tables the fleet planner reads (runtime only, never saved), in the original's layout; the names are
// those of `DATA_TABLES` in original/tools/ai_fleets.py.
struct AiFleetData {
    std::vector<std::uint8_t> strength_neb = std::vector<std::uint8_t>(8000);     // [ship][empire] u16, no shields
    std::vector<std::uint8_t> bomb = std::vector<std::uint8_t>(4000);             // [ship][level 0..3] u16
    std::vector<std::uint8_t> colony_worth = std::vector<std::uint8_t>(0x1680);   // [planet][owner] u16
    std::vector<std::uint8_t> star_value = std::vector<std::uint8_t>(0x900);      // [star][empire] i32
    std::vector<std::uint8_t> star_threat = std::vector<std::uint8_t>(0x900);     // [star][empire] u32
    std::vector<std::uint8_t> turns = std::vector<std::uint8_t>(0xA200);          // [a][b][empire] u8
    std::vector<std::uint8_t> stop_cache = std::vector<std::uint8_t>(0x28800);    // [a][b][empire] 4 bytes
    std::vector<std::uint8_t> ship_turns = std::vector<std::uint8_t>(36000);      // [ship][star] u8
    std::vector<std::uint8_t> ship_turns2 = std::vector<std::uint8_t>(72000);     // [ship][star] 2 bytes
    std::vector<std::uint8_t> reach = std::vector<std::uint8_t>(0x2D000);         // [star][empire][foe][turn] u32
    std::vector<std::uint8_t> at_star = std::vector<std::uint8_t>(0x2D000);       // [star][empire][foe][turn] u32
    std::vector<std::uint8_t> visible = std::vector<std::uint8_t>(0x240);         // [star][empire] u8
    std::vector<std::uint8_t> ship_list = std::vector<std::uint8_t>(1000);        // [k] s16
    std::vector<std::uint8_t> fleet = std::vector<std::uint8_t>(0x490);           // [empire][star 0..72] s16
    std::vector<std::uint8_t> tech = std::vector<std::uint8_t>(0xA8);             // [empire] 21 bytes
    std::vector<std::uint8_t> refit_list = std::vector<std::uint8_t>(0x5DD0);     // [empire] 0xBBA bytes
    std::vector<std::uint8_t> refit_gain = std::vector<std::uint8_t>(2000);       // [ship] u32
    std::vector<std::uint8_t> base_worth = std::vector<std::uint8_t>(8 * 0x2D0);  // [empire][planet] u16 (0x17B554)
    int ship_list_count = 0;
    friend bool operator==(const AiFleetData&, const AiFleetData&) = default;
};

// Globals of the original the fleet routines read besides the tables.
struct AiFleetEnv {
    int difficulty = 0;
    int num_planets = 0;
    int num_stars = 0;
    bool event9_running = false;  // the event of slot 9 is running (the pass skips empires without the pick +0x8BC)
    int stardate = 35000;         // 0x18AFD8: a new monster's +0x61 takes its low word
    std::string monster_name{};   // the text the monster design copies (player's data, never in the rules)
    const DesignRules* design = nullptr;          // drive table of the monster design (combat speed)
    std::function<void(int, int)> declare_war{};  // Diplomacy::declare_war(a, b); empty: only the effect is recorded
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
    // `ai` owns the economy tables (lent for the step), its data(), strengths() and strength routines; `ms` is a
    // movement shell whose star table is filled from the economy stars here (the extra map point included) and whose
    // other tables are swapped in for each trip plan or move order.
    AiFleets(Ai& ai, MovementState& ms, const MovementRules& mr, const LeaderRules& lr, AiFleetData& fd,
             const AiFleetEnv& env);

    // ---- the data pass tables (ai_fleet_data.py; runs in turn step 5 after Ai::data_pass and strength_pass) ----
    void data_tables();

    // ---- the pass and the per-empire planner (ai_fleets.py) ----
    void fleet_pass();
    void planner(int p);

    // ---- attack missions (ai_fleet_attack.py) ----
    void attack_fleets(int kind, int x);

    // ---- colony ships (ai_fleet_colony.py) ----
    void colonisable_planets();
    void drop_assigned_planets();
    void colony_ships();

    // ---- defence (ai_fleet_defence.py) ----
    void defence();

    // ---- the rest (ai_fleet_misc.py) ----
    void mark_enemy_stars();
    void invasion_plan();
    void transports();
    void idle_fleets();
    void gather_fleets();
    void monster_moves();

    // the planner's per-empire working tables (the original's globals 0x1A223C..0x1A224E)
    struct Colonisable {
        int planet = 0;
        std::uint32_t worth = 0;
    };

    std::vector<AiFleetEffect> effects{};
    // Reads the original would make outside its tables or divisions by zero it would fault on (misc part; 0 for every
    // state seen in play; docs/re/original-bugs.md).
    [[nodiscard]] int misc_faults() const { return misc_faults_; }
    // Test access to the per-empire working state the planner sets before its steps.
    void set_planner_state(int p, const std::array<std::uint8_t, 72 * 10>& marks,
                           const std::array<std::uint8_t, 72>& monsters) {
        p_ = p;
        star_marks_ = marks;
        monster_at_ = monsters;
    }
    [[nodiscard]] const std::array<std::uint8_t, 72 * 10>& star_marks() const { return star_marks_; }

private:
    // ---- shared helpers (ai_fleets.cpp) ----
    [[nodiscard]] EconomyState& st() { return ai_.state(); }
    [[nodiscard]] std::array<std::uint8_t, kTripSize> plan_trip(const std::vector<int>& ships, int dest);
    void set_destination(const std::vector<int>& ships, int dest, const std::array<std::uint8_t, kTripSize>& trip);
    [[nodiscard]] int fleet(int p, int star) const;
    void set_fleet(int p, int star, int v);
    [[nodiscard]] int ship_at(int k) const;
    [[nodiscard]] static std::uint32_t rd32(const std::vector<std::uint8_t>& t, std::size_t off);
    static void wr32(std::vector<std::uint8_t>& t, std::size_t off, std::uint32_t v);
    [[nodiscard]] static int rd16(const std::vector<std::uint8_t>& t, std::size_t off);  // signed
    static void wr16(std::vector<std::uint8_t>& t, std::size_t off, int v);

    // ---- data pass part (ai_fleet_data.cpp) ----

    // ---- attack part (ai_fleet_attack.cpp) ----

    // ---- colony part (ai_fleet_colony.cpp) ----

    // ---- defence part (ai_fleet_defence.cpp) ----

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
    [[nodiscard]] int monster_target(int ship, const std::array<std::uint8_t, 72>& marked);
    [[nodiscard]] std::array<std::uint8_t, 0x63> monster_design() const;
    int create_ship(int owner, const std::array<std::uint8_t, 0x63>& design, int x, int y);
    void idle_one(int dest, std::vector<int>& free, bool slowed);
    void transport_order(int ship, std::array<std::uint8_t, 216>& buf);
    int misc_faults_ = 0;

    Ai& ai_;
    MovementState& ms_;
    const MovementRules& mr_;
    const LeaderRules& lr_;
    AiFleetData& fd_;
    AiFleetEnv env_;
    int p_ = 0;
    std::vector<Colonisable> colonisable_{};
    std::array<std::uint8_t, 72 * 10> star_marks_{};
    std::array<std::uint8_t, 72> monster_at_{};
};

}  // namespace openmoo2::sim
