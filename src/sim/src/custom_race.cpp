// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/custom_race.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::size_t kLightGravity = 0;
constexpr std::size_t kHeavyGravity = 1;
constexpr std::size_t kRichHome = 5;
constexpr std::size_t kPoorHome = 6;
constexpr std::size_t kRandomResearch = 12;
constexpr std::size_t kFreeResearch = 13;
constexpr std::size_t kRockEater = 9;
constexpr std::size_t kFoodGroup = 1;  // stat groups: growth, food, industry, ...

// The ability that cannot be taken together with `index`, or kAbilityOptions.
std::size_t partner(std::size_t index) noexcept {
    switch (index) {
        case kLightGravity:
            return kHeavyGravity;
        case kHeavyGravity:
            return kLightGravity;
        case kRichHome:
            return kPoorHome;
        case kPoorHome:
            return kRichHome;
        case kRandomResearch:
            return kFreeResearch;
        case kFreeResearch:
            return kRandomResearch;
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

int CustomRace::penalties(const RaceRules& rules) const noexcept {
    int sum = 0;
    const auto add = [&sum](int cost) {
        if (cost < 0) {
            sum -= cost;
        }
    };
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        if (stat[g] != 0) {
            add(stat_cost(rules, g, stat[g] - 1U));
        }
    }
    add(rules.government_cost[government % kGovernments]);
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (ability[a]) {
            add(rules.ability_cost[a]);
        }
    }
    return sum;
}

namespace {
// The click is kept only while it does not go beyond the penalty limit; a click that lowers the sum is always kept.
CustomRace::Click keep_or_undo(CustomRace& race, const CustomRace& before, const RaceRules& rules,
                               CustomRace* applied) noexcept {
    const int after = race.penalties(rules);
    if (after > kCustomRacePenaltyLimit && after > before.penalties(rules)) {
        if (applied != nullptr) {
            *applied = race;
        }
        race = before;
        return CustomRace::Click::refused_penalties;
    }
    return CustomRace::Click::done;
}
}  // namespace

CustomRace::Click CustomRace::click_stat(const RaceRules& rules, std::size_t group, std::size_t option,
                                         CustomRace* applied) noexcept {
    if (group == kFoodGroup && ability[kRockEater]) {
        if (applied != nullptr) {
            *applied = *this;
        }
        return Click::refused_rock_eater;
    }
    const CustomRace before = *this;
    stat[group] = stat[group] == option + 1 ? std::uint8_t{0} : static_cast<std::uint8_t>(option + 1);
    return keep_or_undo(*this, before, rules, applied);
}

CustomRace::Click CustomRace::click_government(const RaceRules& rules, std::size_t index,
                                               CustomRace* applied) noexcept {
    const CustomRace before = *this;
    government = static_cast<std::uint8_t>(index);
    return keep_or_undo(*this, before, rules, applied);
}

CustomRace::Click CustomRace::click_ability(const RaceRules& rules, std::size_t index, CustomRace* applied) noexcept {
    const CustomRace before = *this;
    if (ability[index]) {
        ability[index] = false;
        return Click::done;
    }
    const std::size_t other = partner(index);
    if (other < kAbilityOptions) {
        ability[other] = false;
    }
    ability[index] = true;
    if (index == kRockEater) {
        stat[kFoodGroup] = 0;
    }
    return keep_or_undo(*this, before, rules, applied);
}

void CustomRace::clear() noexcept {
    *this = CustomRace{};
}

}  // namespace openmoo2::sim
