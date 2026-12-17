// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tactical battle with AUTO of 1.31 (docs/re/tactical-ai.md, issue #187): the round loop, a side's turn, the turn
// order, the computer player's ship turn (targets, roles, moves, fire targets, boarding, self-destruct), the ship
// actions of the played game (fire loop with arcs, flight with point defence, turning, the view and its snap,
// destruction and explosions, repairs, retreat). Both sides are played by the computer (AUTO); the human ship turn is
// not part of it (issue #184).
//
// Pure integer code in the original's arithmetic and order (16-bit fields wrap, `/` truncates toward zero), no I/O, no
// clock (ADR 0005). The state keeps the original's record layouts as bytes (record_table.hpp), so a battle can be
// compared with the original byte for byte; the rules of a single shot, damage, shields and ground fights are the
// combat rules of combat.hpp, bound to this state. The model this follows is original/tools/tactical_model.py and
// tactical_play.py (checked against the original routine by routine and in whole battles).
//
// Paths the model does not have yet (teleporters, monsters, the ship initiative option, network play, sphere weapons,
// colony damage beyond the first defence loss) are not guessed: they set unsupported() and the battle stops.
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

namespace openmoo2::sim {

inline constexpr int kTacticalGridW = 81, kTacticalGridH = 68;  // grid cells (20 x 20 pixels), x 0..80, y 0..67
inline constexpr int kTacticalTurnList = 0xD2;                  // words of the turn order list
inline constexpr int kTacticalStacks = 300, kTacticalPlayers = 8, kTacticalLeaders = 67;
inline constexpr int kTacticalCampaignShips = 500, kTacticalColonies = 250, kTacticalPlanets = 360;
inline constexpr int kCampaignShipRecord = 0x81;  // colony and planet records: economy.hpp
inline constexpr int kGridEmpty = -1, kGridLegal = 2000;
inline constexpr int kTacticalSides = 15;  // side numbers 0..14 (players 0..7, 8 the extra opponent, monsters)

// Rule values of the tactical battle beyond CombatRules, from the same rule files (combat.* and leaders.* entries).
struct TacticalRules {
    // The four words after the range damage table: the computer player's estimate at range 12 reads the two range
    // tables past their end (bands 9..12 of the damage change; the to-hit change of bands 9..12 is the damage row).
    std::array<std::int32_t, 4> range_tail{};
    std::array<std::int32_t, 9> hit_radius{};     // by hull class: pixels within which a stack reaches a ship
    RuleMatrix<9, 2> hull_tactical{};             // by hull class: structure points, explosion value
    RuleMatrix<5, 25> explosion_front{};          // by explosion kind: blast front radius per frame
    std::array<std::int32_t, 6> shield_tech{};    // technology number of shield type 1..5
    std::array<std::int32_t, 7> drive_tech{};     // technology number of drive 1..6
    std::array<std::int32_t, 6> computer_tech{};  // technology number of computer 1..5
    std::array<std::int32_t, 6> officer_level{};  // experience at which officer level 0..5 starts
    std::int32_t no_famous_leader = 0;            // a leader that never counts as famous

    [[nodiscard]] static Expected<TacticalRules, std::string> from_rule_file(const RuleFile& file);
};

// Width and frame count of the explosion pictures by kind 0..4 (the player's own graphics, read by the caller): the
// blast radius is half the width, and with the effects on the animation runs over the frames (Q8).
struct EffectPicture {
    int width = 0;
    int frames = 0;
};
using EffectPictures = std::array<EffectPicture, 5>;

// Rule options of the tactical battle (ADR 0006; off = the original 1.31 behaviour, docs/re/original-bugs.md Q8, Q9).
struct TacticalOptions {
    // fix.combat.explosion_draws: the shaking of ships near an explosion and the small explosion's sound pick draw
    // nothing from the game's random stream, and the exploding ship is gone before its blast hits (as at the end of
    // the animation), so the battle depends neither on the effects setting nor on the picture frame counts.
    bool explosion_draws = false;
    // fix.combat.screen_independent_rules: the rules are those of the played game with the effects on (weapon arcs,
    // explosions, the retreat flight) whatever the effects setting, and the view snap no longer fills the move grid:
    // the grid is filled again after every destroyed ship instead.
    bool screen_independent_rules = false;
};
[[nodiscard]] TacticalOptions tactical_options_from(const std::vector<std::string>& enabled);

// The state of one battle: the original's globals and tables as far as the battle reads or writes them. The combat
// part (ship, stack, player and leader records, campaign ships, colonies, sides, ordnance, random state) is the
// CombatState the combat rules work on; `combat.ships` has `combat.count` records (slot 0 = the planet slot).
struct TacticalState {
    TacticalState();

    CombatState combat;
    RecordTable planets;  // planet records (only the battle's planet is read)
    std::array<std::int16_t, static_cast<std::size_t>(kTacticalGridW) * kTacticalGridH> grid{};  // x * 68 + y
    std::array<std::int16_t, kTacticalTurnList> turn_list{};  // ship slots, -1 done / departed, -10 the end
    std::array<std::uint8_t, kTacticalSides> side_mode{};     // per side: 0..3, 0xff retreat
    std::array<std::int16_t, kTacticalSides> end_flags{};     // per side: its turn has ended

    int round = 0;       // round counter
    int current = 0;     // the ship whose turn it is
    int turn_ptr = 0;    // position in the turn order list
    int fleet_aim = -1;  // the fleet's target this turn
    int view_x = 0;      // top-left cell of the 32 x 18 view
    int view_y = 0;
    std::array<int, 6> layer{};  // screen layer offsets moved by the view (screen only, kept for comparisons)
    int initiative = 0;          // ship initiative option (its round loop is not modelled)
    int effects = 0;             // 1 = the combat effects are drawn (the played game)
    int fast_forward = 0;
    int network = 0;
    int super_fast = 0;  // flight step 12 instead of 2
    int grid_ships = 0;  // 1 = the grid holds the ships
    int ai_retreat = 0;  // 1 = computer players may retreat
    int n_players = 0;
    int auto_attacker = 0;  // AUTO of the two sides
    int auto_defender = 0;
    int side_auto = 0;     // AUTO of the current ship's side
    int computer_off = 0;  // 1 = ships are not played by the computer
    int impact_test = 0;   // the missile impact test of a move is on
    int move_c2 = 0;       // words of the move and fire routines (state of the screen loop the rules keep)
    int step_word = 0;
    int saved_cc = 0;
    int scan = 0;
    int boarding = 0;
    int taken = 0;
    int fire_word = 0;
    int moving = -1;
    int moved_word = 0;
    int refresh = 0;
    int order_snap = 0;
    int fired = 0;
    int stardate = 0;
    int bio_hit = 0;  // planet hit words (biological weapons and colony reports)
    int bio_flag = 0;
    int bio_count = 0;
    int bomb_flag = 0;
};

// The named scalar values of a state (for the text format and comparisons); the random state is "rng".
struct TacticalValue {
    std::string_view name;
    int TacticalState::* field = nullptr;  // either a TacticalState field ...
    int CombatState::* combat = nullptr;   // ... or a CombatState field
};
[[nodiscard]] const std::vector<TacticalValue>& tactical_values();

class TacticalBattle {
public:
    TacticalBattle(TacticalState& state, const CombatRules& rules, const TacticalRules& tactical,
                   EffectPictures pictures = {}, TacticalOptions options = {});
    TacticalBattle(const TacticalBattle&) = delete;  // the combat hooks refer to this object
    TacticalBattle& operator=(const TacticalBattle&) = delete;

    struct Outcome {
        int result = 0;  // 1 the attacker won, -1 the defender, 666 nobody left, 0 not ended
        int rounds = 0;
    };
    // The round loop with AUTO for both sides (at most max_rounds rounds); stops early when unsupported() is set.
    Outcome play(int max_rounds = 100);
    // One round of the loop (speeds and bonuses, the side turns, lasting damage, vortex, end of round); returns the
    // winner check after it.
    int play_round();
    // A side's turn (phase 0, or 1: only ships with special 34 act).
    void side_turn(int side, int phase);
    // The turn order: selects the next ship that may act; 1 when none is left or the battle is over.
    int next_ship();
    // The computer player's turn of the current ship.
    void ai_ship_turn();
    void end_of_round();
    [[nodiscard]] int winner() const;

    // ---- geometry and ranges ----
    [[nodiscard]] static int angle(int dx, int dy) noexcept;
    [[nodiscard]] std::pair<int, int> center_offsets(int i) const;
    [[nodiscard]] int bearing(int a, int t) const;
    [[nodiscard]] int bearing_xy(int i, int px, int py) const;
    [[nodiscard]] static int arc_of_bearing(int b) noexcept;
    [[nodiscard]] static int facing16(int x1, int y1, int x2, int y2) noexcept;
    [[nodiscard]] int range_to_ship(int a, int t) const;
    [[nodiscard]] int range_to_xy(int i, int px, int py) const;
    [[nodiscard]] int range_to_stack(int i, int k) const;
    [[nodiscard]] int move_cost(int i, int x, int y) const;
    [[nodiscard]] static std::pair<int, int> interpolate(int cx, int cy, int sx, int sy, int ex, int ey,
                                                         int step) noexcept;
    [[nodiscard]] static int turn_direction(int facing, int target) noexcept;

    // ---- ship state and the computer player's estimates ----
    [[nodiscard]] int total_hits(int i) const;
    [[nodiscard]] int colony_defences() const;
    [[nodiscard]] int best_armour(int owner) const;
    [[nodiscard]] int best_ship_shield(int owner) const;
    [[nodiscard]] static int actual_expected_damage(int dmin, int dmax, int threshold, int diff, int shield) noexcept;
    [[nodiscard]] int expected_slot_damage(int a, int k, int t, int is_stack, int rng);
    [[nodiscard]] int target_value(int a, int t, int with_range);
    [[nodiscard]] int side_mode(int side);
    [[nodiscard]] int retreat_check(int side);
    [[nodiscard]] int role(int a, int t);
    [[nodiscard]] int fire_target(int a, int prev);
    void fill_grid(int ship);
    [[nodiscard]] int grid(int x, int y) const;

    [[nodiscard]] Combat& combat() noexcept { return c_; }
    [[nodiscard]] TacticalState& state() noexcept { return s_; }
    // Out-of-range reads and divisions by zero met (the original would read other memory or fault).
    [[nodiscard]] std::uint32_t faults() const noexcept;
    // Empty, or the first path that is not modelled (the battle stops there).
    [[nodiscard]] const std::string& unsupported() const noexcept { return unsupported_; }

private:
    friend class TacticalTestAccess;
    // shorthands on the state
    [[nodiscard]] RecordTable& ships() noexcept { return s_.combat.ships; }
    [[nodiscard]] const RecordTable& ships() const noexcept { return s_.combat.ships; }
    [[nodiscard]] RecordTable& stacks() noexcept { return s_.combat.stacks; }
    [[nodiscard]] const RecordTable& stacks() const noexcept { return s_.combat.stacks; }
    [[nodiscard]] int count() const noexcept { return s_.combat.count; }
    [[nodiscard]] int rnd(int n) { return static_cast<int>(s_.combat.rng.rnd(static_cast<std::uint32_t>(n))); }
    void set_grid(int x, int y, int v);
    void unsupported(std::string_view what);
    [[nodiscard]] bool stopped() const noexcept { return !unsupported_.empty(); }
    [[nodiscard]] int range_word(int k) const;  // the two range tables and the words after them as one array
    [[nodiscard]] int table_word(const std::int32_t* table, std::size_t n, int index) const;
    [[nodiscard]] int ordnance(int owner) const;
    [[nodiscard]] int turn_entry(int k) const;
    void set_turn_entry(int k, int v);
    [[nodiscard]] int w_kind(int w) const;
    [[nodiscard]] int w_flags(int w) const;
    [[nodiscard]] int w_dmin(int w) const;
    [[nodiscard]] int w_dmax(int w) const;
    [[nodiscard]] int shield_level(int type) const;
    [[nodiscard]] int armour_bonus(int type) const;
    [[nodiscard]] int planet_size() const;
    [[nodiscard]] bool known(int player, int tech) const;
    [[nodiscard]] int other_side(int side) const;
    [[nodiscard]] int flag48(int i, int bit) const;
    void set_flag48(int i, int bit);
    [[nodiscard]] std::array<int, 4> near_cell(int i) const;
    // rule switches: the effects as the rules see them (Q9) and as the screen sees them
    [[nodiscard]] bool effects_on() const;
    [[nodiscard]] bool rules_effects() const;
    [[nodiscard]] int arc_mask_effects() const;

    // estimates (tactical_ai.cpp)
    [[nodiscard]] int expected_beam_damage(int a, int k, int t, int units, int rng, int is_stack);
    [[nodiscard]] int expected_stack_damage(int t, int w, int units, int mods, int owner);
    [[nodiscard]] int expected_special(int a, int t, int w, int units, int r, int is_stack);
    [[nodiscard]] int weapon_in_range(int k, int i, int t, int flag, int rng) const;
    [[nodiscard]] int target_legal(int weapon, int mods, int t, int flag) const;
    [[nodiscard]] int can_fire_at_stacks(int weapon, int mods) const;
    [[nodiscard]] int overkill(int t);
    [[nodiscard]] int being_captured(int i) const;
    [[nodiscard]] int pick_ship_target(int a);
    [[nodiscard]] int choose_target(int a);
    [[nodiscard]] int dissipator_present(int side) const;
    [[nodiscard]] int beam_strength(int side) const;
    [[nodiscard]] int long_beam_strength(int side) const;
    [[nodiscard]] std::pair<int, int> stack_strength(int side);
    [[nodiscard]] int avg_kills(int e, int c, int n, int w, int& left, int k);
    [[nodiscard]] int stack_damage_value(int w, int owner) const;
    [[nodiscard]] int will_damage(int i, int k) const;
    [[nodiscard]] int stack_target_value(int a, int k, int with_range);
    [[nodiscard]] std::pair<int, int> ship_fire_target(int a, int prev);
    [[nodiscard]] std::pair<int, int> stack_fire_target(int a);
    void legal_moves(int ship, int points, int flag);
    [[nodiscard]] int ai_move(int ship, int target);

    // ship actions (tactical_play.cpp)
    [[nodiscard]] int officer_level(int officer) const;
    [[nodiscard]] int on_screen(int x, int y) const;
    [[nodiscard]] int completely_on_screen(int i) const;
    [[nodiscard]] int partly_on_screen(int i) const;
    void snap_view(int x, int y);
    int fire_ship(int i, int dx, int dy, int t, int x, int y, int flag);
    void pre_weapon_specials(int i, int t, int flag);
    void retarget_missiles_at(int i);
    void kill_missile(int m);
    void retarget_missile(int m);
    int move_missile(int m, int x, int y, int step);
    void destroy_ship(int i, int x, int y, int how);
    void destroy_fx(int i, int x, int y, int how);
    [[nodiscard]] int explosion_shots(int i) const;
    void sphere_fx(int a, int x, int y, int kind, int shots);
    void end_held_effects(int i);
    void retreat_ship(int i);
    [[nodiscard]] int out_of_ammo(int i);
    int stasis_count(int side);
    void release_smallest(int owner);
    [[nodiscard]] int turn_cost(int i) const;
    std::vector<int> stacks_follow(int i, int cx, int cy, int base_step);
    void rotate(int i, int facing, int px, int py);
    void turn_to_face(int i, int x, int y);
    int move_ship(int i, int x, int y);
    void turn_start(int i);
    [[nodiscard]] int max_defence_range(int i);
    void overwatch(int mover, int x1, int y1, int x2, int y2);
    std::pair<int, int> planet_damage(int dmg, int mods, int wflags);
    int planet_salvo(int a, int slot);
    [[nodiscard]] int board_kind(int a, int t);
    [[nodiscard]] std::pair<int, int> boarding_strengths(int a_player, int a_count, int a_bonus, int b_player,
                                                         int b_count, int b_bonus) const;
    void ai_board(int a, int t, int kind);
    void take_ship(int t, int x, int y);
    [[nodiscard]] int engineer_bonus(int side) const;
    void repair_all();
    void repair_ship(int i, int pct);
    [[nodiscard]] int self_destruct(int i);
    void move_stacks(int side);
    // missile, torpedo and fighter stacks of the played game (docs/re/tactical-ai.md 14)
    [[nodiscard]] int target_alive(int m) const;
    void launch_missile(int a, int t, int k, int flag);
    void launch_fx(int m, int x, int y, int flag);
    void resolve_stack(int m, int x, int y);
    void fighter_attack(int m, int t, int x, int y, int facing);
    void point_defence(int i, int x, int y, int m);
    [[nodiscard]] int launched_fighters(int i) const;
    [[nodiscard]] int legal_square(int ship, int x, int y, int ex, int ey) const;
    struct SavedStack {
        int x = 0, y = 0, flight = 0;
        bool saved = false;
    };
    int follow_saved(int i, int cx, int cy, int base, std::vector<SavedStack>& saved);
    void restore_saved(const std::vector<SavedStack>& saved);
    std::pair<int, int> rotate_until_impact(int i, int f);
    struct Impact {
        int stopped = 0, x = 0, y = 0, facing = 0;
    };
    Impact impact_test(int i, int ex, int ey);

    TacticalState& s_;
    const CombatRules& r_;
    const TacticalRules& t_;
    EffectPictures pictures_;
    TacticalOptions options_;
    Combat c_;
    std::string unsupported_;
    mutable std::uint32_t faults_ = 0;
};

// ---- the text form of a battle state (docs/tools/tactical-state.md) ----

// A state file: the state plus the effect pictures it was captured with (the player's data; optional).
struct TacticalFile {
    TacticalState state;
    EffectPictures pictures{};
};
[[nodiscard]] Expected<TacticalFile, std::string> parse_tactical_state(std::string_view text);
[[nodiscard]] std::string format_tactical_state(const TacticalState& state, const EffectPictures& pictures = {});
// The first difference between two states ("" when equal): a value, an array element or a record byte.
[[nodiscard]] std::string compare_tactical_states(const TacticalState& got, const TacticalState& want);

}  // namespace openmoo2::sim
