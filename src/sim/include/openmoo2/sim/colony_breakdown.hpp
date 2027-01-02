// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a colony's morale, money, food, industry and research consist of: the boxes of the colony screen
// (docs/re/colony-screen.md "Where the numbers come from"). Values only; the app adds the words.
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/kept16.hpp"

namespace openmoo2::sim {

// In steps of the morale field: one step is 5 percent.
struct MoraleBreakdown {
    bool none = false;  // the government knows no morale: `government` is the field's value
    int government = 0;
    bool no_barracks = false;  // the government's value is the one without barracks
    int no_capital = 0;
    int mixed_races = 0;
    int building2 = 0;   // building 2, only without 22
    int building22 = 0;  // building 22
    int low_government_tech = 0;
    int tech = 0;
    int buildings = 0;  // all others together (Economy::building_parts names them)
    int leader = 0;
    [[nodiscard]] int total() const noexcept {
        return government + no_capital + mixed_races + building2 + building22 + low_government_tech + tech + buildings +
               leader;
    }
    // What the turn counts: the total in one signed byte; only a mod goes past its ends (#2260).
    [[nodiscard]] int counted() const noexcept { return total() < -128 ? -128 : (total() > 127 ? 127 : total()); }
};

// The parts of a colony's BC.
struct MoneyBreakdown {
    int tax = 0;
    int morale = 0;
    int special = 0;
    int leader = 0;
    int tech = 0;
    int buildings = 0;  // all together (building_money names them)
    int government = 0;
    int trade = 0;
    int industry_tax = 0;
    bool stops = false;  // the game has numbers of its own: the sum ends at 16 bits (EconomyRules::stop_sums)
    // BC of the colony: all parts together.
    [[nodiscard]] int total() const noexcept {
        return tax + morale + special + leader + tech + buildings + government + trade + industry_tax;
    }
    // What the turn counts.
    [[nodiscard]] int counted() const noexcept { return static_cast<int>(within16(stops, total())); }
};

// What a percentage gives of the taxes and the planet's special: each one alone, rounded down.
[[nodiscard]] constexpr int money_percent(int of, int percent) noexcept {
    return static_cast<int>(static_cast<std::int64_t>(of) * percent / 100);
}

// One of the three jobs. The parts of a colonist's base value are summed over all who work in the job: food in half
// units, industry and research in whole ones. What depends on the base values is counted in parts of a unit: 40 to one
// food, 20 to one industry or research.
struct JobBreakdown {
    int base = 0;
    int water_dwellers = 0;                 // food
    int special = 0;                        // research: the planet's special
    int empire_tech = 0;                    // research: the technology that adds one for the owner's own race
    std::array<int, wide::kSlots> races{};  // by empire
    int natives = 0;
    int androids = 0;
    std::vector<std::pair<int, int>> techs{};      // technology, value
    std::vector<std::pair<int, int>> buildings{};  // building, value; the highest number first

    int parts = 20;  // the parts of a unit
    int gravity = 0;
    int conquered = 0;
    int blockade = 0;
    int morale = 0;
    int government = 0;
    int leader = 0;

    std::vector<std::pair<int, int>> whole{};  // building, value: what does not depend on the colonists
    int deep_mining = 0;
    int pollution = 0;
    int replicated = 0;           // food made from industry
    int replicated_industry = 0;  // and the industry it took
    int taxed = 0;                // industry the empire takes as money
    int total = 0;
};

}  // namespace openmoo2::sim
