// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tactical battle with AUTO of 1.31 (docs/re/tactical-ai.md, issue #187): the round loop, a side's turn, the turn
// order, the computer player's ship turn (targets, roles, moves, fire targets, boarding, self-destruct), the ship
// actions of the played game (fire loop with arcs, flight with point defence, turning, the view and its snap,
// destruction and explosions, repairs, retreat) and the orders of a human ship turn (TacticalOrder,
// docs/re/tactical-ai.md section 15). A battle runs in steps (step()): it stops when a human ship waits for orders and
// goes on with order().
//
// Pure integer code in the original's arithmetic and order (16-bit fields wrap, `/` truncates toward zero), no I/O, no
// clock (ADR 0005). The state keeps the original's record layouts as bytes (record_table.hpp), so a battle can be
// compared with the original byte for byte; the rules of a single shot, damage, shields and ground fights are the
// combat rules of combat.hpp, bound to this state. The model this follows is original/tools/tactical_model.py and
// tactical_play.py (checked against the original routine by routine and in whole battles).
//
// Paths the port does not have (network play, values the original leaves undefined) are not guessed: they set
// unsupported() and the battle stops.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/bomb_record.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/sim/tactical_rules.hpp"

namespace openmoo2::sim {

// Size of the battle map and of the state's lists.
inline constexpr int kTacticalGridW = 81, kTacticalGridH = 68;  // grid cells (20 x 20 pixels), x 0..80, y 0..67
inline constexpr int kTacticalTurnList = 0xD2;                  // words of the turn order list
inline constexpr int kTurnListDone = -1, kTurnListEnd = -10;    // entries: that ship is done; the end of the list
inline constexpr int kTacticalStacks = 300, kTacticalPlayers = 8, kTacticalLeaders = 67;
inline constexpr int kTacticalCampaignShips = 500, kTacticalColonies = 250, kTacticalPlanets = 360;
inline constexpr int kCampaignShipRecord = 0x81;  // colony and planet records: economy.hpp
inline constexpr int kGridEmpty = -1, kGridLegal = 2000;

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
    int initiative = 0;          // ship initiative option: the ships of both sides act in one turn order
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
    // BattleFight::refuge, for opt.combat.auto_may_retreat (no word of the original, in no file).
    std::array<bool, 2> refuge{};
    // fix.combat.battle_signs for the screen: what it draws from this state (no word of the original, in no file).
    bool true_signs = false;
};

// A named number of the state.
// The named scalar values of a state (for the text format and comparisons); the random state is "rng".
struct TacticalValue {
    std::string_view name;
    int TacticalState::* field = nullptr;  // either a TacticalState field ...
    int CombatState::* combat = nullptr;   // ... or a CombatState field
};
[[nodiscard]] const std::vector<TacticalValue>& tactical_values();

// An order of the human player for the ship whose turn it is (docs/re/tactical-ai.md section 15). The screen only
// issues these; every rule (who may do what, what it costs) is checked by TacticalBattle::order.
struct TacticalOrder {
    enum class Kind : std::uint8_t {
        done,            // the ship's turn is over
        wait,            // the next ship first, this one comes again later
        move,            // fly to the cell (a, b)
        turn,            // turn towards the cell (a, b)
        fire_ship,       // fire the slots that are on at record a
        fire_stack,      // fire the slots that are on at missile / fighter stack a
        select,          // own ship a acts now (also one that was done)
        weapon_state,    // weapon slot a: on -> held once -> off -> on (which "off": TacticalOptions::defence_off)
        retreat,         // the ship leaves at the start of its next turn
        auto_play,       // AUTO of the ship's side on / off
        end_turn,        // the side's turn is over for all its ships
        scan_mode,       // the next click scans a ship (a word of the battle: it changes the move grid)
        board_mode,      // the next click boards a ship (the same)
        raid,            // b marines raid record a
        capture,         // b marines try to take record a
        release_stasis,  // let record a out of stasis
        self_destruct,   // blow the ship up
        ignore_impact,   // the missile impact warning: the next move goes all the way
        look,            // centre the view on the cell (a, b) (a click on the radar); the view is a word of the battle
        scroll,          // move the view by (a, b) cells (the pointer at the screen's edge, at most 3 a pass)
    };
    Kind kind = Kind::done;
    int a = 0;
    int b = 0;
    friend bool operator==(const TacticalOrder&, const TacticalOrder&) = default;
};
// The order's word in the text form.
[[nodiscard]] std::string_view tactical_order_name(TacticalOrder::Kind kind) noexcept;
// One line of text ("move 30 34"); parsing the line gives the order again.
[[nodiscard]] std::string format_tactical_order(const TacticalOrder& order);
[[nodiscard]] Expected<TacticalOrder, std::string> parse_tactical_order(std::string_view text);

// Why an order was refused: no ship, weapon or map word has changed then.
enum class TacticalRefusal : std::uint8_t {
    none,
    not_waiting,           // no human ship is waiting for orders
    wrong_mode,            // a map click of another mode: boarding needs the boarding mode, the others need no mode
    bad_target,            // no such record, stack, slot or cell
    cell_not_legal,        // the ship cannot fly there
    own_ship,              // fire at an own ship
    fixed_order,           // another own ship while the initiative option fixes the turn order
    target_in_stasis,      // fire at a ship in stasis (the original asks whether to release it)
    target_cloaked,        // fire at a cloaked ship
    retreat_blocked,       // an enemy device blocks the retreat
    no_drive,              // a base cannot retreat
    no_speed,              // the ship cannot move: no retreat
    already_retreating,    // the order was given before
    board_monster,         // monsters cannot be boarded
    board_planet,          // the planet slot cannot be boarded
    board_own_ship,        // the target is an own ship
    board_captured,        // the own ship was taken this battle
    board_range,           // too far away
    board_moving,          // the target still moves
    board_no_marines,      // no marines left
    board_shield,          // the facing shield is up (transporter)
    board_hard_shield,     // the shield of the target stops the transporter
    board_already,         // the ship has boarded this turn: no boarding mode
    board_count,           // more marines than the ship may send
    planet_self_destruct,  // the planet slot cannot blow itself up
    // Only with the switches of docs/re/original-bugs.md 2.6; the original lets the player board both.
    board_hidden,  // the target is out of sight
    board_frozen   // the target is frozen
};
// The original shows a message for this reason (the others are clicks that do nothing).
[[nodiscard]] bool tactical_refusal_shown(TacticalRefusal refusal) noexcept;

// Bomb and biological hits that strike the colony during the battle (0xDD2F2, ColonyLoss::apply_bomb_hits) on the
// battle's own tables; the record (BombRecord, sim/colony_attack.hpp) says what they destroyed.
using ColonyHits = std::function<void(TacticalState& state, BombRecord& record)>;

// What one shot of a weapon would do, before shields and what else the target has against it. No random number is
// drawn.
struct ShotForecast {
    int chance = -1;  // percent of the shots that hit; -1 = not told (no target, or a weapon that does not roll here)
    int low = 0;      // damage of one shot; both 0 = not a weapon with a damage of its own
    int high = 0;
    int shots = 1;  // shots of one mount
    [[nodiscard]] bool damages() const noexcept { return high > 0; }
    friend bool operator==(const ShotForecast&, const ShotForecast&) = default;
};

// One battle on a state the caller keeps: runs the turns and takes the orders.
// The facing stack `stack` is drawn with: the stored one, and with fix.combat.battle_signs the way to its target when
// the stored one is off by more than a step (its target jumped, or it has a new one). `stacks`: the table the stack is
// drawn from, which can be an older one than the state's.
[[nodiscard]] int stack_facing_shown(const TacticalState& state, const RecordTable& stacks, int stack);

// Which of the pictures 0, 1, 2 ... are shown at the pace between the normal and the fast animations, where the fast
// ones show every `every`-th: half as many are left out (3 of 4 stay for 2, 2 of 3 for 3). Of the small steps of a
// flight (6) every second one stays, so that the ship moves evenly.
[[nodiscard]] constexpr bool shown_at_half_pace(int n, int every) noexcept {
    return every == 6 ? n % 2 == 1 : n * (every + 1) % (2 * every) <= every;
}

class TacticalBattle {
public:
    TacticalBattle(TacticalState& state, const CombatRules& rules, const TacticalRules& tactical,
                   EffectPictures pictures, TacticalOptions options);
    TacticalBattle(const TacticalBattle&) = delete;  // the combat hooks refer to this object
    TacticalBattle& operator=(const TacticalBattle&) = delete;

    // How a battle played with AUTO ended.
    struct Outcome {
        int result = 0;  // 1 the attacker won, -1 the defender, 666 nobody left, 0 not ended
        int rounds = 0;
    };
    // The round loop with AUTO for both sides (at most max_rounds rounds); stops early when unsupported() is set.
    Outcome play(int max_rounds = 100);
    // One round of the loop (speeds and bonuses, the side turns, lasting damage, vortex, end of round); returns the
    // winner check after it. Both sides are played by the computer: a human ship without AUTO stops the battle.
    int play_round();

    // The battle in steps, for the screen and for human orders.
    enum class Step : std::uint8_t {
        acted,      // the computer played a ship, a ship that cannot act was skipped or a side's turn began or ended
        waiting,    // a human ship waits for order(); nothing was done
        round_over  // the round has ended: winner() says whether the battle has
    };
    Step step();
    // True when step() would answer `waiting`.
    [[nodiscard]] bool waiting() const;
    // Carries out an order for the waiting ship.
    TacticalRefusal order(const TacticalOrder& order);
    // Whether the order would be carried out (the same checks).
    [[nodiscard]] TacticalRefusal order_check(const TacticalOrder& order) const;
    // AUTO off for a side while the computer plays it (the original polls the button during the ship turns).
    void stop_auto(int side);
    // The winner check of the last round that ended (taken before the round counter goes up, as the original does).
    [[nodiscard]] int round_result() const noexcept { return round_result_; }
    // The marines the current ship may send at most (half of them, rounded up).
    [[nodiscard]] int boarders_max() const;
    // Whether weapon slot k of the current ship is on, bears on the target (a record, or a stack) and reaches it: the
    // weapon list lights the slots that would fire at what is under the pointer.
    [[nodiscard]] bool slot_bears(int k, int target, bool is_stack) const;
    // The same of any ship, whether the slot is switched on or not.
    [[nodiscard]] bool slot_reaches(int ship, int k, int target, bool is_stack) const;
    // Whether slot k of the current ship would fire now if the target was fired at: the conditions of the fire loop,
    // with what is left to shoot.
    [[nodiscard]] bool slot_would_fire(int k, int target, bool is_stack) const;
    // Whether slot k of the current ship has ammunition and a shot left in this round, whatever its switch says.
    [[nodiscard]] bool slot_has_shot(int k) const;
    // Whether `ship` would release its stored energy at record `target` when it fires at it, also with every slot off.
    [[nodiscard]] bool energy_would_go(int ship, int target) const;
    // A shot of `ship` with this weapon at a record or stack; `target` -1: the damage at distance 0. A shot that goes
    // round the target counts all four sides, a missile that splits its four parts.
    [[nodiscard]] ShotForecast shot_forecast(int ship, int weapon, int mods, int target, bool is_stack) const;
    // Shield points ship `of` has left on the side towards ship `from`.
    [[nodiscard]] int shield_towards(int of, int from) const;
    // The turn order: selects the next ship that may act; 1 when none is left or the battle is over.
    int next_ship();
    // Whether a ship of another side than `side` still acts in this turn order (only with ship initiative).
    [[nodiscard]] bool others_to_act(int side) const;
    // The computer player's turn of the current ship.
    void ai_ship_turn();
    void end_of_round();
    [[nodiscard]] int winner() const;
    // Who applies the hits on the colony; without it such a hit stops the battle (unsupported()).
    void on_colony_hits(ColonyHits hits) { colony_hits_ = std::move(hits); }
    // Who is told what happens while it happens (the screen's animations); it changes nothing in the battle.
    void on_event(TacticalListener listener) { listener_ = std::move(listener); }
    // Remake (#2427): at the normal speed the listener is not told of half the steps that the fast animations leave
    // out. The rules never ask for it.
    void show_half_pace(bool on) noexcept { half_pace_ = on; }
    [[nodiscard]] bool half_pace() const noexcept { return half_pace_; }
    // The volleys of a bombardment (0x42781): every record fires everything it has at the planet slot, ten times.
    void bombard_planet();

    // ---- geometry and ranges ----
    // Direction and distance calculations, in the original's integer arithmetic.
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
    // Hit points left, colony defences and best armour and shield of an owner.
    [[nodiscard]] int total_hits(int i) const;
    [[nodiscard]] int colony_defences() const;
    [[nodiscard]] int best_armour(int owner) const;
    [[nodiscard]] int best_ship_shield(int owner) const;
    // The computer player's estimates: damage, target worth, retreat, role and fire target.
    // `first`: the smallest throw that can hit (Combat::least_throw).
    [[nodiscard]] static int actual_expected_damage(int dmin, int dmax, int threshold, int diff, int shield,
                                                    int first = 1) noexcept;
    // `here`: rng is how far apart the two are now, not a range the computer thinks about.
    [[nodiscard]] int expected_slot_damage(int a, int k, int t, int is_stack, int rng, bool here = true);
    [[nodiscard]] int target_value(int a, int t, int with_range);
    [[nodiscard]] int side_mode(int side);
    [[nodiscard]] int retreat_check(int side);
    [[nodiscard]] bool held(int i) const;
    // Whether the computer may give the battle up for this side at all: its own empire, or a person's side on AUTO.
    [[nodiscard]] bool may_give_up(int side) const;
    [[nodiscard]] int role(int a, int t);
    [[nodiscard]] int fire_target(int a, int prev);
    // Fills the move grid for a ship; reads a cell.
    void fill_grid(int ship);
    [[nodiscard]] int grid(int x, int y) const;

    [[nodiscard]] Combat& combat() noexcept { return c_; }
    [[nodiscard]] TacticalState& state() noexcept { return s_; }
    // Out-of-range reads and divisions by zero met (the original would read other memory or fault).
    [[nodiscard]] std::uint32_t faults() const noexcept;
    // Empty, or the first path that is not modelled (the battle stops there).
    [[nodiscard]] const std::string& unsupported() const noexcept { return unsupported_; }
    [[nodiscard]] const TacticalOptions& options() const noexcept { return options_; }

private:
    friend class TacticalTestAccess;
    // shorthands on the state
    // Shorthands on the state.
    [[nodiscard]] RecordTable& ships() noexcept { return s_.combat.ships; }
    [[nodiscard]] const RecordTable& ships() const noexcept { return s_.combat.ships; }
    [[nodiscard]] RecordTable& stacks() noexcept { return s_.combat.stacks; }
    [[nodiscard]] const RecordTable& stacks() const noexcept { return s_.combat.stacks; }
    [[nodiscard]] int count() const noexcept { return s_.combat.count; }
    [[nodiscard]] int rnd(int n) { return static_cast<int>(s_.combat.rng.rnd(static_cast<std::uint32_t>(n))); }
    // A grid cell, and the stop at a path that is not modelled.
    void set_grid(int x, int y, int v);
    void unsupported(std::string_view what);
    [[nodiscard]] bool stopped() const noexcept { return !unsupported_.empty(); }
    [[nodiscard]] int range_word(int k) const;  // the two range tables and the words after them as one array
    [[nodiscard]] int table_word(const std::int32_t* table, std::size_t n, int index) const;
    // the steps of a round (tactical_turn.cpp) and the human orders (tactical_order.cpp)
    void round_begin();
    void round_finish();
    // Starts a side's turn (phase 0, or 1: only ships with special 34 act); false when no ship can act. With the
    // initiative option both sides act in it, in falling initiative.
    [[nodiscard]] bool side_begin(int side, int phase);
    void ship_turn();
    void side_finish();
    [[nodiscard]] bool side_has_ship() const;
    [[nodiscard]] bool computer_ship() const;
    [[nodiscard]] bool changed_side() const;
    void after_part();
    void black_holes(int phase);  // of the side counted first (0) or second (1) in a round
    [[nodiscard]] int first_side() const;
    [[nodiscard]] int second_side() const;
    void ship_done();
    void screen_rebuild();
    void human_move(int x, int y);
    void human_select(int ship);
    void scroll_view(int dx, int dy);
    void refresh_after_order(int points_before);
    [[nodiscard]] TacticalRefusal check_board(const TacticalOrder& order) const;
    void human_board(const TacticalOrder& order);
    // Small lookups in the state and the rule tables: specials switched on, ordnance, turn list, weapon columns, shield
    // and armour values, planet, technologies, ship flags and positions.
    [[nodiscard]] bool special_turned_on(int i, int special) const;
    [[nodiscard]] int ordnance(int owner) const;
    [[nodiscard]] int mode_of(int side, int other = 0) const;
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
    // Repairs of movement and boarding (tactical_fixes.cpp), each behind its own option.
    [[nodiscard]] std::optional<bool> blast_reaches(int w, int i, int t, bool is_stack) const;
    [[nodiscard]] bool in_blast_radius(int kind, int source, int target, bool is_stack) const;
    [[nodiscard]] int blast_radius(int kind, bool is_stack) const;
    [[nodiscard]] int planet_cells() const;
    [[nodiscard]] bool jump_reaches(int i, int x, int y) const;
    void release_far_beams(int i);
    [[nodiscard]] bool still_of_use(int i);
    [[nodiscard]] int payable_facing(int i, int facing) const;
    void human_turn(int i, int x, int y);
    // rule switches: the effects as the rules see them (Q9) and as the screen sees them
    [[nodiscard]] bool effects_on() const;
    [[nodiscard]] bool rules_effects() const;
    [[nodiscard]] bool by_hand(int i) const;  // a person steers ship i: its owner is human and not on AUTO
    [[nodiscard]] bool fast_steps() const;
    bool half_pace_ = false;
    [[nodiscard]] bool step_shown(int n, int every) const;
    // Repairs of damage and special weapons (tactical_damage_fixes.cpp).
    [[nodiscard]] bool out_of_reach(int i) const;
    [[nodiscard]] int single_shots(int i) const;
    [[nodiscard]] TacticalRefusal check_board_out_of_battle(int t) const;
    void overwatch_flight(int i, int x, int y, int ex, int ey);
    void while_at(int i, int x, int y, const std::function<void()>& shots);  // ship i at that pixel's cell
    bool in_flight_ = false;  // a stack reaches a flying ship under fix.combat.defence_range_at_moment
    [[nodiscard]] int arc_mask_effects() const;

    // estimates (tactical_ai.cpp)
    [[nodiscard]] int expected_beam_damage(int a, int k, int t, int units, int rng, int is_stack);
    [[nodiscard]] int expected_stack_damage(int t, int w, int units, int mods, int owner, int cells);
    [[nodiscard]] int volley(std::int64_t damage) const;
    [[nodiscard]] std::int64_t favoured(std::int64_t worth, int times) const;
    [[nodiscard]] int expected_special(int a, int t, int w, int units, int r, int is_stack);
    [[nodiscard]] int weapon_in_range(int k, int i, int t, int flag, int rng, bool here = true) const;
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
    // `owner`: whose weapon is asked for (1.31: not always the stack's side), `side`: whose officers strengthen it.
    [[nodiscard]] int stack_damage_value(int w, int owner, int side) const;
    [[nodiscard]] int will_damage(int i, int k) const;
    [[nodiscard]] bool stacks_incoming(int i) const;
    [[nodiscard]] bool sphere_safe(int a, int weapon) const;
    [[nodiscard]] int stack_target_value(int a, int k, int with_range);
    [[nodiscard]] std::pair<int, int> ship_fire_target(int a, int prev);
    [[nodiscard]] std::pair<int, int> stack_fire_target(int a);
    // Which squares can be flown to, and the computer's move towards a target.
    void legal_moves(int ship, int points, int flag);
    [[nodiscard]] int ai_move(int ship, int target);

    // ship actions (tactical_play.cpp)
    void tell(const TacticalEvent& event) const {
        if (listener_) {
            TacticalEvent told = event;
            told.computer = computer_plays_;
            listener_(told, s_);
        }
    }
    // Telling the listener what is shown: the picture, redraws, cloak, special weapons and the energy release.
    void tell_drawn() const;
    void screen_rebuild_shown();     // with the picture that making the screen again always ends with
    void tell_redrawn(int i) const;  // the whole screen is drawn anew after ship `i` is gone
    void tell_cloak(int i, int change, int target = -1) const;
    void tell_device(const DeviceUse& use) const;
    void tell_energy(int a, int t, const ShipDamageResult& done) const;  // stored energy as a volley of its own
    // Officer level; whether a point or ship is in the view; moves the view.
    [[nodiscard]] int officer_level(int officer) const;
    [[nodiscard]] int on_screen(int x, int y) const;
    [[nodiscard]] int completely_on_screen(int i) const;
    [[nodiscard]] int partly_on_screen(int i) const;
    void snap_view(int x, int y);
    // A ship fires at a target or a map position; the returned value says whether it fired.
    int fire_ship(int i, int dx, int dy, int t, int x, int y, int flag);
    // Damage to the colony and its defences, devices before weapons, stacks losing or changing their target.
    void lose_defences(int n);
    int strike_colony(int bombs, int biological);
    void pre_weapon_specials(int i, int t, int flag);
    void retarget_missiles_at(int i);
    void kill_missile(int m);
    void retarget_missile(int m);
    int move_missile(int m, int x, int y, int step);
    // Destruction with its blast, end of held effects, retreat, ammunition and stasis.
    void destroy_ship(int i, int x, int y, int how);
    void destroy_fx(int i, int x, int y, int how);
    [[nodiscard]] int explosion_shots(int i) const;
    void sphere_fx(int a, int x, int y, int kind, int shots);
    void end_held_effects(int i);
    void retreat_ship(int i);
    [[nodiscard]] int out_of_ammo(int i);
    int stasis_count(int side);
    void release_smallest(int owner);
    // Flight: turning cost, stacks that follow, turning, moving and point defence on the way.
    [[nodiscard]] int turn_cost(int i) const;
    std::vector<int> stacks_follow(int i, int cx, int cy, int base_step);
    void rotate(int i, int facing, int px, int py);
    void turn_to_face(int i, int x, int y);
    void turn_to_facing(int i, int f);
    int move_ship(int i, int x, int y);
    void turn_start(int i);
    [[nodiscard]] int max_defence_range(int i);
    void overwatch(int mover, int x1, int y1, int x2, int y2);
    // Planet damage and salvo, boarding and capture, monsters.
    std::pair<int, int> planet_damage(int dmg, int mods, int wflags);
    int planet_salvo(int a, int slot);
    [[nodiscard]] int board_kind(int a, int t);
    [[nodiscard]] std::pair<int, int> boarding_strengths(int a_player, int a_count, int a_bonus, int b_player,
                                                         int b_count, int b_bonus) const;
    void ai_board(int a, int t, int kind);
    void take_ship(int t, int x, int y);
    void turn_list_up();  // a done entry in front of the turn order
    void monster_control(int t);
    // Repairs after the battle, self-destruct and the stacks' turn.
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
    // The missile impact test of a move: saves the stacks, flies them and puts them back.
    struct SavedStack {
        int x = 0, y = 0, flight = 0;
        bool saved = false;
    };
    int follow_saved(int i, int cx, int cy, int base, std::vector<SavedStack>& saved);
    void restore_saved(const std::vector<SavedStack>& saved);
    std::pair<int, int> rotate_until_impact(int i, int f);
    [[nodiscard]] bool stacks_chased() const;                 // a stack flies at another stack
    [[nodiscard]] bool stack_aims_at(int k, int ship) const;  // for who follows a ship that moves
    struct Impact {
        int stopped = 0, x = 0, y = 0, facing = 0;
    };
    Impact impact_test(int i, int ex, int ey);
    // The same two on a copy of the battle, when a stack flies at another one (tactical_fixes.cpp).
    std::pair<int, int> try_turn(int i, int f);
    Impact try_flight(int i, int ex, int ey);

    TacticalState& s_;
    const CombatRules& r_;
    const TacticalRules& t_;
    EffectPictures pictures_;
    TacticalOptions options_;
    bool full_strength_ = false;  // a bombardment in which weapon 0x28 keeps its strength
    Combat c_;
    // Where the round is: the four side turns of a round (first / second side, phase 0 / 1) and the step inside.
    enum class Stage : std::uint8_t { round_start, part_start, ships };
    Stage stage_ = Stage::round_start;
    int part_ = 0;
    int side_ = 0;
    int phase_ = 0;
    int no_ship_ = 0;         // the turn order's answer: 1 = no ship is left
    bool defending_ = false;  // point defence is shooting
    int round_result_ = 0;
    int turns_ = 0;  // ship turns of this side turn (guard against an endless list)
    std::string unsupported_;
    ColonyHits colony_hits_{};
    TacticalListener listener_{};
    bool computer_plays_ = false;  // for the listener: a computer ship plays its turn, or a ship retreats
    bool box_closed_ = false;      // for the listener: a report box was shown in this ship's turn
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
