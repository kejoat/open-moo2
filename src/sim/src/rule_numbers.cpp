// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Formulas that the rules and the encyclopedia share (rule_numbers.hpp).
#include "openmoo2/sim/rule_numbers.hpp"

#include <algorithm>

namespace openmoo2::sim {

int price_to_buy(const EconomyRules& rules, int cost, int done) noexcept {
    if (done >= cost) {
        return 0;
    }
    const int half = cost / 2;
    const int tenth = cost / 10;
    if (done >= half) {
        return (cost - done) * rules.buy_rate[0];
    }
    const int total = (cost - half) * rules.buy_rate[0];
    if (done < tenth) {
        return total + (half - tenth) * rules.buy_rate[1] + (tenth - done) * rules.buy_rate[2];
    }
    return total + (half - done) * rules.buy_rate[1];
}

int int_sqrt(std::int64_t value) noexcept {
    const auto x = static_cast<std::uint32_t>(value);
    if (x >= 0xFFFE0001U) {
        return 0xFFFF;
    }
    std::uint32_t lo = x <= 0xFFFFU ? 0U : 0x100U;
    std::uint32_t hi = x <= 0xFFFFU ? 0x100U : 0xFFFFU;
    while (lo + 1 < hi) {
        const std::uint32_t mid = (lo + hi) / 2;
        if (static_cast<std::uint64_t>(mid) * mid <= x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return static_cast<int>(lo);
}

int natural_growth(int most, int all, int people) noexcept {
    return most == 0 ? 0 : int_sqrt(static_cast<std::int64_t>(most - all) * people * 2000 / most);
}

// 40 near by, one more for each percent the distance takes, at most 95: the distance never costs more than 55. The
// weaker steps let two thirds or one third of that count. The hits are spread over the damage of the weapon as before.
int beam_threshold(DistanceWeight weight, int to_hit) noexcept {
    constexpr int kNearBy = 40;
    const int full = std::min(kNearBy - to_hit, 95);
    const int thirds = weight == DistanceWeight::very_weak ? 1 : (weight == DistanceWeight::weak ? 2 : 3);
    return full <= kNearBy ? full : kNearBy + (full - kNearBy) * thirds / 3;
}

// 1.31 lets the whole advantage over the defence make up for the distance, and its threshold ends at 95: 94 points more
// hit at every distance. With the stronger steps, what is above a sure hit near by counts half against the distance,
// and with the strongest one the distance takes a quarter more. The chance is never above the original's, so only
// throws that hit there become misses here; the others keep their roll, and with it the damage they do in the original.
int beam_least_throw(DistanceWeight weight, int advantage, int to_hit) noexcept {
    const bool most = weight == DistanceWeight::very_strong;
    if (!most && weight != DistanceWeight::strong) {
        return 1;
    }
    if (most && to_hit < 0) {
        to_hit = to_hit * 5 / 4;
    }
    const int near_by = 61 + advantage;  // percent
    const int chance = std::min(near_by, 100) + std::max(near_by - 100, 0) / 2 + to_hit;
    return 101 - std::clamp(chance, 5, 100);
}

// The throws from beam_least_throw on whose roll reaches the threshold; the last five always count as 100.
int beam_chance(DistanceWeight weight, int advantage, int to_hit) noexcept {
    const int threshold = beam_threshold(weight, to_hit);
    int hits = 0;
    for (int thrown = beam_least_throw(weight, advantage, to_hit); thrown <= 100; ++thrown) {
        hits += thrown > 95 || thrown + advantage >= threshold ? 1 : 0;
    }
    return hits;
}

}  // namespace openmoo2::sim
