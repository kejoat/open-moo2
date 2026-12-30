// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What comes along from one map into the next (bag.hpp).
#include "openmoo2/campaign/bag.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <functional>
#include <limits>
#include <system_error>
#include <tuple>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::campaign {
namespace {

using sim::CampaignOrder;
using sim::CampaignOrderKind;

// Offsets in the records (docs/re/formats/save.md).
constexpr int kTreasury = 0x32, kTechState = 0x117, kKnown = 3;
constexpr int kLeaderExperience = 0x24, kLeaderStatus = 0x39, kLeaderEmployer = 0x3A;
constexpr int kLastServing = 3, kDead = 0xFE;  // states of a leader

constexpr int kHighestExperience = 30'000;  // the original's limit
constexpr std::int64_t kNoLimit = std::numeric_limits<std::int64_t>::max();

bool knows(const sim::TurnState& game, int empire, int technology) {
    return game.players.u8(empire, kTechState + technology) == kKnown;
}

// A whole number and nothing behind it.
bool read_number(std::string_view text, std::int64_t low, std::int64_t high, std::int64_t& out) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc{} && end == text.data() + text.size() && out >= low && out <= high;
}

// What stands before the sign; the rest stays in `text`.
std::string_view cut(std::string_view& text, char sign) {
    const std::size_t end = std::min(text.find(sign), text.size());
    const std::string_view out = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    return out;
}

// "3,17,40": ascending, so each stands there once.
bool read_technologies(std::string_view text, std::vector<int>& out) {
    if (!out.empty() || text.empty() || text.back() == ',') {
        return false;
    }
    while (!text.empty()) {
        std::int64_t number = 0;
        const std::int64_t low = out.empty() ? 1 : std::int64_t{out.back()} + 1;
        if (!read_number(cut(text, ','), low, sim::kResearchApps - 1, number)) {
            return false;
        }
        out.push_back(static_cast<int>(number));
    }
    return true;
}

}  // namespace

bool fills_bag(const Campaign& campaign) noexcept {
    return std::ranges::any_of(campaign.stations, [](const Station& s) { return !s.map.bring.nothing(); });
}

std::optional<std::int64_t> technology_cost(const sim::ResearchRules& rules, int technology) {
    const int field =
        technology >= 0 && technology < sim::kResearchApps ? rules.app_field[static_cast<std::size_t>(technology)] : -1;
    // The field no branch leads to has a number in the table, but nobody can pay it.
    if (field < 0 || field >= sim::kResearchFields || field == sim::kUnreachableField) {
        return std::nullopt;
    }
    return rules.field_cost[static_cast<std::size_t>(field)];
}

Bag bring_along(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                sim::MissionState& state, const Bag& bag, const Bring& bring, Level level, sim::MissionStep& step) {
    Bag along;
    const int who = mission.human;
    const auto order = [&](CampaignOrderKind kind, int number, std::int64_t amount) {
        const CampaignOrder given{.kind = kind, .who = who, .number = number, .amount = amount};
        const std::string why = sim::carry_out_order(game, mission, state, given, step, &rules);
        if (!why.empty()) {
            OPENMOO2_LOG_WARN("campaign", "does not come along: {}: {}", sim::campaign_order_text(given), why);
        }
        return why.empty();
    };
    if (bring.money) {
        const std::int64_t share = bag.money * bring.money->percent / 100;
        const std::int64_t amount =
            std::max(std::min(share, bring.money->max.at(level)), bring.money->at_least.at(level));
        if (amount > 0 && order(CampaignOrderKind::give_money, -1, amount)) {
            along.money = amount;
        }
    }
    if (bring.technologies) {
        // In the order in which they would be researched, so that a field of which nothing is left opens the next one.
        std::vector<std::tuple<std::int64_t, int>> wanted;
        const std::int64_t limit = bring.technologies->max_cost ? bring.technologies->max_cost->at(level) : kNoLimit;
        for (const int t : bag.technologies) {
            // What has no cost is above every limit. The endless levels at the end of a branch are no technologies.
            const std::int64_t cost = technology_cost(rules.research, t).value_or(kNoLimit);
            const bool level_only = rules.research.app_field[static_cast<std::size_t>(t)] >= sim::kFirstRepeatField;
            if (cost <= limit && !level_only) {
                wanted.emplace_back(cost, t);
            }
        }
        std::ranges::sort(wanted);
        for (const auto& [cost, t] : wanted) {
            if (!knows(game, who, t) && order(CampaignOrderKind::give_technology, t, 0)) {
                along.technologies.push_back(t);
            }
        }
        std::ranges::sort(along.technologies);
    }
    if (bring.leaders) {
        std::vector<BagLeader> wanted = bag.leaders;
        std::ranges::stable_sort(wanted, std::ranges::greater{}, &BagLeader::experience);
        const std::int64_t most = bring.leaders->choose ? bring.leaders->choose->at(level) : kNoLimit;
        for (const BagLeader& l : wanted) {
            if (static_cast<std::int64_t>(along.leaders.size()) < most &&
                order(CampaignOrderKind::bring_leader, l.number, l.experience)) {
                along.leaders.push_back(l);
            }
        }
        std::ranges::sort(along.leaders, {}, &BagLeader::number);
    }
    OPENMOO2_LOG_INFO("campaign", "along come {} BC, {} technologies, {} leaders; in the bag were {}, {} and {}",
                      along.money, along.technologies.size(), along.leaders.size(), bag.money, bag.technologies.size(),
                      bag.leaders.size());
    return along;
}

Bag bag_after(const Bag& bag, const Bag& along, const sim::TurnState& game, int empire) {
    Bag out = bag;
    if (empire < 0 || empire >= game.num_players) {
        return out;
    }
    const std::int64_t treasury = static_cast<std::int32_t>(game.players.u32(empire, kTreasury));
    out.money = std::clamp<std::int64_t>(
        std::max<std::int64_t>(bag.money - along.money, 0) + std::max<std::int64_t>(treasury, 0), 0,
        sim::kMissionMoneyMax);
    for (int t = 1; t < sim::kResearchApps; ++t) {
        if (knows(game, empire, t)) {
            out.technologies.push_back(t);
        }
    }
    std::ranges::sort(out.technologies);
    out.technologies.erase(std::ranges::unique(out.technologies).begin(), out.technologies.end());
    const auto drop = [&out](int number) {
        std::erase_if(out.leaders, [number](const BagLeader& l) { return l.number == number; });
    };
    for (const BagLeader& l : along.leaders) {
        drop(l.number);
    }
    for (int l = 0; l < game.leaders.count(); ++l) {
        const int status = game.leaders.u8(l, kLeaderStatus);
        const bool serves = status <= kLastServing && game.leaders.i8(l, kLeaderEmployer) == empire;
        if (serves || status == kDead) {
            drop(l);
        }
        if (serves) {
            const int experience = std::clamp<int>(game.leaders.i16(l, kLeaderExperience), 0, kHighestExperience);
            out.leaders.push_back({.number = l, .experience = experience});
        }
    }
    std::ranges::sort(out.leaders, {}, &BagLeader::number);
    OPENMOO2_LOG_INFO("campaign", "in the bag are now {} BC, {} technologies, {} leaders", out.money,
                      out.technologies.size(), out.leaders.size());
    return out;
}

std::vector<std::string> bag_lines(std::string_view word, const Bag& bag) {
    std::vector<std::string> out;
    if (bag.money != 0) {
        out.push_back(std::format("{} money {}", word, bag.money));
    }
    if (!bag.technologies.empty()) {
        std::string line = std::format("{} technologies ", word);
        for (const int t : bag.technologies) {
            line += std::format("{}{}", line.ends_with(' ') ? "" : ",", t);
        }
        out.push_back(std::move(line));
    }
    for (const BagLeader& l : bag.leaders) {
        out.push_back(std::format("{} leader {} {}", word, l.number, l.experience));
    }
    return out;
}

bool read_bag_line(std::string_view line, Bag& bag) {
    (void)cut(line, ' ');  // whose line it is
    const std::string_view what = cut(line, ' ');
    if (what == "money") {
        return bag.money == 0 && read_number(line, 1, sim::kMissionMoneyMax, bag.money);
    }
    if (what == "technologies") {
        return read_technologies(line, bag.technologies);
    }
    if (what != "leader") {
        return false;
    }
    const std::int64_t low = bag.leaders.empty() ? 0 : std::int64_t{bag.leaders.back().number} + 1;
    std::int64_t number = 0, experience = 0;
    if (!read_number(cut(line, ' '), low, sim::kLeaderSlotCount - 1, number) ||
        !read_number(line, 0, kHighestExperience, experience)) {
        return false;
    }
    bag.leaders.push_back({.number = static_cast<int>(number), .experience = static_cast<int>(experience)});
    return true;
}

Expected<Bag, std::string> parse_along(std::span<const std::string> lines) {
    Bag out;
    for (const std::string& line : lines) {
        if (std::string_view rest = line; cut(rest, ' ') == kAlongWord && !read_bag_line(line, out)) {
            return Unexpected{
                std::format("what came along into the map: \"{}\" is not valid", log::untrusted(line, 80))};
        }
    }
    return out;
}

}  // namespace openmoo2::campaign
