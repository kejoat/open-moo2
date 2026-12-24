// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentence that lists a race's picks.
#include "openmoo2/sim/race_description.hpp"

#include <cstdlib>
#include <format>

#include "openmoo2/core/log.hpp"
namespace openmoo2::sim {

// "+2" or "-0.5": the amount of a pick, tenths where the group counts in tenths.
std::string format_pick_amount(std::int32_t amount, bool tenths) {
    const char* sign = amount < 0 ? "-" : "+";
    if (!tenths) {
        return std::format("{}{}", sign, std::abs(amount));
    }
    const std::int32_t a = std::abs(amount);
    return a % 10 == 0 ? std::format("{}{}", sign, a / 10) : std::format("{}{}.{}", sign, a / 10, a % 10);
}

// Bonuses by group, then the single picks, then the government.
std::string describe_race(const std::array<std::int8_t, kPickBytes>& picks, const RaceRules& rules,
                          const RaceTexts& texts, Halves halves) {
    constexpr std::size_t kFood = 1, kMoney = 4;
    constexpr std::int32_t kHalf = 5;  // tenths
    // The amount of one group; only food and money come in halves.
    const auto amount_text = [&](std::size_t group, std::int32_t amount) -> std::string {
        if (halves == Halves::decimal || (group != kFood && group != kMoney) || std::abs(amount) != kHalf) {
            return format_pick_amount(amount, rules.stat_amount[group][0] != 0);
        }
        if (amount > 0) {
            return "+1/2";
        }
        return halves == Halves::fixed ? "-1/2" : group == kFood ? "0" : "1";
    };
    const auto label = [&](std::size_t k) { return k < texts.labels.size() ? texts.labels[k] : std::string{}; };
    std::vector<std::string> items;
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        const int v = picks[1 + g];
        if (v >= 1 && v <= 3) {
            const auto& amount = rules.stat_amount[g];
            items.push_back(label(1 + g) + amount_text(g, amount[static_cast<std::size_t>(v)]));
        }
    }
    for (std::size_t k = 10; k < kPickBytes; ++k) {
        if (picks[k] == 0 || (picks[k] < 0 && halves == Halves::original)) {
            continue;
        }
        items.push_back(label(k == 15 && picks[k] < 0 ? 31 : k));
    }
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += i == 0 ? "" : ", ";
        out += items[i];
    }
    const std::size_t government = static_cast<std::size_t>(picks[0] / 2) % kGovernments;
    if (!items.empty()) {
        out += texts.and_text;
    }
    OPENMOO2_LOG_TRACE("sim", "race description: {} picks listed", items.size());
    return out + texts.governments[government];
}

}  // namespace openmoo2::sim
