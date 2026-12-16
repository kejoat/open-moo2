// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The classic AI's colony planning (docs/re/ai-colonies.md, issue #140): the data pass that fills the tables the
// planners read, the empire needs, the colony building choice (can-build test, weights, weighted draw) and the
// per-empire planner (new-tech queue clearing, freighter top-up, buying outright, jobs). Pure integer code in the
// original's arithmetic and order on the economy state's tables (record_table.hpp); the models are
// original/tools/ai_*.py. The empire building planner (ship designs, #131) is not modelled and stays a hook.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim {

inline constexpr int kAiStarSlots = 72;
inline constexpr int kAiColonyInfo = 7, kAiStarInfo = 0x31, kAiStarRec = 6, kAiEmpireInfo = 0x3A;
inline constexpr int kAiNeedsBase = 0x19F234, kAiNeedsEnd = 0x19F4B4;

// The tables of the data pass (runtime only, never saved): per colony 7 bytes, per star 0x31 bytes (planet count and 6
// bytes per empire), per empire 0x3A bytes, ships en route per star / empire / turn, star range masks.
struct AiData {
    std::array<std::uint8_t, kColonySlotCount * kAiColonyInfo> colony{};
    std::array<std::uint8_t, kAiStarSlots * kAiStarInfo> star{};
    std::array<std::uint8_t, 8 * kAiEmpireInfo> empire{};
    std::array<std::uint8_t, kAiStarSlots * 80> enroute{};  // [star][empire][turn]
    std::array<std::uint8_t, kAiStarSlots * 10> enroute_human{};
    std::array<std::uint8_t, kAiStarSlots> range{};      // bit = empire, inner range
    std::array<std::uint8_t, kAiStarSlots> range_ext{};  // bit = empire, extended range
    [[nodiscard]] const std::uint8_t* colony_rec(int c) const;
    // The 6 counters of `player` at `star` (+0..+5 of the record).
    [[nodiscard]] const std::uint8_t* counts(int star, int player) const;
    [[nodiscard]] int empire_s16(int p, int off) const;
    [[nodiscard]] int empire_u8(int p, int off) const {
        return empire[static_cast<std::size_t>(p * kAiEmpireInfo + off)];
    }
    friend bool operator==(const AiData&, const AiData&) = default;
};

// The needs table (0x19F234..0x19F4B4 of the running game), addressed by those addresses.
struct AiNeeds {
    std::array<std::uint8_t, kAiNeedsEnd - kAiNeedsBase> m{};
    [[nodiscard]] int u8(int a) const;
    void w8(int a, std::int64_t v);
    [[nodiscard]] int i32(int a) const;
    void w32(int a, std::int64_t v);
    void add32(int a, std::int64_t v) { w32(a, static_cast<std::int64_t>(i32(a)) + v); }
    friend bool operator==(const AiNeeds&, const AiNeeds&) = default;
};

// One colony's working entry of the planner (the original's 13 bytes; the two worth values are signed 16-bit).
struct AiEntry {
    int c = 0;
    int farm_fixed = 0, work_fixed = 0, fixed = 0, first = 0, end = 0, limit = 0, poll = 0;
    int hi = 0, lo = 0, flag = 0;
};

class Ai {
public:
    Ai(EconomyState& state, const EconomyRules& economy_rules, const AiRules& rules)
        : s_(state), econ_(state, economy_rules), er_(economy_rules), r_(rules) {}

    [[nodiscard]] Economy& economy() { return econ_; }
    [[nodiscard]] AiData& data() { return data_; }
    [[nodiscard]] const AiData& data() const { return data_; }

    // ---- the data pass (docs/re/ai-colonies.md 6a): fills data(), clears the star arrival masks and surrender marks
    void data_pass(int num_stars);

    // ---- empire needs (6b); `strengths` = u16 per ship and empire (8 per ship, from the ship design routines)
    [[nodiscard]] int mean_ship_strength(const std::vector<std::uint16_t>& strengths, int ship) const;
    void compute_needs(AiNeeds& nm, int p);
    [[nodiscard]] AiNeeds compute_empire_needs(const std::vector<std::uint16_t>& strengths);
    [[nodiscard]] int war_level(int p) const;

    // ---- colony building choice (6)
    // 0 no, 1 yes, 2 possible later / already underway.
    [[nodiscard]] int can_build(int c, int item) const;
    [[nodiscard]] int building_score(int c, int bid) const;
    [[nodiscard]] bool colony_is_conquered(int c) const;
    [[nodiscard]] std::array<int, 51> choice_weights(int c) const;
    void delete_from_queue(int c, int item);
    void choose_colony_building(int c);
    [[nodiscard]] bool room_for_another_pop(int c, int race) const;

    // ---- the per-empire planner (docs/re/ai-colonies.md 1..5)
    // Colonies the data pass marks to buy first (by colony slot); `freighter_hint` forces the top-up draw.
    std::array<std::uint8_t, kColonySlotCount> priority{};
    std::array<std::int8_t, 8> freighter_hint{};  // by empire: 0 draw, 1 forced yes, 2 forced no (turn pairs, tests)
    std::vector<AiEntry> entries{};               // blockaded colonies first
    int n_block = 0;

    void collect(int p);
    void new_tech_queues(int p, int gained);
    void freighter_cheat(int p);
    [[nodiscard]] int treasury(int p) const;
    [[nodiscard]] int cost_to_buy(int c) const;
    [[nodiscard]] int turns_to_produce(int c) const;
    void buy_outright(int p);
    // New-tech queue clearing (above Tutor level, not at war level 3), freighter top-up, buying.
    void before_jobs(int p);
    // All job steps of one empire; `buildings` runs the colony building choice for colonies whose queue head is
    // "nothing yet", housing, trade goods or empty.
    void jobs(int p, bool buildings);
    // The data pass, then collect + before_jobs + jobs of every AI empire, highest index first (docs/re/ai-colonies.md
    // 1); the priority flags of the buying step come from the data pass.
    void run_planners(int num_stars, bool buildings);
    // The planners of every AI empire (highest first) on the data pass tables already in data() (turn step 13).
    void planner_pass(bool buildings);

    // ---- step 15: colony ships and colony bases settle free planets at stars the empire controls alone
    // Worth of a free planet to `player` (low 16 bits are what the pass compares; docs/re/ai-colonies.md).
    [[nodiscard]] int free_planet_worth(int planet, int player) const;
    // Founds a colony of `owner` on `planet` in the slot reserved for the empire and recalculates it.
    void found_colony(int planet, int owner);
    // Rebuilds the per-empire presence masks (+0x38..+0x40) of a star from its colonies.
    void star_masks(int star);
    // The pass of every AI empire, highest first; returns the ships it took out of service (mode set to free,
    // slot 0xFFFF); the caller releases their officers.
    [[nodiscard]] std::vector<int> colonise_pass(int num_stars);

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

    EconomyState& state() { return s_; }
    // The original's single-colony recalculation (the colony step, its owner's food shipping and sums), which the
    // screens run after every change; the player commands use it too (sim/commands.hpp).
    void colony_calculation(int c);

private:
    [[nodiscard]] std::uint32_t word(int c, int k) const { return econ_.pop_word(c, k); }
    void set_word(int c, int k, std::uint32_t v) { econ_.set_pop_word(c, k, v); }
    void set_job(int c, int k, int job);
    void pass_out_imports(int player, int colony);
    void post_production(int p);
    void player_calculations(int p);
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

    EconomyState& s_;
    Economy econ_;
    const EconomyRules& er_;
    const AiRules& r_;
    AiData data_{};
};

}  // namespace openmoo2::sim
