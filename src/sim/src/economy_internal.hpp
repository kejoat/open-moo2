// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small helpers shared by the economy sources (not part of the public interface).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/economy_rules.hpp"

namespace openmoo2::sim::econ {

// Own-name offsets of the colony record (docs/re/economy.md).
inline constexpr int cOwner = 0x00, cPlanet = 0x02, cInactive = 0x06, cMorale = 0x07, cPollution = 0x08, cPops = 0x0A,
                     cSpecialty = 0x0B, cPopList = 0x0C, cGrowthAcc = 0xB4, cGrowth = 0xC8, cAge = 0xDC,
                     cFoodPerFarmer = 0xDD, cIndustryPerWorker = 0xDE, cResearchPerScientist = 0xDF, cHasFood = 0xE0,
                     cEffectiveType = 0xE2, cFood = 0xE7, cIndustry = 0xE9, cResearch = 0xEB, cBc = 0xED,
                     cFoodUpkeep = 0xEF, cIndustryUpkeep = 0xF0, cBcUpkeep = 0xF2, cFoodReceived = 0xF3,
                     cIndustryUsed = 0xF5, cBcNetNegated = 0xF9, cAiBonus = 0xFB, cFoodGroup = 0xFC,
                     cIndustryGroup = 0x100, cFoodByRace = 0x104, cIndustryByRace = 0x10C, cReplicated = 0x114,
                     cQueue0 = 0x115, cQueue1 = 0x117, cBuilt = 0x123, cProgress = 0x125, cTax = 0x127,
                     cAutobuild = 0x129, cCarry = 0x12C, cIntegrationProgress = 0x12E, cIntegrationState = 0x12F,
                     cInfantry = 0x130, cTanks = 0x132, cTankCounter = 0x134, cInfantryCounter = 0x135,
                     cBuildings = 0x136;

// The words a colony's list has. A 43rd one would lie on the growth numbers behind the list, and a save with it is
// refused (save/links.hpp), so nobody gets in.
inline constexpr int kPopPlaces = 42;

inline constexpr int jobFood = 0, jobIndustry = 1, jobResearch = 2;

// Technology ids the pass tests (player byte +0x117 + id == 3).
inline constexpr int techFoodOnBarren = 0x1D, techResearchPlus1 = 0x54, techIndustryPlus1 = 0x6C,
                     techPollutionX2 = 0x71, techTaxHalf = 0x4B, techMoraleLowGov = 0x93, techMoralePlus4 = 0xC3,
                     techCommand3 = 0x5B, techCommand2 = 0xB0, techCommand1 = 0xB4, techPopPlus5 = 0x03,
                     techGrowth50 = 0xC1, techGrowth25 = 0x6B;

inline constexpr int eventPlague = 16, eventBoom = 17, eventBlackout = 25, eventResearchStop = 24;

// C division truncates toward zero, as the original's idiv; a zero divisor (not reachable with valid data) gives 0
// instead of a trap.
[[nodiscard]] constexpr std::int64_t tdiv(std::int64_t a, std::int64_t b) noexcept {
    return b == 0 ? 0 : a / b;
}
[[nodiscard]] constexpr int s16(std::int64_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(v)));
}
// A byte that holds a star number, 0xFF = none (-1). Read unsigned: a larger Remake galaxy (#163) has stars from 128
// on; with the original's 72 stars the value equals the signed read.
[[nodiscard]] constexpr int star_byte(std::int64_t v) noexcept {
    const int b = static_cast<int>(v & 0xFF);
    return b == 0xFF ? -1 : b;
}
[[nodiscard]] constexpr int s8(std::int64_t v) noexcept {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(static_cast<std::uint64_t>(v)));
}
[[nodiscard]] constexpr int td(std::int64_t a, std::int64_t b) noexcept {
    return static_cast<int>(tdiv(a, b));
}
// Overloads for int arguments: the expression stays 32-bit (no implicit widening of a product); the mixed forms
// keep calls with one 64-bit and one 32-bit argument unambiguous.
[[nodiscard]] constexpr int td(int a, int b) noexcept {
    return b == 0 ? 0 : a / b;
}
[[nodiscard]] constexpr int td(std::int64_t a, int b) noexcept {
    return td(a, static_cast<std::int64_t>(b));
}
[[nodiscard]] constexpr int td(int a, std::int64_t b) noexcept {
    return td(static_cast<std::int64_t>(a), b);
}
[[nodiscard]] constexpr int s16(int v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v));
}
// A game with room for more ships and colonies than the original (#1382).
inline bool longer_table(const RecordTable& ships) {
    return ships.count() > kShipSlotCount;
}
// A sum for a field of 16 bits. 500 ships and 250 colonies stay within it, so the original just cuts; four times as
// many could turn a debt into money, so there the sum stops at the end of the field.
inline std::int64_t sum_held(const RecordTable& ships, std::int64_t sum) {
    return longer_table(ships) ? std::clamp<std::int64_t>(sum, -0x8000, 0x7FFF) : sum;
}

// Level from experience (leaders.level_start: 60, 150, 300, 500): 0..4, and 5 from the last start (1000) with the
// famous pick.
[[nodiscard]] inline int leader_level(const EconomyRules& rules, int experience, bool famous) {
    const int e = s16(experience);
    for (int level = 0; level < 4; ++level) {
        if (e < rules.level_start[static_cast<std::size_t>(level) + 1]) {
            return level;
        }
    }
    return (e >= rules.level_start[5] && famous) ? 5 : 4;
}

// Table lookup that clamps a damaged index instead of reading outside the table.
template <std::size_t N>
[[nodiscard]] constexpr int pick(const std::array<std::int32_t, N>& a, int i) noexcept {
    const std::size_t k = i < 0 ? 0 : (static_cast<std::size_t>(i) >= N ? N - 1 : static_cast<std::size_t>(i));
    return a[k];
}

}  // namespace openmoo2::sim::econ

namespace openmoo2::sim::econ {

// Own-name offsets of the player record.
inline constexpr int pKind = 0x28, pCapitalPlanet = 0x29, pTaxPercent = 0x31, pGovernment = 0x89F, pGrowthPick = 0x8A0,
                     pFoodPick = 0x8A1, pIndustryPick = 0x8A2, pResearchPick = 0x8A3, pTaxPick = 0x8A4,
                     pLightGravity = 0x8A9, pHeavyGravity = 0x8AA, pWaterDweller = 0x8AB, pUnderground = 0x8AC,
                     pHalfUpkeep = 0x8B0, pNoFoodUpkeep = 0x8B1, pPollutionProof = 0x8B6, pTradePick = 0x8B7,
                     pFamous = 0x8BD, pTech = 0x117, pTreasury = 0x32;

}  // namespace openmoo2::sim::econ
