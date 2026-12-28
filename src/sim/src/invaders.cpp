// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The invaders' turn (step 3, 0x63D92). Docs: docs/re/rule-tables.md 2.1i; model: original/tools/invaders.py.
#include "openmoo2/sim/invaders.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// Reads the invaders' numbers from turn.rules; sizes without a design must cost nothing.
Expected<InvaderRules, std::string> InvaderRules::from_rule_file(const RuleFile& f) {
    InvaderRules r;
    OPENMOO2_TRY(row(f, "turn.invader_cost", r.cost, 0, 255));
    OPENMOO2_TRY(row(f, "turn.invader_max_offense", r.max_offense, 0, 255));
    OPENMOO2_TRY(row(f, "turn.invader_max_defense", r.max_defense, 0, 255));
    for (std::size_t k = kInvaderDesigns; k < r.cost.size(); ++k) {
        if (r.cost[k] != 0) {
            return Unexpected{rule_at(f, "turn.invader_cost", 0, k) +
                              ": it must be 0 (there is no design of this size)"};
        }
    }
    OPENMOO2_TRY(row(f, "turn.invader_delay", r.delay, 0, 10000));
    OPENMOO2_TRY(scalar(f, "turn.invader_period", r.period, 1, 10000));
    OPENMOO2_TRY(row(f, "turn.invader_bonus_pct", r.bonus_pct, 0, 1000));
    OPENMOO2_TRY(row(f, "turn.invader_last_turn_size0", r.last_turn_size0, 0, 32767));
    OPENMOO2_TRY(row(f, "turn.invader_last_turn_size1", r.last_turn_size1, 0, 32767));
    OPENMOO2_TRY(scalar(f, "turn.invader_cost_cut_pct", r.cost_cut_pct, 1, 100));
    OPENMOO2_TRY(scalar(f, "turn.invader_cost_cut_difficulty", r.cost_cut_difficulty, 0, 5));
    OPENMOO2_TRY(scalar(f, "turn.invader_attack_roll", r.attack_roll, 1, 10000));
    OPENMOO2_TRY(scalar(f, "turn.invader_wave_ships", r.wave_ships, 1, 100));
    OPENMOO2_TRY(scalar(f, "turn.invader_crew_level", r.crew_level, 0, 4));
    OPENMOO2_TRY(row(f, "turn.invader_human_weight_pct", r.human_weight_pct, 0, 1000));
    OPENMOO2_TRY(scalar(f, "turn.invader_lucky_divisor", r.lucky_divisor, 1, 100));
    return r;
}

namespace {

constexpr std::int64_t kFirstTurn = 35000;
// player record
constexpr int kPlEliminated = 0x24, kPlControl = 0x28, kPlPopulation = 0xA6, kPlPickLuck = 0x8B9;
constexpr int kHuman = 100;
// star, planet and colony records
constexpr int kStOrbit = 0x4A, kPlanetColony = 0, kCoOwner = 0, kCoState = 6;
constexpr int kSizeWithCut = 4;    // the first ship of this size cuts the costs
constexpr int kOnceOnlySizes = 3;  // sizes whose maximum entry is cleared when it is reached

// Small helpers: signed 16-bit cut, index, the price tables of this run.
[[nodiscard]] std::int16_t s16(std::int64_t v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v & 0xFFFF));
}

[[nodiscard]] std::size_t ix(int k) {
    return static_cast<std::size_t>(k);
}

[[nodiscard]] InvaderPrices& prices_of(InvaderState& s, const InvaderRules& r) {
    if (!s.prices) {
        s.prices = InvaderPrices{r.cost, r.max_offense, false};
    }
    return *s.prices;
}

// Spends one pool: always the smallest ship size that may be built and paid, until none fits.
void buy(InvaderState& s, const InvaderRules& r, bool attack, int since_start, int civilization, int difficulty) {
    InvaderPrices& p = prices_of(s, r);
    std::int16_t& points = attack ? s.offense_points : s.defense_points;
    auto& ships = attack ? s.built : s.defense;
    const auto allowed = [&](int size) {
        if (size > 1) {
            return true;
        }
        return since_start <= (size == 0 ? r.last_turn_size0 : r.last_turn_size1)[ix(difficulty)];
    };
    if (points < p.cost[0]) {  // the first test reads the cheapest size, whether it can still be built or not
        return;
    }
    for (;;) {
        int pick = -1;
        for (int size = civilization == 2 ? 1 : 0; size < kInvaderSizes && pick == -1; ++size) {
            const int limit = attack ? p.max_offense[ix(size)] : r.max_defense[ix(size)];
            if (allowed(size) && p.cost[ix(size)] != 0 && points >= p.cost[ix(size)] && ships[ix(size)] < limit) {
                pick = size;
            }
        }
        if (pick == -1) {
            return;
        }
        ships[ix(pick)] = s16(ships[ix(pick)] + 1);
        // The attack table is read and cleared in the pass of the home defence too (original bug).
        if (pick < kOnceOnlySizes && ships[ix(pick)] == p.max_offense[ix(pick)]) {
            p.max_offense[ix(pick)] = 0;
        }
        points = s16(points - p.cost[ix(pick)]);
        OPENMOO2_LOG_DEBUG("sim", "invaders: ship of size {} built for {} (points left {})", pick,
                           attack ? "attacks" : "home", points);
        if (pick == kSizeWithCut && !p.cut && difficulty >= r.cost_cut_difficulty) {
            p.cut = true;
            for (int& c : p.cost) {
                c = c * r.cost_cut_pct / 100;
            }
        }
    }
}

// The points not spent yet that the attack test counts. The original counts all of them: once the attack fleet has its
// largest size they pile up and no wave leaves for some thousand turns. fix.invaders.waves_go_on leaves out those for
// which nothing is left to buy (#2116). The two smallest sizes do not matter here: their time is over long before.
[[nodiscard]] int unspent_points(const InvaderState& s, const InvaderRules& r, const InvaderPrices& p) {
    if (!r.fix_waves_go_on) {
        return s.offense_points + s.defense_points;
    }
    constexpr int kFirstLasting = 2;
    bool attack_full = true;
    bool home_full = true;
    for (int k = 0; k < kInvaderSizes; ++k) {
        attack_full = attack_full && (k < kFirstLasting || s.built[ix(k)] >= p.max_offense[ix(k)]);
        home_full = home_full && s.defense[ix(k)] >= r.max_defense[ix(k)];
    }
    return (attack_full ? 0 : s.offense_points) + (home_full ? 0 : s.defense_points);
}

}  // namespace

// Every `period` turns after the delay: income for both pools (all to attack once home is full), then buying.
void invader_economy(InvaderState& s, const InvaderRules& r, int turn, int civilization, int difficulty) {
    const int difficulty_row = std::clamp(difficulty, 0, 4);
    const int since_start = turn - r.delay[ix(std::clamp(civilization, 0, 2))];
    if (turn == 0) {
        prices_of(s, r).cut = false;  // the changed tables stay as they are (original bug)
    }
    if (since_start > 0 && since_start % r.period == 0) {
        const std::int64_t income =
            (std::int64_t{r.bonus_pct[ix(difficulty_row)]} * (since_start / r.period) + 99) / 100;
        // The original adds in 16 bits: above 32,767 points they are below zero, and nothing is bought for over 1,000
        // turns. With fix.invaders.waves_go_on they stop at the top (#2116).
        const auto add = [&r](std::int64_t points, std::int64_t more) {
            return s16(r.fix_waves_go_on ? std::min<std::int64_t>(points + more, 0x7FFF) : points + more);
        };
        s.offense_points = add(s.offense_points, income);
        bool home_full = true;
        for (int k = 0; k < kInvaderSizes; ++k) {
            home_full = home_full && (r.max_defense[ix(k)] == 0 || s.defense[ix(k)] >= r.max_defense[ix(k)]);
        }
        std::int16_t& second = home_full ? s.offense_points : s.defense_points;
        second = add(second, income);
    }
    OPENMOO2_LOG_TRACE("sim", "invaders: turn {}: points attack {}, home {}", turn, s.offense_points, s.defense_points);
    buy(s, r, true, since_start, civilization, difficulty_row);
    buy(s, r, false, since_start, civilization, difficulty_row);
}

// A wave leaves when the attack fleet is a quarter of everything, ships wait and the roll passes.
bool invader_attack_due(InvaderState& s, const InvaderRules& r, Rng& rng) {
    const InvaderPrices& p = prices_of(s, r);
    int attack = 0;
    int home = 0;
    for (int k = 0; k < kInvaderSizes; ++k) {
        attack = s16(attack + p.cost[ix(k)] * s.built[ix(k)]);
        home = s16(home + p.cost[ix(k)] * s.defense[ix(k)]);
    }
    if (attack * 4 < s16(home + attack + unspent_points(s, r, p))) {
        OPENMOO2_LOG_TRACE("sim", "invaders: attack check: fleet worth {}, home worth {}: fleet too small", attack,
                           home);
        return false;
    }
    for (int k = 0; k < kInvaderSizes; ++k) {
        if (s.built[ix(k)] > s.deployed[ix(k)]) {
            s.pressure = s16(s.pressure + 1);
            break;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "invaders: attack check: pressure {}", s.pressure);
    if (s.pressure <= 0) {
        return false;
    }
    return static_cast<int>(rng.rnd(static_cast<std::uint32_t>(r.attack_roll))) - 1 < s.pressure + 1;
}

// Picks the empire to attack, weighted by the square of its population above the weakest.
int invader_victim(TurnState& ts, const InvaderRules& r) {
    const RecordTable& pl = ts.players;
    std::vector<int> empires;
    std::vector<int> weights;
    for (int p = 0; p < ts.num_players; ++p) {
        if (pl.u8(p, kPlEliminated) != 0) {
            continue;
        }
        std::int16_t w = s16(pl.i16(p, kPlPopulation));
        if (pl.u8(p, kPlControl) == kHuman) {
            const int counts = w * r.human_weight_pct[ix(std::clamp(ts.difficulty, 0, 4))] / 100;
            w = r.fix_large_empires ? s16(std::min(counts, 0x7FFF)) : s16(counts);
        }
        if (pl.u8(p, kPlPickLuck) == 1) {
            w = s16(w / r.lucky_divisor);
        }
        empires.push_back(p);
        weights.push_back(w);
    }
    if (empires.empty()) {
        return -1;
    }
    // The weakest empire is spared; the others weigh the square of what they have above it. The smallest value is
    // looked up in the unchanged population, so a small human weight can be below it (original quirk).
    std::size_t weakest = 0;
    int least = 32000;
    for (std::size_t k = 0; k < empires.size(); ++k) {
        const int population = pl.i16(empires[k], kPlPopulation);
        if (population < least) {
            least = population;
            weakest = k;
        }
    }
    if (r.fix_counts_less && empires.size() > 1) {
        // Whoever counts less than the smallest empire is spared as well, instead of weighing the square of what he
        // lacks (#1797). When nobody is left, the one who counts most is the victim.
        const std::size_t most = ix(static_cast<int>(std::ranges::max_element(weights) - weights.begin()));
        const int counts_most = empires[most];
        for (std::size_t k = empires.size(); k-- > 0;) {
            if (k == weakest || weights[k] < least) {
                empires.erase(empires.begin() + static_cast<std::ptrdiff_t>(k));
                weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(k));
            }
        }
        if (empires.empty()) {
            return counts_most;
        }
    } else if (empires.size() > 1) {
        empires.erase(empires.begin() + static_cast<std::ptrdiff_t>(weakest));
        weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(weakest));
    } else {
        weights.clear();
    }
    for (int& w : weights) {
        w = lead_weight(w - least, r.fix_large_empires);
    }
    // 0x586D4: the weights are halved until their sum is below 0x200
    std::uint32_t total = 0;
    for (;;) {
        total = 0;
        for (const int w : weights) {
            total += static_cast<std::uint32_t>(w);
        }
        if (total < 0x200) {
            break;
        }
        for (int& w : weights) {
            w /= 2;
        }
    }
    if (total == 0) {
        return empires.front();
    }
    auto left = static_cast<std::int64_t>(ts.rng.rnd(total));
    std::size_t k = 0;
    left -= weights[0];
    while (left > 0 && k + 1 < weights.size()) {
        ++k;
        left -= weights[k];
    }
    OPENMOO2_LOG_TRACE("sim", "invaders: empire {} chosen among {} (weight sum {})", empires[k], empires.size(), total);
    return empires[k];
}

// A random star with a colony of the victim.
int invader_target_star(TurnState& ts, int victim) {
    std::vector<int> stars;
    for (int star = 0; star < ts.num_stars; ++star) {
        for (int orbit = 0; orbit < 5; ++orbit) {
            const int planet = ts.stars.i16(star, kStOrbit + 2 * orbit);
            const int colony = planet >= 0 ? ts.planets.i16(planet, kPlanetColony) : -1;
            if (colony != -1 && ts.colonies.u8(colony, kCoState) == 0 && ts.colonies.i8(colony, kCoOwner) == victim) {
                stars.push_back(star);
                break;
            }
        }
    }
    const auto n = static_cast<std::uint32_t>(stars.size());
    for (std::uint32_t k = 0; k < n / 2; ++k) {
        const std::size_t a = ts.rng.rnd(n) - 1;
        const std::size_t b = ts.rng.rnd(n) - 1;
        std::swap(stars[a], stars[b]);
    }
    int target = -1;
    for (std::uint32_t k = 0; k < n; ++k) {
        if (ts.rng.rnd(k + 1) == 1) {
            target = stars[k];
        }
    }
    OPENMOO2_LOG_TRACE("sim", "invaders: target star {} among {} stars of empire {}", target, n, victim);
    return target;
}

// Step 3 of a turn: income, attack test, victim, star, then the wave from the largest ships down.
bool invader_turn(TurnState& ts, const InvaderRules& r, const InvaderPlace& place) {
    InvaderState& s = ts.invaders;
    if (ts.options.invader_attacks == 0 || s.stopped != 0) {
        return false;
    }
    invader_economy(s, r, static_cast<int>(ts.stardate - kFirstTurn), ts.options.civilization_level, ts.difficulty);
    if (!invader_attack_due(s, r, ts.rng)) {
        return false;
    }
    s.pressure = 0;
    const int victim = invader_victim(ts, r);
    const int star = victim >= 0 ? invader_target_star(ts, victim) : -1;
    if (star < 0) {
        return false;  // a living empire has a star; the original would read outside its tables
    }
    OPENMOO2_LOG_DEBUG("sim", "invaders: wave to star {} of empire {}", star, victim);
    int leader = -1;
    for (int n = 0; n < r.wave_ships; ++n) {
        int size = kInvaderSizes - 1;
        while (size >= 0 && s.built[ix(size)] <= s.deployed[ix(size)]) {
            --size;
        }
        if (size < 0) {
            break;
        }
        const int slot = place(size, leader, star);
        if (slot == -1) {
            if (n == 0) {
                return false;  // no free ship slot: the wave is lost, the counter starts again
            }
            break;
        }
        leader = n == 0 ? slot : leader;
        s.deployed[ix(size)] = s16(s.deployed[ix(size)] + 1);
    }
    OPENMOO2_LOG_TRACE("sim", "invaders: wave left at {} for star {}", ts.stardate, star);
    s.last_attack = static_cast<std::uint32_t>(ts.stardate);
    return true;
}

// The design of an invader ship: fixed weapons per size, fixed systems and one device by difficulty.
std::array<std::uint8_t, 0x63> invader_design(const EmpireLayout& layout, int size, int difficulty,
                                              const std::string& name, const DesignRules* design,
                                              bool bombs_all_round) {
    struct Weapon {
        std::uint8_t id = 0;
        std::uint8_t count = 0;
        std::uint8_t arc = 0;
        std::uint8_t mods = 0;
        std::uint8_t ammo = 0;
    };
    static const std::array<std::vector<Weapon>, kInvaderDesigns> kWeapons{{
        {{4, 2, 1, 0, 0}, {0x18, 1, 0xF, 0, 0}},
        {{4, 3, 1, 0, 0}, {4, 1, 1, 2, 0}, {0x18, 1, 0xF, 0, 10}},
        {{4, 4, 1, 0, 0}, {4, 2, 1, 2, 0}, {0x18, 5, 0xF, 0, 10}, {0xD, 2, 0xF, 0, 0}, {0x1F, 3, 0xF, 0, 0}},
        {{4, 10, 1, 0, 0},
         {4, 4, 1, 2, 0},
         {0x18, 15, 1, 0, 10},
         {0xD, 2, 0xF, 0, 0},
         {4, 10, 1, 4, 0},
         {0xB, 4, 1, 0, 0}},
        {{4, 20, 1, 0, 0},
         {4, 5, 1, 2, 0},
         {0x18, 30, 1, 0, 10},
         {0xD, 3, 0xF, 0, 0},
         {4, 20, 1, 4, 0},
         {0xB, 5, 1, 2, 0},
         {0x25, 1, 0xF, 0, 0},
         {0x25, 12, 0xF, 0, 0}},
    }};
    // The device the difficulty 0..4 adds (0 = none).
    static constexpr std::array<std::array<std::uint8_t, 5>, kInvaderDesigns> kExtraDevice{{
        {0, 0, 0, 9, 9},
        {0, 0, 0, 9, 0x15},
        {0, 0, 9, 0x15, 0x26},
        {0, 9, 0x15, 0x26, 0x26},
        {9, 0x15, 0x26, 0x26, 0x26},
    }};
    constexpr int kBombs = 0x18;
    constexpr int kDrive = 5, kFullHullSpeed = 13;  // design.drive: column of the speed of hull class 0
    std::array<std::uint8_t, 0x63> d{};
    if (size < 0 || size >= kInvaderDesigns) {
        return d;
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(name.size(), 0x0F); ++i) {
        d[i] = static_cast<std::uint8_t>(name[i]);
    }
    d[0x10] = static_cast<std::uint8_t>(size);
    d[0x13] = kDrive;
    d[0x14] = 1;
    d[0x15] = 5;  // computer
    d[0x16] = 6;  // armour
    const auto device = [&d](int id) { d[ix(0x17 + (id >> 3))] |= static_cast<std::uint8_t>(1U << (id & 7)); };
    device(7);
    device(0x18);
    if (size > 2) {
        device(0x21);
        device(0x1A);
    }
    if (const int extra = kExtraDevice[ix(size)][ix(std::clamp(difficulty, 0, 4))]; extra != 0) {
        device(extra);
    }
    std::size_t at = 0x1C;
    for (const Weapon& w : kWeapons[ix(size)]) {
        d[at] = w.id;
        d[at + 2] = w.count;
        d[at + 3] = w.count;
        d[at + 4] = bombs_all_round && w.id == kBombs ? 0xF : w.arc;
        d[at + 5] = w.mods;
        d[at + 7] = w.ammo;
        at += 8;
    }
    d[0x5C] = static_cast<std::uint8_t>(size);
    d[0x5D] = static_cast<std::uint8_t>(layout.code(SpecialOwner::invaders));  // creating the ship sets the game's
    d[0x5E] = 0xF4;                                                            // cost field: 500
    d[0x5F] = 0x01;
    d[0x60] = design != nullptr ? static_cast<std::uint8_t>(design->drive[kDrive][ix(kFullHullSpeed + size)]) : 0;
    OPENMOO2_LOG_TRACE("sim", "invaders: design of size {} at difficulty {}", size, difficulty);
    return d;
}

// A destroyed ship leaves the counters.
void invader_ship_lost(InvaderState& s, int size, bool at_home) {
    if (size < 0 || size >= kInvaderSizes) {
        return;
    }
    OPENMOO2_LOG_TRACE("sim", "invaders: ship of size {} lost (at home {})", size, at_home);
    const auto drop = [size](auto& table) { table[ix(size)] = s16(std::max(table[ix(size)] - 1, 0)); };
    if (!at_home) {
        drop(s.built);
        drop(s.deployed);
        return;
    }
    drop(s.defense);
    if (s.built[ix(size)] > 0) {  // a ship kept for attacks takes the place
        drop(s.built);
        s.defense[ix(size)] = s16(s.defense[ix(size)] + 1);
    }
}

// A ship back from an attack can be sent again.
void invader_ship_home(InvaderState& s, int size) {
    if (size >= 0 && size < kInvaderSizes) {
        OPENMOO2_LOG_TRACE("sim", "invaders: ship of size {} is home again", size);
        s.deployed[ix(size)] = s16(std::max(s.deployed[ix(size)] - 1, 0));
    }
}

}  // namespace openmoo2::sim
