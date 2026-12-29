// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of map_counts.hpp and the reading of a turn's reports.
#include "openmoo2/sim/map_counts.hpp"

#include <algorithm>
#include <set>
#include <string_view>
#include <tuple>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kHighestSide = kLayout13.special_base + kSpecialOwners - 1;
constexpr int kHighestDetail = 0xFFFF;  // a star or a hull class

auto key(const MapCount& row) noexcept {
    return std::tuple{row.kind, row.who, row.whom, row.detail};
}
bool is_battle(MapCountKind kind) noexcept {
    return kind == MapCountKind::battle_won || kind == MapCountKind::battle_drawn;
}

// What the spies of the turn have done, from the records the espionage step leaves (espionage.cpp).
void count_spies(const std::vector<std::int64_t>& v, MapCounts& counts) {
    const auto at = [&v](std::size_t i) { return i < v.size() ? static_cast<int>(v[i]) : 0; };
    const auto word = [&at](std::size_t i) { return at(i) | at(i + 1) << 8; };
    constexpr int kOfTheThief = 1, kStolen = 0;  // the first of the two news of a deed; a theft, no sabotage
    constexpr int kSpyLost = 0x0A, kGuardsLost = 0x0B, kSpyHunter = 0x0F;
    switch (static_cast<EspEffectKind>(at(0))) {
        case EspEffectKind::news:
            if (at(1) == kOfTheThief && at(4) == kStolen) {
                counts.add(MapCountKind::theft, word(2), at(6));
            }
            break;
        case EspEffectKind::message:
            if (at(2) == kSpyLost) {
                counts.add(MapCountKind::spy_lost, at(1));
                counts.add(MapCountKind::spy_caught, word(4));
            } else if (at(2) == kGuardsLost) {
                counts.add(MapCountKind::spy_lost, at(1), -1, -1, word(4));
            }
            break;
        case EspEffectKind::message_leader:
            // Told to both sides: the one that has lost the spy counts.
            if (at(2) == kSpyHunter && at(1) == at(3)) {
                counts.add(MapCountKind::spy_lost, at(1));
                counts.add(MapCountKind::spy_caught, at(6));
            }
            break;
        default:
            break;
    }
}

}  // namespace

void MapCounts::add(MapCountKind kind, int who, int whom, int detail, std::int64_t n) {
    if (who < 0 || n < 1) {
        return;
    }
    MapCount row{.kind = kind, .who = who, .whom = whom, .detail = detail};
    auto at = std::ranges::lower_bound(rows_, key(row), {}, key);
    if (at == rows_.end() || key(*at) != key(row)) {
        if (rows_.size() >= kMostMapCounts && is_battle(kind) && detail >= 0) {
            add(kind, who, whom, -1, n);  // counted all the same, only not for its star
            return;
        }
        if (rows_.size() >= kMostMapCounts + kSpareMapCounts) {
            OPENMOO2_LOG_WARN("sim", "campaign: the table of the counts is full with {} rows", rows_.size());
            return;
        }
        at = rows_.insert(at, row);
    }
    at->n = std::min(at->n + std::min(n, kHighestMapCount), kHighestMapCount);
}

std::int64_t MapCounts::sum(MapCountKind kind, int who, int whom, int detail, int from) const noexcept {
    std::int64_t out = 0;
    for (const MapCount& row : rows_) {
        if (row.kind == kind && (who < 0 || row.who == who) && (whom < 0 || row.whom == whom) &&
            (detail < 0 || row.detail == detail) && row.detail >= from) {
            out += row.n;
        }
    }
    return out;
}

bool MapCounts::take(const MapCount& row) {
    const bool valid = static_cast<std::size_t>(row.kind) < kMapCountKinds && row.who >= 0 && row.who <= kHighestSide &&
                       row.whom >= -1 && row.whom <= kHighestSide && row.detail >= -1 && row.detail <= kHighestDetail &&
                       row.n >= 1 && row.n <= kHighestMapCount;
    if (!valid || rows_.size() >= kMostMapCounts + kSpareMapCounts ||
        (!rows_.empty() && key(rows_.back()) >= key(row))) {
        return false;
    }
    rows_.push_back(row);
    return true;
}

void count_turn(const TurnState& game, MapCounts& counts) {
    std::set<int> hungry;
    for (const TurnEffect& e : game.effects) {
        const std::string_view source = e.source;
        if (source == kMapCountEffect && e.v.size() >= 4) {
            counts.add(static_cast<MapCountKind>(e.v[0]), static_cast<int>(e.v[1]), static_cast<int>(e.v[2]),
                       static_cast<int>(e.v[3]));
        } else if (source == "espionage" && !e.v.empty()) {
            count_spies(e.v, counts);
        } else if (const auto told = message_of(e)) {
            // The report the player reads: a colony starves, and food is what is missing (byte 4), not industry.
            const auto& [empire, m] = *told;
            if (m.kind == static_cast<int>(MessageKind::colony) &&
                m.u8(3) == static_cast<int>(ColonyNote::starvation) && m.u8(4) > 0) {
                hungry.insert(empire);
            }
        }
    }
    for (const int empire : hungry) {
        counts.add(MapCountKind::hungry_turn, empire);
    }
}

}  // namespace openmoo2::sim
