// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/custom_race.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::size_t kLowGravity = 0;
constexpr std::size_t kHighGravity = 1;
constexpr std::size_t kRichHome = 5;
constexpr std::size_t kPoorHome = 6;
constexpr std::size_t kUncreative = 12;
constexpr std::size_t kCreative = 13;

// The ability that cannot be taken together with `index`, or kAbilityOptions.
std::size_t partner(std::size_t index) noexcept {
    switch (index) {
        case kLowGravity:
            return kHighGravity;
        case kHighGravity:
            return kLowGravity;
        case kRichHome:
            return kPoorHome;
        case kPoorHome:
            return kRichHome;
        case kUncreative:
            return kCreative;
        case kCreative:
            return kUncreative;
        default:
            return kAbilityOptions;
    }
}

int stat_cost(const RaceRules& r, std::size_t group, std::size_t option) noexcept {
    return r.stat_cost[group][option];
}

}  // namespace

CustomRace CustomRace::from_picks(const std::array<std::int8_t, kPickBytes>& picks) noexcept {
    CustomRace c;
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        c.stat[g] = static_cast<std::uint8_t>(picks[1 + g] >= 1 && picks[1 + g] <= 3 ? picks[1 + g] : 0);
    }
    c.government = static_cast<std::uint8_t>((picks[0] / 2) % static_cast<int>(kGovernments));
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (a == kPoorHome) {
            c.ability[a] = picks[15] < 0;
        } else {
            const std::size_t k = 10 + a - (a > kPoorHome ? 1 : 0);
            c.ability[a] = picks[k] > 0;
        }
    }
    return c;
}

std::array<std::int8_t, kPickBytes> CustomRace::to_picks() const noexcept {
    std::array<std::int8_t, kPickBytes> p{};
    p[0] = static_cast<std::int8_t>(2 * government);
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        p[1 + g] = static_cast<std::int8_t>(stat[g]);
    }
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (!ability[a]) {
            continue;
        }
        if (a == kPoorHome) {
            p[15] = -1;
        } else {
            p[10 + a - (a > kPoorHome ? 1 : 0)] = 1;
        }
    }
    return p;
}

int CustomRace::picks_left(const RaceRules& rules) const noexcept {
    int left = kCustomRaceBudget;
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        if (stat[g] != 0) {
            left -= stat_cost(rules, g, stat[g] - 1U);
        }
    }
    left -= rules.government_cost[government % kGovernments];
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (ability[a]) {
            left -= rules.ability_cost[a];
        }
    }
    return left;
}

int CustomRace::score_percent(const RaceRules& rules) const noexcept {
    const int score = 100 + 10 * picks_left(rules);
    return score < 0 ? 0 : score;  // the screen shows 0 % for any deeper overspending (verified)
}

PickLook CustomRace::stat_look(const RaceRules& rules, std::size_t group, std::size_t option) const noexcept {
    if (stat[group] == option + 1) {
        return PickLook::selected;
    }
    // Replacing the option taken in the group gives its cost back.
    const int refund = stat[group] != 0 ? stat_cost(rules, group, stat[group] - 1U) : 0;
    return stat_cost(rules, group, option) - refund > picks_left(rules) ? PickLook::disabled : PickLook::available;
}

PickLook CustomRace::government_look(const RaceRules& rules, std::size_t index) const noexcept {
    if (government == index) {
        return PickLook::selected;
    }
    const int refund = rules.government_cost[government % kGovernments];
    return rules.government_cost[index] - refund > picks_left(rules) ? PickLook::disabled : PickLook::available;
}

PickLook CustomRace::ability_look(const RaceRules& rules, std::size_t index) const noexcept {
    if (ability[index]) {
        return PickLook::selected;
    }
    const std::size_t other = partner(index);
    const int refund = other < kAbilityOptions && ability[other] ? rules.ability_cost[other] : 0;
    return rules.ability_cost[index] - refund > picks_left(rules) ? PickLook::disabled : PickLook::available;
}

void CustomRace::click_stat(std::size_t group, std::size_t option) noexcept {
    stat[group] = stat[group] == option + 1 ? std::uint8_t{0} : static_cast<std::uint8_t>(option + 1);
}

void CustomRace::click_government(std::size_t index) noexcept {
    government = static_cast<std::uint8_t>(index);
}

void CustomRace::click_ability(std::size_t index) noexcept {
    if (ability[index]) {
        ability[index] = false;
        return;
    }
    const std::size_t other = partner(index);
    if (other < kAbilityOptions) {
        ability[other] = false;
    }
    ability[index] = true;
}

void CustomRace::clear() noexcept {
    *this = CustomRace{};
}

}  // namespace openmoo2::sim
