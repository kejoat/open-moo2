// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Ship design of 1.31 (docs/re/ship-design.md, issue #148): the cost and space of every component (miniaturization by
// the researched successor technologies, weapon modifiers and arcs, hull space, the government discount), the design
// template of the design screen, the six design slots of a player, the strategic designs, structure points, the
// automatic equipment refresh and the AI's design routine. Pure integer code in the original's arithmetic and order
// (`/` is C division, truncating toward zero), no I/O and no clock (ADR 0005). The state is the original's record
// layout as bytes (record_table.hpp: players, ships, one design record, one 0x125-byte template), so every field can be
// compared with the model (original/tools/ship_design.py, ship_design_ai.py) byte for byte. Rule values come from
// design.rules and research.rules (design_rules.hpp). Texts are never in the rules: the hull names of the strategic
// designs and of the largest AI design are passed in by the caller from the player's own data.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/kept16.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

inline constexpr int kDesignPlayerRecord = 0xEA9;
inline constexpr int kDesignRecord = 99;       // bytes of one design slot
inline constexpr int kDesignTemplate = 0x125;  // bytes of the design screen's working copy
inline constexpr int kDesignShipRecord = 0x81;

// `no_design_global` of the AI's design routine that asks for the scout of a new game.
inline constexpr int kScoutDesign = -1000;

// The player and ship records the design routines work on.
struct DesignState {
    RecordTable players{};  // one record of kDesignPlayerRecord bytes per empire
    RecordTable ships{};    // ship records of kDesignShipRecord bytes
    int num_ships = 0;
    int num_players = 8;
    int current = 0;     // the current player of the cost routines
    int speed_flag = 0;  // the global that adds 5 to the combat speed with the speed special
    int stardate = 35000;
    int tactical_off = 1;  // the "Tactical Combat off" switch: strategic designs
    Rng rng{};
    // The player's ship name list (SHIPNAME entry 0: 48 names per race, hull class k of a race at 8 k + picture mod 8);
    // the AI's design routine names its designs from it. Null or short: the design keeps an empty name.
    const std::vector<std::string>* ship_names = nullptr;
    // The name of the scout of a new game (KENTEXT1 message 4 of the player's data).
    std::string scout_name{};
    // The kind of ship the AI's design routine shall make (0..6), without its draw; -1 = as the original draws it.
    int asked_kind = -1;
    // Globals the design screen shows after a recalculation.
    int weapons_flag = 0;
    int specials_flag = 0;
    std::uint32_t space_left = 0;
    std::uint32_t cost_shown = 0;
};

// A weapon slot header the AI writes: id, arc, modifier word, ammunition.
struct DesignHeader {
    int id = 0;
    int arc = 0;
    int mods = 0;
    int ammo = 0;
};

// Three beam weapons the AI chose, with their modifiers and arcs.
struct BeamChoice {
    std::array<int, 3> id{};
    std::array<int, 3> mods{};
    std::array<int, 3> arc{};
};

// The design routines on one DesignState. `p` = player, `hull` = hull class 0..5, `t` = a design template.
class ShipDesign {
public:
    // Both references must outlive the object.
    ShipDesign(const DesignRules& rules, DesignState& state);

    // Reads that left the tables (a rule index outside its table, a division by zero, an unterminated name): the result
    // is 0 and the count goes up; a parity run must end with 0.
    [[nodiscard]] std::uint32_t faults() const noexcept { return faults_; }

    // ---- miniaturization ----
    // Researched successors of a technology (the level), its category (which space table) and the shrunk values.
    [[nodiscard]] std::int64_t mini_level(int p, int tech) const;
    [[nodiscard]] std::int64_t tech_level(int p, int tech) const;
    [[nodiscard]] int mini_category(int tech) const;
    [[nodiscard]] static std::int64_t cost_given_m(std::int64_t v, std::int64_t level) noexcept;
    [[nodiscard]] static std::int64_t space_given_m(std::int64_t v, std::int64_t level, int cat) noexcept;

    // ---- weapons ----
    // Extra cost and space of ammunition, of modifiers (special and regular, percent pairs cost/space) and arcs.
    [[nodiscard]] static int ammo_add(int ammo) noexcept;
    [[nodiscard]] static int lowest_bit(int mask, int limit = 15) noexcept;
    [[nodiscard]] std::pair<int, int> special_mods(int mods) const;
    [[nodiscard]] std::pair<int, int> regular_mods(int mods) const;
    [[nodiscard]] static int arc_bonus(int kind, int arc) noexcept;
    [[nodiscard]] std::int64_t weapon_cost(int wid, int count, int arc, int ammo, int mods) const;
    [[nodiscard]] std::int64_t weapon_space(int p, int wid, int count, int arc, int ammo, int mods) const;
    // 0x6D1B4: the space of one weapon before miniaturization (the combat records' internal hit points read it)
    [[nodiscard]] std::int64_t weapon_space_no_mini(int wid, int arc, int ammo, int mods) const;

    // ---- the template (record 0 of a 0x125-byte table) ----
    // Fuel cell, hull space and the government's discount; then the template's parts, totals and speed.
    // `cost_of_design` builds the template of a design record; `update_player_design` writes a template back into a
    // slot.
    [[nodiscard]] int best_fuel(int p) const;
    [[nodiscard]] std::int64_t hull_space(int hull) const;
    [[nodiscard]] std::int64_t govt_discount(int p, std::int64_t v) const;
    void template_costs(int p, RecordTable& t) const;
    void template_space(int p, RecordTable& t) const;
    [[nodiscard]] std::int64_t total_cost(const RecordTable& t) const;
    [[nodiscard]] static std::int64_t total_space_used(const RecordTable& t);
    [[nodiscard]] std::int64_t base_speed(const RecordTable& t) const;
    [[nodiscard]] static bool has_special(const RecordTable& t, int sid);
    void update_calculated(int p, RecordTable& t);
    [[nodiscard]] RecordTable design_template(int p, const RecordTable& design);
    [[nodiscard]] std::int64_t cost_of_design(int p, const RecordTable& design, RecordTable* tmpl = nullptr);
    [[nodiscard]] std::int64_t ftl_speed(int p, int drive) const;
    [[nodiscard]] std::int64_t design_speed(const RecordTable& t) const;
    [[nodiscard]] RecordTable initial_template(int p, int slot);
    void update_player_design(int p, int slot, RecordTable& t);

    // ---- the best component of a player (the tech lookups) ----
    [[nodiscard]] int look_missile(int p) const;
    [[nodiscard]] int look_beam(int p) const;
    [[nodiscard]] int look_bomb(int p) const;
    [[nodiscard]] int look_shield(int p) const;
    [[nodiscard]] int look_drive(int p) const;
    [[nodiscard]] int look_computer(int p) const;
    [[nodiscard]] int look_armour(int p) const;
    [[nodiscard]] int look_hull_special(int p, int hull) const;

    // ---- strategic designs ----
    // The designs the game builds itself with Tactical Combat off; `col` = the weapon column of the hull table.
    [[nodiscard]] int best_special(int p, int kinds, bool skip22 = false) const;
    [[nodiscard]] int best_shield_special(int p) const;
    [[nodiscard]] std::int64_t strat_count(int p, int hull, int col) const;
    void strategic_weapons(RecordTable& d, int p, int hull) const;
    [[nodiscard]] std::int64_t strategic_design_cost(int p, int hull) const;
    void auto_strategic_design(int p, int slot, const std::vector<std::string>& hull_names);
    // The same into a record; the slot keeps what it has.
    void strategic_design(RecordTable& d, int p, int hull, const std::vector<std::string>& hull_names) const;
    void update_strategic_designs(int p, const std::vector<std::string>& hull_names);
    void update_strategic_ship(int ship);

    // ---- structure points ----
    // Hit points of a hull with its armour, tripled by the heavy armour system.
    [[nodiscard]] std::int64_t design_structure(const RecordTable& design, int tactical_off) const;
    [[nodiscard]] std::int64_t hull_structure(int hull, int flag, int p) const;
    [[nodiscard]] std::int64_t ship_armour_hits(int ship) const;

    // ---- automatic equipment ----
    // New armour and drive go into the designs and into ships in refit or under construction.
    void refresh_player_designs(int p);
    // Only the price of each of the six slots, as the rules of now give it for this empire's own technologies: nothing
    // else of a slot changes and nothing is drawn. For rules that change in a running game (#1982).
    void reprice_designs(int p);
    void refresh_ships_in_production(int p);
    // `ai`: an AI empire runs its own design routine for the five warship classes (with Tactical Combat on).
    void update_player_ship_designs(int p, const std::vector<std::string>& hull_names, bool ai, int difficulty,
                                    int no_design_global);
    // 0x54FBF, the designs of a new game. Tactical Combat off: the six strategic designs, picture hull x 8. On: slot 0
    // is the scout (hull 0), slots 1..4 the hull classes 0..3 for a human of a game below the advanced start,
    // else 1..4; slot 5 is empty for a human and a design of hull class 5 for the others.
    void init_player_ship_designs(int p, const std::vector<std::string>& hull_names, bool advanced_start,
                                  int difficulty);
    void refresh_ai_designs(int p, const std::vector<std::string>& hull_names, int difficulty, int no_design_global);

    // ---- the AI's design routine ----
    // Its steps: what is available, the hull and specials, then bombs, fighters, missiles and beams into the space left
    // (`budget`), writing weapon slot `ctr` of the design record `d`.
    [[nodiscard]] bool ai_fighters_available(int p) const;
    [[nodiscard]] bool ai_special_weapons_available(int p) const;
    [[nodiscard]] bool ai_devices_available(int p) const;
    [[nodiscard]] int ai_design_class(int p, int no_design_global);
    [[nodiscard]] bool special_legal(const RecordTable& design, int sid) const;
    [[nodiscard]] int tier_known(int p, int kind) const;
    [[nodiscard]] int rival(int p) const;  // the empire that `p` arms against
    [[nodiscard]] std::int64_t shield_level_of(int q) const;
    [[nodiscard]] std::int64_t shield_space(int p, int shield, int hull) const;
    [[nodiscard]] std::int64_t add_wishes(int p, RecordTable& d, int& ctr, const std::vector<std::pair<int, int>>& list,
                                          std::int64_t budget) const;
    [[nodiscard]] std::int64_t add_theme_specials(int p, RecordTable& d, int& ctr, std::int64_t budget) const;
    [[nodiscard]] std::vector<std::pair<int, int>> wish_list(int n) const;
    [[nodiscard]] std::int64_t add_fighters(int p, RecordTable& d, int& ctr, std::int64_t budget) const;
    [[nodiscard]] int bomb_choice(int p) const;
    [[nodiscard]] std::int64_t add_bombs(int p, RecordTable& d, int& ctr, std::int64_t budget) const;
    [[nodiscard]] std::pair<int, int> missile_choice(int p, int hull, std::int64_t budget, int& ammo,
                                                     int difficulty) const;
    [[nodiscard]] std::int64_t add_missiles(int p, RecordTable& d, int& ctr, std::int64_t budget, int ammo,
                                            int difficulty) const;
    [[nodiscard]] int beam_favourite(int p) const;
    [[nodiscard]] BeamChoice beam_choice(int p, int hull, int difficulty);
    [[nodiscard]] std::int64_t add_beams(int p, RecordTable& d, int& ctr, std::int64_t budget, int code,
                                         int difficulty);
    void ai_design_ship(int p, RecordTable& d, int hull, int no_design_global, int difficulty,
                        const std::vector<std::string>& hull_names);
    [[nodiscard]] bool mod_bit_allowed(int weapon_id, int bit) const;  // weapon_id < 0: no weapon slot selected
    [[nodiscard]] std::int64_t refit_price(int ship_hull, int new_cost, int old_cost) const;
    // The design screen's previews and limits: the space of one weapon with one extra arc / modifier bit (weapon_id <
    // 0: no weapon slot selected, 0), whether the BUILD button exists (hull space >= space used, signed), and whether
    // one more weapon of a slot still fits.
    [[nodiscard]] std::int64_t preview_arc_space(int weapon_id, int bit, int ammo, int mods) const;
    [[nodiscard]] std::int64_t preview_mod_space(int weapon_id, int bit, const std::array<int, 15>& flags, int arc,
                                                 int ammo) const;
    [[nodiscard]] static bool build_button_exists(const RecordTable& t);
    [[nodiscard]] bool count_increment_fits(const RecordTable& t, int slot) const;
    // The AI's late-game refit of one waiting ship: `queue` is the empire's block (count, then 6-byte entries), `stars`
    // the star table, `enroute_human` 10 bytes per star. Returns the number of refitted ships (0 or 1).
    [[nodiscard]] int ai_ship_upgrade_cheat(int p, RecordTable& queue, RecordTable& stars,
                                            const RecordTable& enroute_human, int empire_colonies, int difficulty,
                                            int stardate, int no_design_global,
                                            const std::vector<std::string>& hull_names);

    // Copy of design slot `slot` of player `p` as a one-record table, and the way back.
    [[nodiscard]] RecordTable slot_copy(int p, int slot) const;
    void slot_store(int p, int slot, const RecordTable& d);
    // The helpers every weapon routine of the AI shares.
    static void put_header(RecordTable& d, int c, const DesignHeader& h);
    static void put_counts(RecordTable& d, int c, int n);
    [[nodiscard]] static std::int64_t fill_stack(RecordTable& d, int& ctr, std::int64_t n, int limit,
                                                 const DesignHeader& h);

private:
    // Name writers, the technology state (3 = known), checked table reads (`at`, `cdiv`: 0 and a fault when out of
    // range) and the AI's sorting by technology tier.
    static void put_name(RecordTable& d, const std::string& name);
    void name_from_race_list(int p, RecordTable& d) const;
    // A price or hit points: with stop_sums from 0 to 32767, without it the original's (#1984, kept16.hpp).
    [[nodiscard]] std::int64_t stopped(std::int64_t v) const {
        return r_.stop_sums ? std::clamp<std::int64_t>(v, 0, 32767) : v;
    }
    [[nodiscard]] int state_of(int p, int tech) const { return s_.players.u8(p, 0x117 + tech); }
    [[nodiscard]] bool known(int p, int tech) const { return state_of(p, tech) == 3; }
    [[nodiscard]] int slot_off(int p, int slot) const {
        return p * s_.players.record_size() + 0x326 + kDesignRecord * slot;
    }
    [[nodiscard]] std::int64_t cdiv(std::int64_t a, std::int64_t b) const;
    template <std::size_t R, std::size_t C>
    [[nodiscard]] std::int64_t at(const RuleMatrix<R, C>& m, std::int64_t row, std::int64_t col) const {
        if (row < 0 || row >= static_cast<std::int64_t>(R) || col < 0 || col >= static_cast<std::int64_t>(C)) {
            ++faults_;
            return 0;
        }
        return m[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
    }
    void new_drive(RecordTable& rec, int o, int p, int drive) const;
    [[nodiscard]] std::int64_t hp_of(int hull, int armour) const;
    void sort_by_tier(std::vector<int>& ids, std::vector<int>& tiers) const;
    [[nodiscard]] int tier_of(int tech) const;

    const DesignRules& r_;
    DesignState& s_;
    std::array<int, 212> types_{};
    mutable std::uint32_t faults_ = 0;
};

}  // namespace openmoo2::sim
