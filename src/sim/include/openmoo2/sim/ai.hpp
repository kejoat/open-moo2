// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The classic AI's colony planning (docs/re/ai-colonies.md, issue #140): the data pass that fills the tables the
// planners read, the empire needs, the colony building choice (can-build test, weights, weighted draw) and the
// per-empire planner (new-tech queue clearing, freighter top-up, buying outright, jobs). Pure integer code in the
// original's arithmetic and order on the economy state's tables (record_table.hpp); the models are
// original/tools/ai_*.py. The empire building planner asks the ship design routines (ship_design.hpp) for its designs.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/sim/ai_rows.hpp"
#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/checked_table.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/ship_design.hpp"

namespace openmoo2::sim {

// The original's star and planet slots; a larger Remake galaxy (#163) sizes the per-star and per-planet tables with its
// own slot counts (AiData::size_for), so these are only the defaults.
inline constexpr int kAiStarSlots = 72;
inline constexpr int kAiColonyInfo = 7;
inline constexpr int kAiPlanetSlots = 360;
inline constexpr int kAiNeedsBase = 0x19F234, kAiNeedsEnd = 0x19F4B4;

// The tables of the data pass (runtime only, never saved): per colony 7 bytes, per star the planet count and 6 bytes
// per empire, a record per empire, ships en route per star / empire / turn, star range masks. The per-star and
// per-planet tables have one entry per slot of the game's star and planet tables (72 and 360 in the original), those
// per empire one per empire of the game's layout; `rows` knows the places.
struct AiData {
    int star_slots = kAiStarSlots;
    int planet_slots = kAiPlanetSlots;
    int colony_slots = kColonySlotCount;
    AiRows rows{};
    ByteTable colony{std::size_t{kColonySlotCount} * kAiColonyInfo};
    ByteTable star{static_cast<std::size_t>(AiRows{}.star(kAiStarSlots))};
    ByteTable empire{static_cast<std::size_t>(AiRows{}.info(AiRows{}.slots, 0))};
    ByteTable enroute{static_cast<std::size_t>(AiRows{}.turn(kAiStarSlots, 0, 0))};
    ByteTable enroute_human{static_cast<std::size_t>(kAiStarSlots * kAiTurns)};
    WordTable range{static_cast<std::size_t>(kAiStarSlots)};      // bit = empire, inner range
    WordTable range_ext{static_cast<std::size_t>(kAiStarSlots)};  // bit = empire, extended range
    // Worth of every planet to every empire after the neighbourhood correction (the table the planners read; u16 per
    // planet, one row of planet_slots per empire; docs/re/ai-colonies.md 6e / 6g). Empty (all 0) when the planet count
    // is unknown.
    WordTable planet_worth{static_cast<std::size_t>(AiRows{}.at(kAiPlanetSlots, 0))};
    // The base worth before that correction (the original's table 0x17B554; the fleet data pass reads it).
    WordTable planet_base_worth{static_cast<std::size_t>(AiRows{}.at(kAiPlanetSlots, 0))};
    // Sizes the tables for a game with these slot counts of stars, planets, empires and colonies (cleared when they
    // change).
    void size_for(int stars, int planets, int empires, int colonies);
    [[nodiscard]] const std::uint8_t* colony_rec(int c) const;
    // The 6 counters of `player` at `star` (+0..+5 of the record).
    [[nodiscard]] const std::uint8_t* counts(int star, int player) const;
    [[nodiscard]] int empire_s16(int p, int off) const;
    [[nodiscard]] int empire_u8(int p, int off) const { return empire[rows.info(p, off)]; }
    // Whether empire p has met `other` or can reach the same star.
    [[nodiscard]] bool knows(int p, int other) const { return empire[rows.info(p, AiRows::known(other))] != 0; }
    friend bool operator==(const AiData&, const AiData&) = default;
};

// One entry of the colonisable list: a free planet and its worth to the empire.
struct AiFreePlanet {
    int planet = 0;
    std::uint32_t worth = 0;
};

// The needs table (0x19F234..0x19F4B4 of the running game), addressed by those addresses. The empires from 8 on have
// their entries behind it, in a block each.
struct AiNeeds {
    static constexpr int kBlock = 0x4C;
    std::array<std::uint8_t, kAiNeedsEnd - kAiNeedsBase + (wide::kSlots - wide::kOld) * kBlock> m{};
    // Where the entries of empire p begin: ship counts (0x38 bytes: by hull, wanted hull, sums), warship strength (12:
    // all, in service, wanted), transports and spies (2: number, wanted), colony ships (3: number, wanted, under way),
    // wanted freighter groups (1).
    [[nodiscard]] static constexpr int ships(int p) noexcept { return place(0x19F294, 0x38, p, 0); }
    [[nodiscard]] static constexpr int strength(int p) noexcept { return place(0x19F454, 12, p, 0x38); }
    [[nodiscard]] static constexpr int transports(int p) noexcept { return place(0x19F274, 2, p, 0x44); }
    [[nodiscard]] static constexpr int spies(int p) noexcept { return place(0x19F284, 2, p, 0x46); }
    [[nodiscard]] static constexpr int colony_ships(int p) noexcept { return place(0x19F234, 3, p, 0x48); }
    [[nodiscard]] static constexpr int wanted_freight(int p) noexcept { return place(0x19F24C, 1, p, 0x4B); }
    [[nodiscard]] int u8(int a) const;
    void w8(int a, std::int64_t v);
    // A number of ships, spies or freighters: `whole` = it stops at 255 instead of beginning again at 0 (#1792).
    void count8(int a, std::int64_t v, bool whole);
    [[nodiscard]] int i32(int a) const;
    void w32(int a, std::int64_t v);
    void add32(int a, std::int64_t v) { w32(a, static_cast<std::int64_t>(i32(a)) + v); }
    friend bool operator==(const AiNeeds&, const AiNeeds&) = default;

private:
    // Entry p of the original's array at `first`, or the bytes from `in_block` on in the block of an empire from 8 on.
    [[nodiscard]] static constexpr int place(int first, int size, int p, int in_block) noexcept {
        const bool old = p < wide::kOld;  // not an empire code: the places of the original record
        return old ? first + size * p : kAiNeedsEnd + (p - wide::kOld) * kBlock + in_block;
    }
};

// One colony's working entry of the planner (the original's 13 bytes; the two worth values are signed 16-bit).
struct AiEntry {
    int c = 0;
    int farm_fixed = 0, work_fixed = 0, fixed = 0, first = 0, end = 0, limit = 0, poll = 0;
    int hi = 0, lo = 0, flag = 0;
};

// What the ship strength rating and the empire building planner read besides the economy tables: the design rules
// and crew table, the texts of the hull classes and the two support ships (from the player's data, never in the rules)
// and the globals of the original.
struct AiDesignEnv {
    const DesignRules* design = nullptr;
    const RuleMatrix<5, 4>* crew = nullptr;  // by crew level: experience, attack, defence, boarding column
    std::vector<std::string> hull_names{};   // texts of the hull classes (the design routine copies class 5's)
    std::string colony_ship_name{};
    std::string transport_name{};
    std::string outpost_ship_name{};
    std::string ship_name_format{};  // the ship name option's formats (printf: %s name, %d counter)
    std::string ship_name_format_short{};
    const std::vector<std::string>* ship_names = nullptr;  // the ship name list the AI's designs are named from
    // The refit lists of the data pass (refit_block() bytes per empire: u16 count, 6-byte entries of ship and gain) the
    // late-game refit works on; null leaves the refit off.
    ByteTable* refit_list = nullptr;
    int tactical_off = 1;      // Tactical Combat off (1): the strategic equipment update applies
    int speed_flag = 0;        // the global that adds 5 to the combat speed with the speed special
    int no_design_global = 0;  // the global the design class routine compares with -1000
    int current_player = 0;    // the "current player" global the design cost routines read
    int stardate = 35000;
};

// What becomes of natives who would join an empire (Ai::join_colony).
enum class NativesJoin : std::uint8_t {
    yes,
    no_planet,  // the star has no planet of them
    settled,    // somebody has settled there: only after they have waited for a colony slot
    no_slot,    // every colony slot is taken
};

// The colony planner of the computer players; works on the economy state's tables.
class Ai {
public:
    Ai(EconomyState& state, const EconomyRules& economy_rules, const AiRules& rules)
        : s_(state), econ_(state, economy_rules), er_(economy_rules), r_(rules) {}
    // Access to the parts and tables, and the settings of a pass.

    [[nodiscard]] Economy& economy() { return econ_; }
    [[nodiscard]] const EconomyRules& economy_rules() const { return er_; }
    [[nodiscard]] const AiRules& rules() const { return r_; }
    [[nodiscard]] AiData& data() { return data_; }
    [[nodiscard]] AiNeeds& needs() { return needs_; }
    [[nodiscard]] WordTable& strengths() { return strengths_; }
    // Filled by strength_pass next to the strength table (the same ships and foes): the strength in a nebula (0x5EF09,
    // u16 [ship][empire]) and the four bomb strengths against planetary shield levels 0..3 (0x5F379, u16 [ship][4]).
    [[nodiscard]] const WordTable& nebula_strengths() const { return nebula_; }
    [[nodiscard]] const WordTable& bomb_strengths() const { return bombs_; }
    void set_design_env(const AiDesignEnv* env) { env_ = env; }
    void set_num_planets(int n) { num_planets_ = n; }
    void set_num_stars(int n) { num_stars_ = n; }
    [[nodiscard]] const AiData& data() const { return data_; }

    // ---- the data pass (docs/re/ai-colonies.md 6a): fills data(), clears the star arrival masks and surrender marks
    // `black_hole_radius` (MovementRules): the lanes to stars without a lane bit, from number 72 on, are tested with
    // it.
    void data_pass(int num_stars, int black_hole_radius);

    // ---- ship strengths (docs/re/ai-colonies.md 6g; the data pass of the original fills them, turn step 5)
    // u16 per ship and empire (AiRows::at): the strength of every warship in orbit or on the way against every other
    // living empire; also adds the sums into the empires' info (AiRows::strength) and the players' power block (+0x5EC
    // + 4 foe). With Tactical Combat off the strategic equipment update of the ships runs on the way.
    [[nodiscard]] std::vector<std::uint16_t> strength_pass();
    [[nodiscard]] int strength_vs_ships(int ship, int foe);
    // A strength outside the strength pass (0x5EF17, or 0x5EF09 without shields with `nebula`) on the current ship
    // table: with Tactical Combat off the ships' strategic equipment update is written back, as in the original.
    [[nodiscard]] int live_strength(int ship, int foe, bool nebula);
    [[nodiscard]] int strength_by_shield(int ship, int foe, int shield);
    [[nodiscard]] int shield_value_of(int foe);
    [[nodiscard]] int base_defence(int foe);
    [[nodiscard]] int attack_bonus(int ship);
    [[nodiscard]] int max_hits(int ship);
    [[nodiscard]] int best_point_defence_weapon(int p) const;
    [[nodiscard]] int modified_weapon_strength(int strength, int mods) const;
    [[nodiscard]] static int strength_hits_modifier(int hits);
    // 0x5F379: bomb strength of a ship against a planetary shield of level 0..3 (on the design copy of the tables).
    [[nodiscard]] std::array<int, 4> strength_vs_planet_shields(int ship);
    // The same on the current ship table (0x5F379 called outside the strength pass, as the battle search does).
    [[nodiscard]] std::array<int, 4> bomb_strengths_now(int ship);
    // 0x5794B: before a ship is loaded into an auto-resolve battle it takes the best known equipment (Tactical
    // Combat off only, empires only).
    void refresh_strategic_ship(int ship);
    // 0x58387 for an empire's ship: the structure points of its design (the auto-resolve value with Tactical Combat
    // off).
    [[nodiscard]] int ship_design_structure(int ship);
    // The strength of a ship against a foe computed now (0x5EF17; 0x5EF09 in a nebula, no shields), low 16 bits: the
    // design tables are synced first and the strategic equipment update (Tactical Combat off) is written back.
    [[nodiscard]] int strength_now(int ship, int foe, bool nebula);
    // The colony's ground defences (buildings 26, 27, 42, 47) and its orbital base against a foe (16 bits, at most
    // 0xFA00; docs/re/ai-fleet-planner.md 3).
    [[nodiscard]] int planet_defence(int c, int foe);
    [[nodiscard]] int orbital_base(int c, int foe);

    // ---- planet worth (docs/re/ai-colonies.md 6g and 6e)
    [[nodiscard]] bool star_in_range(int a, int b, int range) const;
    [[nodiscard]] int proximity_worth(int c, int player) const;
    [[nodiscard]] int colony_worth(int c, int player) const;
    // The base worth table of every empire and planet inside its extended range, then the neighbourhood correction;
    // fills data().planet_worth.
    void planet_worth_pass();
    // The best uncolonised planet no ship or base is already on its way to (turn step 13's outpost plan), -1 none.
    // Also resets the queue head of an outpost base that has no free planet at its star to "trade goods".
    [[nodiscard]] int best_free_planet(int p);
    // Its two parts (also the fleet planner's list): every free planet (kind 3) at a star of the extended range with
    // its worth, sorted by worth (best last); then the planets claimed by own colony ships on the way that cannot be
    // re-ordered and by own outpost bases leave the list (a base without a free planet at its star: queue head -2).
    [[nodiscard]] std::vector<AiFreePlanet> free_planets(int p) const;
    void drop_claimed_planets(int p, std::vector<AiFreePlanet>& list);
    // Whether a ship may still be given orders (ships on the way may not outside supply range without the technology).
    [[nodiscard]] bool can_order_ship(int ship) const;

    // ---- the empire building planner (docs/re/ai-colonies.md 6c)
    void plan_empire(int p);
    // Step 3 of the per-empire sequence: queued warships take the empire's current designs.
    void refresh_queued_designs(int p);

    // ---- empire needs (6b); `strengths` = u16 per ship and empire (AiRows::at, from the ship design routines)
    [[nodiscard]] int mean_ship_strength(const WordTable& strengths, int ship) const;
    // The same for a ship in the yard, from its design now; and a strength as the plans add it up
    // (fix.ai.strong_ships).
    [[nodiscard]] int ordered_ship_strength(int ship);
    [[nodiscard]] int planned_strength(int strength) const;
    void compute_needs(AiNeeds& nm, int p);
    [[nodiscard]] AiNeeds compute_empire_needs(const WordTable& strengths);
    [[nodiscard]] int war_level(int p) const;

    // ---- colony building choice (6)
    // 0 no, 1 yes, 2 possible later / already underway.
    [[nodiscard]] int can_build(int c, int item) const;
    // Building `item` leaves no building and its work on the planet is done, or the government has no use for it: the
    // colony can never build it (again). Not part of the original; for the Remake's build lists (#2283).
    [[nodiscard]] bool never_buildable(int c, int item) const;
    [[nodiscard]] int building_score(int c, int bid) const;
    [[nodiscard]] bool colony_is_conquered(int c) const;
    [[nodiscard]] std::array<int, 51> choice_weights(int c) const;
    void delete_from_queue(int c, int item);
    void choose_colony_building(int c);
    // The choice for a colony with pops that builds nothing, housing or trade goods (0xD2754).
    void assign_colony_building(int c);
    [[nodiscard]] bool room_for_another_pop(int c, int race) const;

    // ---- the per-empire planner (docs/re/ai-colonies.md 1..5)
    // Colonies the data pass marks to buy first (by colony slot); `freighter_hint` forces the top-up draw.
    std::vector<std::uint8_t> priority = std::vector<std::uint8_t>(kColonySlotCount);
    std::array<std::int8_t, wide::kSlots>
        freighter_hint{};            // by empire: 0 draw, 1 forced yes, 2 forced no (turn pairs, tests)
    std::vector<AiEntry> entries{};  // blockaded colonies first
    int n_block = 0;
    // Collecting, the steps before the jobs, and the parts of the planner (see ai_colonies.cpp).

    // Planner steps before and around the jobs.
    void collect(int p);
    void new_tech_queues(int p, int gained);
    void freighter_cheat(int p);
    // Late game (stardate above 3503.5): refits queued ships to the newest design by chance (the original's "ship
    // upgrade cheat"; ShipDesign::ai_ship_upgrade_cheat) on the empire's refit list.
    void ship_upgrade_cheat(int p);
    // Treasury and buying.
    [[nodiscard]] int treasury(int p) const;
    [[nodiscard]] int cost_to_buy(int c) const;
    [[nodiscard]] int turns_to_produce(int c) const;
    void buy_outright(int p);
    // New-tech queue clearing (above Tutor level, not at war level 3), freighter top-up, buying.
    void before_jobs(int p);
    // The job steps.
    // All job steps of one empire; `buildings` runs the colony building choice for colonies whose queue head is
    // "nothing yet", housing, trade goods or empty.
    void jobs(int p, bool buildings);
    // The data pass, then collect + before_jobs + jobs of every AI empire, highest index first (docs/re/ai-colonies.md
    // 1); the priority flags of the buying step come from the data pass.
    void run_planners(int num_stars, int black_hole_radius, bool buildings);
    // The planners of every AI empire (highest first) on the data pass tables already in data() (turn step 13).
    void planner_pass(bool buildings);
    // The end of turn step 13 after the last empire (0xD6F9C): every colony (any slot, any owner) whose first queue
    // item is 0xFFDB ("trade goods once done", a money crisis in the planner) gets trade goods (0xFFFE).
    void trade_goods_after_pass();

    // ---- step 15: colony ships and colony bases settle free planets at stars the empire controls alone
    // Worth of a free planet to `player` (low 16 bits are what the pass compares; docs/re/ai-colonies.md).
    [[nodiscard]] int free_planet_worth(int planet, int player) const;
    // Founds a colony of `owner` on `planet` in the slot reserved for the empire and recalculates it.
    void found_colony(int planet, int owner);
    // The outpost ship's founding (docs/re/colonise-question.md): the same reserved slot, but a bare record (outpost
    // byte +6 = 1, no colonists, queue slots empty) and the star's masks recomputed.
    void found_outpost(int planet, int owner);
    // Star special 7 (a discovery): a colony of `owner` joins on the star's first planet whose planet special is 7, in
    // the first colony slot without a planet, with up to three colonists (the planet's largest population for the
    // owner, at most 3) and a few random growth bits. The original does not ask for a free slot and writes behind
    // its table when all are taken; here nobody joins then (#1474).
    NativesJoin join_colony(int star, int owner, int* colony = nullptr);  // colony: the one founded
    // Rebuilds the per-empire presence masks (+0x38..+0x40) of a star from its colonies.
    void star_masks(int star);
    // The pass of every AI empire, highest first; returns the ships it took out of service (mode set to free,
    // slot 0xFFFF); the caller releases their officers.
    [[nodiscard]] std::vector<int> colonise_pass(int num_stars);
    // Whether that step would found a colony with a ship of this computer empire as things stand (#2004).
    [[nodiscard]] bool colony_ship_has_place(int empire, int num_stars) const;

    // ---- parts of the planner, public for tests
    // The library sort of the original's runtime (unstable: the order of equal items depends on the array's
    // alignment), on pops of colony `c` from `start`, `count` items.
    void sort_pops(int c, int start, int count, const std::function<int(std::uint32_t, std::uint32_t)>& cmp);
    [[nodiscard]] int prod_kind(int c, std::uint32_t word, int kind) const;
    [[nodiscard]] int cmp_fixed(std::uint32_t a, std::uint32_t b) const;
    [[nodiscard]] int cmp_fi(int c, std::uint32_t a, std::uint32_t b) const;
    [[nodiscard]] int cmp_ri(int c, std::uint32_t a, std::uint32_t b) const;
    [[nodiscard]] int cmp_fri(int c, std::uint32_t a, std::uint32_t b) const;
    [[nodiscard]] int worth_fir(const AiEntry& e, std::uint32_t word) const;
    [[nodiscard]] int cmp_fir(const AiEntry& e, std::uint32_t a, std::uint32_t b) const;

    // Recalculation entry points shared with the commands.
    EconomyState& state() { return s_; }
    // The original's single-colony recalculation (the colony step, its owner's food shipping and sums), which the
    // screens run after every change; the player commands use it too (sim/commands.hpp).
    void colony_calculation(int c);
    // The colony step and the owner's food shipping for one colony, without the owner's sums (0xE1E84; only for a
    // colony whose byte +6 is clear). The colony hand-over of the end-of-game bodies runs it before the sums.
    void colony_step_and_shipping(int c);
    // The same for the colonies of empire `p` at a star (0xE2AB1) and for all its colonies (0xE2D72).
    void star_calculation(int star, int p);
    void player_calculations(int p);

    // A ship record for empire `p` copied from its design slot `slot`, placed at colony `c`'s star (the ship table's
    // first free slot of the empire; -1 when none), and the colony ship (kind 1), transport (2) or outpost ship (4)
    // design written into the empire's design slot 5 (the build screen and the AI planner use both).
    [[nodiscard]] int create_ship(int p, int slot, int c);
    void load_support_design(int p, int kind);
    // fix.design.largest_class_simple: the simple design of the largest class goes into slot 5, which a support design
    // may have taken. Without the switch, and with Tactical Combat on, nothing happens.
    void load_largest_design(int p);
    // The original's own design of the largest class (it draws) goes into slot 5, as its build screen does (#1031).
    void store_top_class_design(int p);
    // The simple design of the largest class goes into slot 5, whatever the switch says (#1813).
    void store_simple_class_design(int p);
    // The build screen's refit of one ship (docs/re/build-screen.md "REFIT"): the design of slot `slot` is copied into
    // the ship record (the 99 design bytes) and into design slot 5, the ship's mode becomes 4 (being refitted) and its
    // cost field the refit price.
    void refit_target_ship(int p, int ship, int slot);

    // What the deficit sale needs from outside the economy tables.
    struct DeficitHooks {
        std::function<void(int)> release_leader{};  // 0x933F2: the leader goes back to the pool
        std::function<int(int)> app_kind{};         // the kind byte of a technology (tech_flags +9)
        // (player, {kind, a, b, c}): kind 0 a building sold (planet, building, BC), 6 a ship scrapped (star, BC,
        // ship), 0x16 a leader dismissed (leader)
        std::function<void(int, const std::array<int, 4>&)> message{};
        // (player, number): spies dismissed for the debt. The original tells nobody.
        std::function<void(int, int)> spies_left{};
        // 0x145EA (colony, building): the building with all that hangs on it (pops above the new limit leave, the
        // colony is calculated, a new capital is chosen); without the hook `Economy::remove_building` does its part.
        std::function<void(int, int)> remove_building{};
    };
    // Turn step 31, before an empire's income is added (0xEE0B0, docs/re/economy.md "Deficit sale"): an empire with
    // the research-fallback flag sells four research buildings; while treasury + income is negative it scraps ships,
    // sells buildings, dismisses spies and leaders in the original's fixed order.
    void cover_deficit(int p, const DeficitHooks& hooks);

private:
    // Pop word access and the parts of the job planner.
    [[nodiscard]] std::uint32_t word(int c, int k) const { return econ_.pop_word(c, k); }
    void set_word(int c, int k, std::uint32_t v) { econ_.set_pop_word(c, k, v); }
    void set_job(int c, int k, int job);
    void pass_out_imports(int player, int colony);
    void post_production(int p);
    void clear_queue(int c);
    void min_max_ri(AiEntry& e);
    void required(AiEntry& e);
    void do_blockaded(AiEntry& e);
    void do_unblockaded(AiEntry& e);
    void research_industry(int p);
    void first_to_farmer(AiEntry& e);
    bool farmers(int p);
    void sanity(int p);
    [[nodiscard]] int weighted_choice(const std::vector<int>& weights);
    using PerSlot = std::array<int, wide::kSlots>;
    [[nodiscard]] int mean_strength(const PerSlot& by_foe, int owner) const;

    EconomyState& s_;
    Economy econ_;
    const EconomyRules& er_;
    const AiRules& r_;
    AiData data_{};
    AiNeeds needs_{};
    WordTable strengths_{};
    WordTable nebula_{};
    WordTable bombs_{};
    const AiDesignEnv* env_ = nullptr;
    int num_planets_ = 0;
    int num_stars_ = 0;
    // The design routines work on their own copy of the tables (synced before use).
    DesignState dstate_{};
    bool build_ship_item(int p, std::vector<int>& lst, int c, int idx, int war, int rec_c, int rec_i,
                         std::array<std::uint8_t, kDesignRecord>& doom, std::vector<int>& weights, bool no_ships);
    void top_class_design(int p, std::array<std::uint8_t, kDesignRecord>& buf);
    void sync_design(bool ships_too, int designer = -1);  // `designer`: for the designs of this empire
    void design_ships_back();
    [[nodiscard]] ShipDesign design_routines();
    // planet defence parts (ai_planet_defence.cpp)
    [[nodiscard]] int best_missile_only(int o) const;
    [[nodiscard]] int ground_missiles(int o, int foe);
    [[nodiscard]] int ground_beams(int o, int foe);
    [[nodiscard]] int ground_pd(int o, int foe);
    [[nodiscard]] int base_strength(int kind, int o, int foe);
};

}  // namespace openmoo2::sim
