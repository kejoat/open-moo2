// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The race picks screen's rules (custom_race.hpp): points left, what each option looks like and what a click does.
#include "openmoo2/sim/custom_race.hpp"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

namespace openmoo2::sim {
namespace {

// Indexes of the abilities with a special rule.
constexpr std::size_t kLightGravity = 0;
constexpr std::size_t kHeavyGravity = 1;
constexpr std::size_t kRichHome = 5;
constexpr std::size_t kPoorHome = 6;
constexpr std::size_t kRandomResearch = 12;
constexpr std::size_t kFreeResearch = 13;
constexpr std::size_t kMachineBody = 8;
constexpr std::size_t kRockEater = 9;
constexpr std::size_t kDiplomacyMalus = 10;
constexpr std::size_t kDiplomacyBonus = 11;
constexpr std::size_t kFoodGroup = 1;  // stat groups: growth, food, industry, ...

int stat_cost(const RaceRules& r, std::size_t group, std::size_t option) noexcept {
    return r.stat_cost[group][option];
}

// Whether an option of this cost would take the penalties beyond their limit. The original asks every option, also
// those that cost picks: that only shows while a refusal box stands, when the screen displays the state of the refused
// click (penalties 14: the options of cost 0 to 3 look closed).
bool beyond_limit(const CustomRace& race, const RaceRules& rules, int cost) noexcept {
    return race.penalties(rules) - cost > race.limits.give_back;
}

bool bit(std::uint32_t bits, std::size_t index) noexcept {
    return (bits >> index & 1U) != 0;
}

}  // namespace

// The ability that excludes this one; kAbilityOptions = none.
std::size_t CustomRace::opposite(std::size_t index) noexcept {
    switch (index) {
        case kLightGravity:
            return kHeavyGravity;
        case kHeavyGravity:
            return kLightGravity;
        case kRichHome:
            return kPoorHome;
        case kPoorHome:
            return kRichHome;
        case kMachineBody:
            return kRockEater;
        case kRockEater:
            return kMachineBody;
        case kDiplomacyMalus:
            return kDiplomacyBonus;
        case kDiplomacyBonus:
            return kDiplomacyMalus;
        case kRandomResearch:
            return kFreeResearch;
        case kFreeResearch:
            return kRandomResearch;
        default:
            return kAbilityOptions;
    }
}

std::optional<int> chosen_race_picks(std::span<const std::string> enabled) noexcept {
    // In the order of the window's clicks (rule_options.cpp): of two in a file changed by hand both take the same.
    constexpr std::array<std::pair<std::string_view, int>, 6> kBudgets{{{"opt.newgame.race_picks_15", 15},
                                                                        {"opt.newgame.race_picks_20", 20},
                                                                        {"opt.newgame.race_picks_25", 25},
                                                                        {"opt.newgame.race_picks_30", 30},
                                                                        {"opt.newgame.race_picks_0", 0},
                                                                        {"opt.newgame.race_picks_5", 5}}};
    for (const auto& [id, picks] : kBudgets) {
        if (std::ranges::find(enabled, id) != enabled.end()) {
            return picks;
        }
    }
    return std::nullopt;
}

RaceLimits race_limits_of(std::span<const std::string> enabled) noexcept {
    RaceLimits limits{};
    if (const std::optional<int> picks = chosen_race_picks(enabled)) {
        limits.picks = *picks;
        limits.score_from_original = true;
    }
    return limits;
}

std::array<std::uint8_t, 64> race_cost_record(const RaceRules& rules) noexcept {
    constexpr std::size_t kGovernmentAt = 27, kAbilityAt = 31, kSteps = 3;
    std::array<std::uint8_t, 64> out{};
    const auto put = [&out](std::size_t at, std::int32_t cost) { out[at] = static_cast<std::uint8_t>(cost); };
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        for (std::size_t o = 0; o < kSteps; ++o) {
            put(kSteps * g + o, rules.stat_cost[g][o]);
        }
    }
    for (std::size_t g = 0; g < kGovernments; ++g) {
        put(kGovernmentAt + g, rules.government_cost[g]);
    }
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        put(kAbilityAt + a, rules.ability_cost[a]);
    }
    return out;
}

bool any_race_fits(const RaceRules& rules, const RaceLimits& limits) {
    // What the weak sides can give back in all: one step of each group, one ability of each pair.
    std::vector<bool> sums(static_cast<std::size_t>(std::max(limits.give_back, 0)) + 1, false);
    sums[0] = true;
    const auto add_one_of = [&](std::initializer_list<int> costs) {
        std::vector<bool> next = sums;
        for (const int cost : costs) {
            for (std::size_t at = 0; cost < 0 && at + static_cast<std::size_t>(-cost) < sums.size(); ++at) {
                next[at + static_cast<std::size_t>(-cost)] = next[at + static_cast<std::size_t>(-cost)] || sums[at];
            }
        }
        sums = std::move(next);
    };
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        const auto cost = [&](std::size_t option) {
            return bit(limits.stat[g], option) ? 0 : static_cast<int>(rules.stat_cost[g][option]);
        };
        add_one_of({cost(0), cost(1), cost(2)});
    }
    const auto ability = [&](std::size_t a) {
        return a >= kAbilityOptions || bit(limits.ability, a) ? 0 : static_cast<int>(rules.ability_cost[a]);
    };
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (const std::size_t other = CustomRace::opposite(a); other > a) {
            add_one_of({ability(a), ability(other)});
        }
    }
    for (std::size_t g = 0; g < kGovernments; ++g) {
        for (std::size_t back = 0; back < sums.size() && !bit(limits.government, g); ++back) {
            const int cost = rules.government_cost[g], given = static_cast<int>(back) + std::max(-cost, 0);
            if (sums[back] && given <= limits.give_back && cost - static_cast<int>(back) <= limits.picks) {
                return true;
            }
        }
    }
    return false;
}

void RaceLimits::close(int pick, std::optional<int> option) noexcept {
    constexpr int kGroups = static_cast<int>(kStatGroups), kHome = 15, kFirstAbility = 10;
    constexpr std::uint8_t kAll = 0x0F;
    if (pick == 0) {
        government |= option ? static_cast<std::uint8_t>(1U << static_cast<unsigned>(*option)) : kAll;
    } else if (pick >= 1 && pick <= kGroups) {
        stat[static_cast<std::size_t>(pick - 1)] |=
            option ? static_cast<std::uint8_t>(1U << static_cast<unsigned>(*option - 1)) : kAll;
    } else if (pick == kHome) {
        ability |= (option.value_or(1) > 0 ? 1U << kRichHome : 0U) | (option.value_or(-1) < 0 ? 1U << kPoorHome : 0U);
    } else if (pick >= kFirstAbility && pick < static_cast<int>(kPickBytes)) {
        // The poor home shares its byte with the rich one, so the abilities behind it stand one further.
        ability |= 1U << static_cast<unsigned>(pick - kFirstAbility + (pick > kHome ? 1 : 0));
    }
}

// The player record's pick bytes and back: byte 0 the government, 1..9 the stat groups, then one per ability.
CustomRace CustomRace::from_picks(const std::array<std::int8_t, kPickBytes>& picks) noexcept {
    CustomRace c;
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        c.stat[g] = static_cast<std::uint8_t>(picks[1 + g] >= 1 && picks[1 + g] <= 3 ? picks[1 + g] : 0);
    }
    c.government = static_cast<std::uint8_t>(static_cast<std::uint8_t>(picks[0]) / 2U % kGovernments);  // always one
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

// Points left of the budget and the score multiplier they give.
int CustomRace::picks_left(const RaceRules& rules) const noexcept {
    int left = limits.picks;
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
    if (limits.score_from_original) {
        return 100 + 10 * std::max(0, picks_left(rules) - limits.picks + kCustomRaceBudget);
    }
    const int score = 100 + 10 * picks_left(rules);
    return score < 0 ? 0 : score;  // the screen shows 0 % for any deeper overspending (verified)
}

// Selected, available or closed (not affordable, penalty limit, excluded) for the three kinds of option.
PickLook CustomRace::stat_look(const RaceRules& rules, std::size_t group, std::size_t option,
                               int bonus) const noexcept {
    if (stat[group] == option + 1) {
        return PickLook::selected;
    }
    if ((group == kFoodGroup && ability[kRockEater]) || bit(limits.stat[group], option)) {
        return PickLook::disabled;
    }
    // Replacing the option taken in the group gives its cost back.
    const int cost = stat_cost(rules, group, option);
    const int refund = stat[group] != 0 ? stat_cost(rules, group, stat[group] - 1U) : 0;
    return cost - refund > picks_left(rules) + bonus || beyond_limit(*this, rules, cost) ? PickLook::disabled
                                                                                         : PickLook::available;
}

PickLook CustomRace::government_look(const RaceRules& rules, std::size_t index, int bonus) const noexcept {
    if (government == index) {
        return PickLook::selected;
    }
    if (bit(limits.government, index)) {
        return PickLook::disabled;
    }
    const int cost = rules.government_cost[index];
    const int refund = rules.government_cost[government % kGovernments];
    return cost - refund > picks_left(rules) + bonus || beyond_limit(*this, rules, cost) ? PickLook::disabled
                                                                                         : PickLook::available;
}

PickLook CustomRace::ability_look(const RaceRules& rules, std::size_t index, int bonus) const noexcept {
    if (ability[index]) {
        return PickLook::selected;
    }
    if (bit(limits.ability, index)) {
        return PickLook::disabled;
    }
    const int cost = rules.ability_cost[index];
    const std::size_t other = opposite(index);
    int refund = other < kAbilityOptions && ability[other] ? rules.ability_cost[other] : 0;
    if (index == kRockEater && stat[kFoodGroup] != 0) {
        refund += stat_cost(rules, kFoodGroup, stat[kFoodGroup] - 1U);
    }
    return cost - refund > picks_left(rules) + bonus || beyond_limit(*this, rules, cost) ? PickLook::disabled
                                                                                         : PickLook::available;
}

// Sum of the points the negative picks give back.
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
    if (after > race.limits.give_back && after > before.penalties(rules)) {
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
    if (bit(limits.stat[group], option)) {
        return Click::refused_closed;
    }
    const CustomRace before = *this;
    stat[group] = stat[group] == option + 1 ? std::uint8_t{0} : static_cast<std::uint8_t>(option + 1);
    return keep_or_undo(*this, before, rules, applied);
}

CustomRace::Click CustomRace::click_government(const RaceRules& rules, std::size_t index,
                                               CustomRace* applied) noexcept {
    if (bit(limits.government, index)) {
        return Click::refused_closed;
    }
    const CustomRace before = *this;
    government = static_cast<std::uint8_t>(index);
    return keep_or_undo(*this, before, rules, applied);
}

// Clicks on the three kinds of option. `applied` receives the refused state, which the screen still shows.
CustomRace::Click CustomRace::click_ability(const RaceRules& rules, std::size_t index, CustomRace* applied) noexcept {
    if (bit(limits.ability, index)) {
        return Click::refused_closed;
    }
    const CustomRace before = *this;
    if (ability[index]) {
        ability[index] = false;
        return Click::done;
    }
    ability[index] = true;
    const Click result = keep_or_undo(*this, before, rules, applied);
    // The original drops the opposite only now, also after a refusal.
    if (const std::size_t other = opposite(index); other < kAbilityOptions) {
        ability[other] = false;
    }
    if (index == kRockEater) {
        stat[kFoodGroup] = 0;
    }
    return result;
}

void CustomRace::clear() noexcept {
    *this = CustomRace{.limits = limits};
    drop_closed();
}

void CustomRace::drop_closed() noexcept {
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        if (stat[g] != 0 && bit(limits.stat[g], stat[g] - 1U)) {
            stat[g] = 0;
        }
    }
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        ability[a] = ability[a] && !bit(limits.ability, a);
    }
    for (std::uint8_t g = 0; g < kGovernments && bit(limits.government, government); ++g) {
        government = g;
    }
}

// The clicks of the screen: nothing closed, no two of a pair, no food with the rock eater, paid, and given back no more
// than the limit or than the picture's race has from the start.
bool race_can_be_made(const RaceRules& rules, const RaceLimits& limits,
                      const std::array<std::int8_t, kPickBytes>& picks,
                      const std::array<std::int8_t, kPickBytes>& start) noexcept {
    CustomRace race = CustomRace::from_picks(picks);
    if (race.to_picks() != picks) {
        return false;  // a value that no option has
    }
    race.limits = limits;
    CustomRace open = race;
    open.drop_closed();
    if (!(open == race) || !race.acceptable(rules) || race.gives_too_much(rules)) {
        return false;
    }
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (const std::size_t other = CustomRace::opposite(a);
            race.ability[a] && other < kAbilityOptions && race.ability[other]) {
            return false;
        }
    }
    if (race.ability[kRockEater] && race.stat[kFoodGroup] != 0) {
        return false;
    }
    return race.penalties(rules) <= std::max(limits.give_back, CustomRace::from_picks(start).penalties(rules));
}

}  // namespace openmoo2::sim
