// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Colony and empire economy of 1.31 (docs/re/economy.md, issue #96): the colony pass (food, industry, research, BC,
// upkeep, pollution, morale), food shipping, growth, specialty, empire sums and upkeep, officer upkeep, and the turn
// step that applies it (pop growth, integration, ground forces, empty colonies, production). Pure integer code in the
// original's arithmetic and order (`/` is C division, truncating toward zero, like the original's idiv), no I/O and no
// clock (ADR 0005). The state is the original's record layout as bytes (record_table.hpp), so every field can be
// compared with the model (original/tools/economy.py) and with the original byte for byte.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/economy_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {

// Table shapes of a 1.31 save.
inline constexpr int kColonyRecord = 0x169, kColonySlotCount = 250;
inline constexpr int kPlanetRecord = 0x11, kPlanetSlotCount = 360;
inline constexpr int kStarRecord = 0x71, kStarSlotCount = 72;
inline constexpr int kLeaderRecord = 0x3B, kLeaderSlotCount = 67;
inline constexpr int kPlayerRecord = 0xEA9, kPlayerSlotCount = 8;
inline constexpr int kShipRecord = 0x81, kShipSlotCount = 500;
// The most records a game of the Remake can have (docs/design/large-galaxies.md, #1382): a colony for every planet.
inline constexpr int kMostShipSlots = 2000, kMostColonySlots = 1275;
inline constexpr int kEventRecord = 9, kEventSlotCount = 36;  // +1 state, +3 u16 target

// Side effects of the turn step that are not changes of the tables (messages, building changes, ship completion); the
// callers that own those parts handle them. `colony` is the colony slot, `value` a building id or queue code.
enum class EffectKind : std::uint8_t {
    pop_removed,
    pop_integrated,
    starvation,
    pop_replaced,
    no_room,
    remove_building,
    destroy_colony,
    add_building,
    fix_queue,
    autobuild,
    check_can_build,
    delete_obsolete_planets,
    ship_completion,
    delete_from_queue,
    fleet_etas,  // building id 45 completed: the travel times of the other empires' fleets (value = the owner)
};
// One side effect; `value` depends on the kind.
struct Effect {
    EffectKind kind{};
    int colony = 0;
    int value = 0;
    friend bool operator==(const Effect&, const Effect&) = default;
};

// The original remembers the job values per race of the last colony it calculated, one set per job (0x17B568, 0x17B56D,
// 0x17B572: colony and empire, 0x1A2358.. the values), and only drops a set when another colony or empire comes. So a
// colony that is calculated again right after one of its job values changed (a research building sold in the deficit
// sale, richer minerals by an event) still works with the old values, while its per-job bytes already show the new
// ones. The turn loop keeps that memory during a turn, the program between the orders (#718); screens calculate without
// it.
struct JobMemory {
    struct Set {
        int colony = -1;
        int empire = 0;
        std::array<std::optional<std::int8_t>, 16> value{};  // by the kind in a people word
        friend bool operator==(const Set&, const Set&) = default;
    };
    bool on = false;
    std::array<Set, 3> sets{};
    // The rating of all colonies in step 5 uses the memory too, as in the original (#975). The program switches this
    // off in a Remake game begun before #1813: there the rating was right without a switch, and it goes on so (#1030).
    bool in_rating = true;
    friend bool operator==(const JobMemory&, const JobMemory&) = default;
};

// The tables the economy reads and writes, as found in a 1.31 save after the original's load fix-ups.
struct EconomyState {
    RecordTable colonies{kColonyRecord, kColonySlotCount};
    RecordTable planets{kPlanetRecord, kPlanetSlotCount};
    RecordTable stars{kStarRecord, kStarSlotCount};
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    RecordTable events{kEventRecord, kEventSlotCount};
    RecordTable ships{kShipRecord, kShipSlotCount};
    int num_colonies = 0;
    int num_players = 0;
    int num_ships = 0;
    int difficulty = 0;
    Rng rng{};                                        // the game's generator (turn step)
    std::vector<Effect> effects{};                    // see Effect
    std::vector<std::pair<int, Message>> messages{};  // the turn summary's records: empire, record
    std::vector<std::string> notes{};  // unmodelled situations met (ship completion, repeated buildings, ...)
    JobMemory job_memory{};
    // A completed building, freighter fleet or spy pays money at once (1.31: what its first turn costs comes back). The
    // turn clears it with fix.turn.economy_step_first, which books the income before anything new exists (#495).
    bool completion_pays_back = true;

    // What the original's load routine changes after reading the tables (economy-relevant part): a non-zero u16 at
    // player +0x2E moves into the u32 research store, and the player bytes +0x897.. become 0xFF.
    void apply_load_fixups();
    // Sum of the out-of-range accesses of all tables (0 for every valid save).
    [[nodiscard]] std::uint32_t faults() const noexcept;
};

// The memory a calculation of all colonies leaves behind: that of the last one, the lowest live slot (after a load).
[[nodiscard]] JobMemory memory_after_all_colonies(const EconomyState& state, const EconomyRules& rules);

struct CommandSummary;
struct JobBreakdown;
struct MoneyBreakdown;
struct MoraleBreakdown;

// The rules of colonies and empires on the tables of one EconomyState. `c` is always a colony slot, `player` an empire.
class Economy {
public:
    // Both references must outlive the object.
    Economy(EconomyState& state, const EconomyRules& rules) : s_(state), r_(rules) {}

    // ---- the colony pass (docs/re/economy.md "Colony step") ----
    // The whole pass in the original's order (colonies, food shipping, growth + specialty, empire sums + upkeep,
    // counters); run at every turn end, after loading and after changes on the screens.
    void all_colony_calculations();
    // One colony's step (food, industry, research, BC, upkeep, pollution, morale).
    void colony_pass(int c);
    // The effective planet type of a colony (+0xE2) and +0xE0 (0xE1CED; also run after a lost building).
    void environment(int c);
    // Colony slots the pass visits, highest first: owner set and +6 clear.
    [[nodiscard]] std::vector<int> live_colonies() const;

    // ---- steps of the pass, public for tests ----
    void food_shipping(int player);  // surplus food goes by freighter to the empire's hungry colonies
    void population_growth(int c);   // the growth of each race for the next turn
    void specialty(int c);
    void player_stats(int player);  // the sums of the empire: income, food, research, freighters, command points
    void player_upkeep(int player);
    // The parts of the command points player_upkeep stores (command_summary.cpp).
    [[nodiscard]] CommandSummary command_summary(int player) const;
    // The parts of a colony's output, for the boxes of the colony screen (colony_breakdown.cpp). The fields of the pass
    // must be up to date. `special_counts_twice`: the original's box counts the research special once more in the
    // total.
    [[nodiscard]] MoraleBreakdown morale_breakdown(int c) const;
    [[nodiscard]] MoneyBreakdown money_breakdown(int c) const;
    [[nodiscard]] JobBreakdown job_breakdown(int c, int job, bool special_counts_twice = false) const;

    // ---- the turn step (docs/re/economy.md "Applying the turn") ----
    void apply_colony_changes(int c, bool production = true, bool spy_added = false);
    // The first item of the building list is finished now, whatever is still missing, by the same step as in a turn.
    // For a look ahead on a copy (outlook.hpp). False: nothing stands there that is ever finished.
    bool finish_first_item(int c);
    // Every colony with an owner and +6 clear, lowest slot first.
    void apply_all_colony_changes(bool spy_added = false);
    // With the routine on (the turn loop), a finished spy joins the empire's pool; without it, `spy_added` decides (the
    // oracle checks of the production step set it per case).
    void use_spy_routine(bool on) noexcept { spy_routine_ = on; }
    // With the routines on (the turn loop), a completed building runs the original's building routine (`add_building`)
    // and every completion closes the queue's gaps (`close_queue_gaps`); off, both stay effects only (the routine
    // oracle of the production step stubs them, so its checks run with them off).
    void use_building_routines(bool on) noexcept { building_routines_ = on; }
    // An abandoned colony (turn step 22, 0xE3E9A) loses its buildings one by one and is given up without the last one:
    // the complete routines behind both (0x145EA (colony, building), 0xDCDAC (colony)); without them only the effects
    // are listed.
    void set_abandoned_colony(std::function<void(int, int)> remove, std::function<void(int)> destroy) {
        abandoned_remove_ = std::move(remove);
        abandoned_destroy_ = std::move(destroy);
    }
    // The building routine of a completed building (0x13FD9): the presence byte (not for ids 17, 37, 44, 48, which
    // change the planet instead), and per id the buildings and queue items it replaces (with a refund for id 13), the
    // capital, the ground units, the planet changes (terraforming and building a planet draw numbers) and the star
    // marks.
    void add_building(int c, int id);
    // The building removal routine (0x145EA): the presence byte goes; 3, 14 rebuild the star marks; 8, 40, 41 first
    // release the queued ships of hull class 2 and above; 45 also recounts the other empires' fleet travel times
    // (effect fleet_etas); 22 releases the queued transports (kind 2). Returns true for 15, 23, 24 and 28 (23, 24, 28
    // on a planet whose byte +8 is below 2 also drop item 0x2C from the queue): the original then recalculates the
    // colony (0xE2A70), which the caller runs. Not ported: the lost capital (9, 0xECB65) and the pop limit check after
    // 15, 23, 24, 28 (0xEC97C); both leave a note.
    bool remove_building(int c, int id);
    // A ship under construction leaves the queue with its yard: its record is free again (part of 0xB1E19). With
    // fix.colony.lost_refit_officer the officer of a ship under refit goes to the pool; in the original nobody frees
    // the officer.
    void release_queued_ship(int ship);
    // Production queue: empty slots are closed up (each from the slot on, once), then leading repeat markers dropped.
    void close_queue_gaps(int c);

    // ---- lookups ----
    [[nodiscard]] int planet_of(int c) const { return s_.colonies.i16(c, 2); }
    [[nodiscard]] int star_of(int c) const { return s_.planets.u8(planet_of(c), 2); }
    [[nodiscard]] int owner(int c) const { return s_.colonies.i8(c, 0); }
    [[nodiscard]] bool has_building(int c, int id) const { return s_.colonies.u8(c, 0x136 + id) != 0; }
    // What the buildings of a colony give together by one row of the rules, and each of them that gives something, the
    // highest number first.
    [[nodiscard]] int buildings_give(int c, const BuildingRow& row) const;
    [[nodiscard]] std::vector<std::pair<int, int>> building_parts(int c, const BuildingRow& row) const;
    [[nodiscard]] bool knows(int player, int tech) const { return s_.players.u8(player, 0x117 + tech) == 3; }
    [[nodiscard]] bool is_ai(int player) const { return s_.players.u8(player, 0x28) != 100; }
    [[nodiscard]] std::vector<std::uint32_t> pops(int c) const;
    // Events at the colony: no production at its star, blockaded for its owner, no research.
    [[nodiscard]] bool production_blackout(int c) const;
    [[nodiscard]] bool blockaded(int c) const;
    [[nodiscard]] bool research_stopped(int c) const;
    // The governor of the colony's star (-1 none), a leader's level 0..5, the race's population limit on the colony's
    // planet and whether the leader serves where a blackout is.
    [[nodiscard]] int colony_officer(int c) const;
    [[nodiscard]] int officer_level(int leader) const;
    // The hire cost of a leader and what the best famous one of the empire takes off it, as Leaders works them out.
    [[nodiscard]] int famous_bonus(int player) const;
    [[nodiscard]] int officer_cost(int player, int leader) const;
    [[nodiscard]] int colony_race_max_pop(int c, int race) const;
    // How many more people of its owner's race a colony has room for.
    [[nodiscard]] int room_for_own(int c) const;
    // People of the owner's race settle in the colony as far as there is room, or below 0 the last ones leave it, all
    // but one. Draws like a birth. Returns how many came, below 0: went.
    int change_people(int c, int people);
    [[nodiscard]] bool leader_at_blackout(int leader) const;

    // ---- read-outs of the colonies list (docs/re/colonies-list.md) ----
    // BC a queue code costs colony `c` and the largest population `player`'s race can have on `planet`.
    [[nodiscard]] int item_cost(int c, int q) const { return product_cost(c, q); }
    [[nodiscard]] int max_population(int planet, int player) const { return max_pop_for_player(planet, player); }
    // BC to buy the rest of queue item `q` with `progress` points done (economy.buy_rate per missing point in three
    // bands); 0 for the codes that cannot be bought (empty, trade goods, housing, -37, -38) and for a finished item.
    [[nodiscard]] int cost_to_buy(int c, int q, int progress) const;
    // The same for the colony's first queue item and its stored progress (+0x125).
    [[nodiscard]] int cost_to_buy(int c) const;
    // Whether the first queue item is the one BUY paid for. The colony record holds only the bought production
    // (+0x12C), so the item is known by its price: with the progress it makes up the whole cost. False without a
    // purchase and when the bought item has left the queue by itself: what stands first then only gets the production.
    [[nodiscard]] bool first_item_bought(int c) const;
    // The bought production that is left over from such an item, 0 when the first item is the bought one.
    [[nodiscard]] int left_over_production(int c) const;

    // ---- for the AI planner (docs/re/ai-colonies.md) ----
    // Production factor in quarters (4 = no penalty) of a pop of `race` on the colony's planet.
    [[nodiscard]] int gravity_factor(int c, int race, int fallback) const;
    // A pop's job base before the floor (job 0 food in half units, 1 industry, 2 research), as a signed 16-bit value.
    // With the job memory of the turn on, the remembered value.
    [[nodiscard]] int race_base(int c, int job, int race) const;
    // The job memory itself: the value remembered for the colony as `empire` sees it, or `fresh`, which is remembered
    // then.
    [[nodiscard]] int remembered_job_value(int c, int job, int empire, int race, int fresh) const;
    // Per-job bases as `player` sees the colony (food in half units, industry per worker, research per scientist).
    [[nodiscard]] int food_per_farmer_x2(int c, int player) const;
    [[nodiscard]] int industry_per_worker(int c, int player) const;
    [[nodiscard]] int research_per_scientist(int c) const;
    // What the empire's government makes of the price of a ship (economy.government_ship_price).
    [[nodiscard]] int govt_cost_reduction(int player, int cost) const;
    [[nodiscard]] std::uint32_t pop_word(int c, int k) const { return s_.colonies.u32(c, 0x0C + 4 * k); }
    void set_pop_word(int c, int k, std::uint32_t v) { s_.colonies.w32(c, 0x0C + 4 * k, v); }

    // ---- ships (docs/re/build-screen.md "Ships in the queue") ----
    // The ship table's first slot of `player` that is free (mode 5) or beyond the ship count becomes a copy of the
    // empire's design slot `design_slot`: owner, the star of colony `colony`, its position, mode 0, no officer; with
    // `count_names` the ship is named design name + counter (the empire's per-hull-class counter, then it grows). -1
    // when the table has no such slot. Callers set the mode (queued ships: 6).
    [[nodiscard]] int create_ship(int player, int design_slot, int colony, bool count_names);
    // What a completed ship item needs besides the tables: the crew table's experience column by level (the colony
    // with building 38 trains the new ship one level up) and the game's ship-name option (names on: the repeated ship
    // grows the name counter).
    void set_ship_completion(const std::array<int, 5>& crew_experience, bool count_names) {
        crew_experience_ = crew_experience;
        count_names_ = count_names;
    }
    // The ship design routine's cost of a 99-byte design for an empire (the original recomputes the cost field of a
    // ship whose refit is done); without it that field stays as it is.
    using DesignCost = std::function<int(int player, const std::array<std::uint8_t, 99>& design)>;
    void set_design_cost(DesignCost cost) { design_cost_ = std::move(cost); }
    // What the production step asks of the computer player's planner (sim/ai.hpp): the automatic builder (0xD2783), may
    // the colony build this item now (0xE11BC, 0 = no), and the colony step with its owner's food shipping (0xE1E84).
    struct QueueRoutines {
        std::function<void(int colony)> autobuild{};
        std::function<int(int colony, int item)> can_build{};
        std::function<void(int colony)> step_and_shipping{};
    };
    void set_queue_routines(QueueRoutines routines) { queue_routines_ = std::move(routines); }
    // The two printf-style formats of the ship name option (the player's own texts: name and counter, with and without
    // a space between); empty keeps the defaults "%s %d" and "%s%d". Only %s and %d are understood.
    void set_ship_name_formats(std::string first, std::string second) {
        name_format_ = std::move(first);
        name_format_short_ = std::move(second);
    }

    // ---- officers (docs/re/economy.md "Officer upkeep") ----
    [[nodiscard]] int officer_upkeep(int player, int leader) const;

private:
    // parts of the colony pass
    [[nodiscard]] bool event_active(int rec) const;
    [[nodiscard]] int event_target(int rec) const { return s_.events.u16(rec, 3); }
    [[nodiscard]] bool colony_event(int rec, int c) const { return event_active(rec) && event_target(rec) == c; }
    [[nodiscard]] int fresh_race_base(int c, int job, int race) const;
    [[nodiscard]] int pop_base(int c, int job, int race) const;
    [[nodiscard]] int each(int v) const noexcept;
    [[nodiscard]] std::int64_t empire_sum(std::int64_t sum) const;
    [[nodiscard]] int job_output(int c, int job) const;
    [[nodiscard]] int job_officer_share(int c, int job) const;
    void add_base_parts(JobBreakdown& out, int c, int job, int race) const;
    [[nodiscard]] int mixed_race_penalty(int c) const;
    void morale(int c);
    void upkeep_groups(int c, bool food);
    void industry_production(int c);
    void food_production(int c);
    void replicators(int c);
    void research_production(int c);
    void industry_to_tax(int c);
    void bc_production(int c);
    void bc_upkeep(int c);

    // growth and shipping
    [[nodiscard]] int race_max_pop(int size, int ptype, int race) const;
    [[nodiscard]] int tribute(int to, int from) const;

    // turn step (economy_turn.cpp; production and queue: economy_production.cpp): a colony's growth, integration of
    // conquered pops, ground troops, loss of an empty colony, production; then the pieces they use.
    void apply_pop_growth(int c);
    void born(int c, int race);
    void apply_integration(int c);
    void produce_ground_military(int c);
    void empty_colony(int c);
    void apply_production(int c, bool spy_added);
    // The original's spy routine for a finished spy item: the empire's home pool (player byte +0xE57 + own number, low
    // six bits) takes one more spy unless it holds 63; true when added.
    [[nodiscard]] bool add_spy(int player);
    [[nodiscard]] int new_pop_job(int c, int race);
    [[nodiscard]] int starving_pop(int c, int race);
    void remove_pop(int c, int k);
    [[nodiscard]] int product_cost(int c, int q) const;
    [[nodiscard]] int max_pop_for_player(int planet, int player) const;
    [[nodiscard]] bool room_for_another(int c, int race) const;
    [[nodiscard]] std::pair<bool, bool> complete_troop(int c, int q);
    void treasury_add(int player, int amount);
    void completion_money(int player, int amount);
    void complete_ship(int c, int code);
    void building_completed(int c, int id);
    bool autobuild(int c);

    EconomyState& s_;
    const EconomyRules& r_;
    std::array<int, 5> crew_experience_{};
    bool count_names_ = false;
    std::string name_format_{};
    std::string name_format_short_{};
    bool spy_routine_ = false;
    bool building_routines_ = false;
    // Set by set_abandoned_colony.
    std::function<void(int, int)> abandoned_remove_{};
    std::function<void(int)> abandoned_destroy_{};
    DesignCost design_cost_{};
    QueueRoutines queue_routines_{};
};

// Removes every queue slot of colony `c` that holds `item` (0xB206F; building items): the slots behind move up, the
// last becomes empty, again while the moved-up item is a repeat marker.
void queue_delete_item(RecordTable& colonies, int c, int item);

// opt.colony.repeat_settlement_base: the base that colony `c` has finished was scrapped or given back, so a base that
// stands first in its queue with a repeat marker leaves it: the next one would be lost as well. A bought one stays.
void end_base_repeat(RecordTable& colonies, int c);
// The summary masks of a star rebuilt from the colonies in its orbits (0xE5296: +0x38 colonised, +0x39, +0x3B..+0x40).
void recalc_star_marks(RecordTable& stars, const RecordTable& planets, const RecordTable& colonies,
                       const RecordTable& players, int star);
// Whether a colony leader has arrived at the star of the running blackout event (0xE1F9E): he counts nowhere then.
[[nodiscard]] bool leader_at_blackout(const RecordTable& leaders, const RecordTable& events, int leader);

}  // namespace openmoo2::sim
