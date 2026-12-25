// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Step 50 of the turn: the per-turn history record (the data of the history graphs).
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kHistoryLen = 350;         // entries per graph array
constexpr int kPlayerPop = 0xA6;         // s16 total population
constexpr int kPlayerKnownCost = 0x224;  // u32 summed cost of the known technologies
constexpr int kColonyOwner = 0;
constexpr int kColonyState = 6;          // the colony is counted only while this byte is 0
constexpr int kColonyBuildings = 0x136;  // one flag byte per building id 0..48
constexpr int kShipMode = 0x64;
constexpr int kShipOwner = 0x63;
constexpr int kShipSize = 0x10;
// Graph arrays in the player record, in the order of the scales: population, buildings, ships, known technology.
constexpr int kGraphOffset[4] = {0xB9B, 0xCF9, 0x8DF, 0xA3D};
constexpr std::uint32_t kScaleLimit = 250;  // a value / scale must fit this

}  // namespace

// Building cost per empire (0xE2671): the colonies of an empire with the state byte 0.
PerEmpire<std::uint32_t> building_worth(const TurnState& ts, const EconomyRules& eco) {
    const EmpireLayout& lay = layout_of(ts.players);
    PerEmpire<std::uint32_t> worth{};
    for (int c = ts.num_colonies - 1; c >= 0; --c) {
        const int owner = ts.colonies.i8(c, kColonyOwner);
        if (!lay.empire(owner) || ts.colonies.u8(c, kColonyState) != 0) {
            continue;
        }
        for (int b = 0; b < static_cast<int>(kEconomyBuildingIds); ++b) {
            if (ts.colonies.u8(c, kColonyBuildings + b) != 0) {
                worth[static_cast<std::size_t>(owner)] +=
                    static_cast<std::uint32_t>(eco.building_cost[static_cast<std::size_t>(b)]);
            }
        }
    }
    return worth;
}

// One entry per empire in each of the four graphs (population, buildings, ships, technology), scaled to a byte.
void record_history(TurnState& ts, const EconomyRules& eco) {
    const EmpireLayout& lay = layout_of(ts.players);
    std::uint32_t val[4][kMostEmpires] = {};
    const int np = std::min(ts.num_players, lay.slots);

    std::ranges::copy(building_worth(ts, eco), val[1]);
    // Ship strength: 10 << (size class + 1) per ship in mode 0 or 1, summed by owner.
    for (int s = 0; s < ts.num_ships; ++s) {
        const int owner = ts.ships.i8(s, kShipOwner);
        if (ts.ships.i8(s, kShipMode) <= 1 && lay.empire(owner)) {
            const auto shift = static_cast<unsigned>(ts.ships.u8(s, kShipSize) + 1) & 31U;
            val[2][owner] += (1U << shift) * 10U;
        }
    }
    // Scales: stored in the save (at least 1), only ever raised so that every value / scale <= 250.
    std::array<std::uint32_t, 4> scale{};
    for (std::size_t g = 0; g < 4; ++g) {
        scale[g] = std::max<std::uint32_t>(ts.history_scale[g], 1);
    }
    const std::array<std::uint32_t, 4> stored = scale;
    for (int p = 0; p < np; ++p) {
        val[0][p] = static_cast<std::uint32_t>(static_cast<std::int32_t>(ts.players.i16(p, kPlayerPop)));
        val[3][p] = static_cast<std::uint32_t>(ts.players.u32(p, kPlayerKnownCost));
        for (std::size_t g = 0; g < 4; ++g) {
            // The original wraps the scale at 16 bits and would divide by zero; stop at the largest scale instead.
            while (val[g][p] / scale[g] > kScaleLimit && scale[g] < 0xFFFF) {
                ++scale[g];
            }
        }
    }
    for (int p = 0; p < np; ++p) {
        for (std::size_t g = 0; g < 4; ++g) {
            val[g][p] /= scale[g];
        }
    }
    // A raised scale rewrites the old entries.
    const bool changed = scale != stored;
    const int idx = ts.history_index;
    OPENMOO2_LOG_TRACE("sim", "history entry {} of {} empires, scales changed: {}", idx, np, changed);
    for (int p = 0; p < np; ++p) {
        for (std::size_t g = 0; g < 4; ++g) {
            const int base = kGraphOffset[g];
            if (changed) {
                // Old entries keep their meaning: value * old scale / new scale (32-bit arithmetic).
                for (int j = 0; j < kHistoryLen; ++j) {
                    const auto old = static_cast<std::uint32_t>(ts.players.u8(p, base + j));
                    ts.players.w8(p, base + j, static_cast<std::int64_t>((stored[g] * old) / scale[g]));
                }
            }
            if (idx < kHistoryLen) {
                ts.players.w8(p, base + idx, static_cast<std::int64_t>(val[g][p]));
            }
        }
    }
    for (std::size_t g = 0; g < 4; ++g) {
        ts.history_scale[g] = static_cast<std::uint16_t>(scale[g]);
    }
    ts.history_index = static_cast<std::uint16_t>(idx + 1 >= kHistoryLen ? 0 : idx + 1);
}

}  // namespace openmoo2::sim
