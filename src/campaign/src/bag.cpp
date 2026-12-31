// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What comes along from one map into the next (bag.hpp).
#include "openmoo2/campaign/bag.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <functional>
#include <limits>
#include <system_error>
#include <tuple>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/research.hpp"

namespace openmoo2::campaign {
namespace {

using sim::CampaignOrder;
using sim::CampaignOrderKind;

// Offsets in the records (docs/re/formats/save.md).
constexpr int kTreasury = 0x32, kFieldState = 0xC4, kTechState = 0x117, kFieldLevels = 0x1D1, kKnown = 3, kFinished = 3,
              kOpen = 2;
constexpr int kLeaderExperience = 0x24, kLeaderGeneral = 0x26, kLeaderSpecial = 0x2A, kLeaderStatus = 0x39,
              kLeaderEmployer = 0x3A;
constexpr int kRandom = 0x8B4, kGetsAll = 0x8B5, kOnOffer = 1;
constexpr int kLastServing = 3, kDead = 0xFE;  // states of a leader

constexpr int kHighestExperience = 30'000;  // the original's limit
constexpr int kMostLevels = 255;            // one byte
constexpr std::int64_t kHighestSkills = std::numeric_limits<std::uint32_t>::max();
constexpr std::int64_t kNoLimit = std::numeric_limits<std::int64_t>::max();

bool draws_skills(int leader) {
    return std::ranges::find(sim::kLeadersWithDrawnSkills, leader) != sim::kLeadersWithDrawnSkills.end();
}

bool knows(const sim::TurnState& game, int empire, int technology) {
    return game.players.u8(empire, kTechState + technology) == kKnown;
}

std::vector<int> known_technologies(const sim::TurnState& game, int empire) {
    std::vector<int> out;
    for (int t = 1; t < sim::kResearchApps; ++t) {
        if (knows(game, empire, t)) {
            out.push_back(t);
        }
    }
    return out;
}

// Puts more numbers into an ascending list, each once.
void join(std::vector<int>& list, const std::vector<int>& more) {
    list.insert(list.end(), more.begin(), more.end());
    std::ranges::sort(list);
    list.erase(std::ranges::unique(list).begin(), list.end());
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

// "3,17,40": ascending, so each stands there once; below `end`.
bool read_numbers(std::string_view text, int end, std::vector<int>& out) {
    if (!out.empty() || text.empty() || text.back() == ',') {
        return false;
    }
    while (!text.empty()) {
        std::int64_t number = 0;
        const std::int64_t low = out.empty() ? 1 : std::int64_t{out.back()} + 1;
        if (!read_number(cut(text, ','), low, end - 1, number)) {
            return false;
        }
        out.push_back(static_cast<int>(number));
    }
    return true;
}

// The finished fields, branch by branch. On the map before a lock may have held one shut while research went on behind
// it (#2502): it is open here, and those behind it that come along are finished all the same.
// `finish(field, levels, behind)` gives the order and says whether it was carried out.
template <class Finish>
void bring_fields(const sim::TurnState& game, int who, const sim::ResearchRules& rules, const Bag& bag,
                  std::int64_t limit, bool progress, const Finish& finish) {
    const auto state = [&](int field) { return game.players.u8(who, kFieldState + field); };
    for (const int start : rules.column_chain_start) {
        int field = start;
        bool behind = false;  // an earlier field of the branch stays open
        bool some = false;    // of the branch has come: only then the levels at its end can come past an open field
        for (int steps = 0; steps < sim::kResearchFields && field > 0 && field < sim::kResearchFields; ++steps) {
            if (field >= sim::kFirstRepeatField) {
                const auto had = std::ranges::find(bag.levels, field, &BagLevels::field);
                const int technology = rules.field_apps[static_cast<std::size_t>(field)][0];
                const bool can =
                    state(field) == kOpen || (behind && some && !sim::technology_locked(game.players, who, technology));
                int count = progress && had != bag.levels.end() && can ? had->count : 0;
                while (count > 0 && rules.cost_of(field, count - 1) > limit) {
                    --count;
                }
                if (count > game.players.u8(who, kFieldLevels + field)) {
                    (void)finish(field, count, behind);
                }
                break;
            }
            // A field that only locks hold shut is passed over (#2502); of one with locks something must come along.
            const bool noted = sim::research_noted(game.players, who);
            if (noted && !behind && state(field) < kOpen) {
                field = rules.field_next[static_cast<std::size_t>(field)];
                continue;
            }
            const bool something =
                !noted || std::ranges::any_of(rules.field_apps[static_cast<std::size_t>(field)], [&](int t) {
                    return std::ranges::binary_search(bag.technologies, t) &&
                           !sim::technology_locked(game.players, who, t);
                });
            // Those that give everything are finished as soon as their technologies come, whatever the author says.
            // Whoever gets all of a field has it finished only when all of it comes: this map may have a technology the
            // one before left out of the game, and with the field finished nobody could research it any more.
            const bool gets_all =
                rules.repeat_each_tech || game.players.u8(who, kGetsAll) != 0 || sim::field_gives_all(field);
            const bool draws = rules.repeat_each_tech && game.players.u8(who, kRandom) != 0 &&
                               game.players.u8(who, kGetsAll) == 0 && !sim::field_gives_all(field);
            const bool whole =
                !gets_all || std::ranges::all_of(rules.field_apps[static_cast<std::size_t>(field)], [&](int t) {
                    if (t <= 0 || std::ranges::binary_search(bag.technologies, t)) {
                        return true;
                    }
                    const int status = game.players.u8(who, kTechState + t);
                    return status != kOnOffer &&
                           !(draws && status == 0 && sim::can_reveal(game.players, game.options, rules, who, field, t));
                });
            const bool wanted = something && whole && std::ranges::binary_search(bag.fields, field) &&
                                rules.cost_of(field) <= limit && (progress || sim::field_gives_all(field));
            if (state(field) != kFinished && (!wanted || !finish(field, 0, behind))) {
                if (!progress || rules.cost_of(field) > limit) {  // too dear here: research goes on at this one
                    break;
                }
                behind = true;
            }
            some = some || (state(field) == kFinished && std::ranges::binary_search(bag.fields, field));
            field = rules.field_next[static_cast<std::size_t>(field)];
        }
    }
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

std::array<int, 2> LeaderChoice::counts() const {
    std::array<int, 2> out{};
    for (const Row& row : rows) {
        if (row.marked) {
            ++out[row.kind];
        }
    }
    return out;
}

std::vector<int> LeaderChoice::marked() const {
    std::vector<int> out;
    for (const Row& row : rows) {
        if (row.marked) {
            out.push_back(row.leader.number);
        }
    }
    return out;
}

bool LeaderChoice::toggle(std::size_t index) {
    if (index >= rows.size()) {
        return false;
    }
    Row& row = rows[index];
    const auto used = counts();
    if (!row.marked && (!row.available || used[0] + used[1] >= limit || used[row.kind] >= places[row.kind])) {
        return false;
    }
    row.marked = !row.marked;
    return true;
}

std::optional<LeaderChoice> leader_choice(const sim::TurnState& game, const sim::TurnRules& rules,
                                          const sim::Mission& mission, const Bag& bag, const Bring& bring, Level level) {
    if (!bring.leaders || !bring.leaders->choose || bag.leaders.empty()) {
        return std::nullopt;
    }
    LeaderChoice out;
    out.limit = static_cast<int>(bring.leaders->choose->at(level));
    if (out.limit <= 0) {
        return std::nullopt;
    }
    // Offers can give way, leaders in service cannot (campaign_orders.cpp).
    constexpr int kKind = 0x23;
    const auto kind = [&](int id) -> std::size_t { return game.leaders.u8(id, kKind) == 0 ? 0 : 1; };
    out.places.fill(rules.leaders.max_per_kind);
    for (int id = 0; id < game.leaders.count(); ++id) {
        if (game.leaders.i8(id, kLeaderEmployer) == mission.human && game.leaders.u8(id, kLeaderStatus) <= kLastServing) {
            int& left = out.places[kind(id)];
            left = std::max(0, left - 1);
        }
    }
    for (const BagLeader& leader : bag.leaders) {
        const CampaignOrder order{.kind = CampaignOrderKind::bring_leader, .who = mission.human,
                                  .number = leader.number, .amount = leader.experience, .skills = leader.skills};
        const bool free = sim::campaign_order_fault(game, mission, {}, order).empty();
        out.rows.push_back({leader, kind(leader.number), free});
    }
    std::ranges::stable_sort(out.rows, std::ranges::greater{}, [](const auto& row) { return row.leader.experience; });
    bool waiting = false, any = false;
    for (std::size_t i = 0; i < out.rows.size(); ++i) {
        const auto& row = out.rows[i];
        if (!row.available || out.places[row.kind] == 0) {
            continue;
        }
        if (out.toggle(i)) {
            any = true;
        } else {
            waiting = true;
        }
    }
    if (!waiting || !any) {
        return std::nullopt;
    }
    return out;
}

Bag bring_along(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                sim::MissionState& state, const Bag& bag, const Bring& bring, Level level, sim::MissionStep& step,
                const std::vector<int>* marked) {
    Bag along;
    const int who = mission.human;
    const auto order = [&](CampaignOrderKind kind, int number, std::int64_t amount,
                           std::array<std::uint32_t, 2> skills = {}, bool behind = false) {
        const CampaignOrder given{
            .kind = kind, .who = who, .number = number, .amount = amount, .skills = skills, .hold = behind};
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
        const auto treasury = [&] { return static_cast<std::int32_t>(game.players.u32(who, kTreasury)); };
        const std::int64_t start = treasury();
        if (amount > 0 && order(CampaignOrderKind::give_money, -1, amount)) {
            along.money = treasury() - start;
        }
    }
    const std::vector<int> before = known_technologies(game, who);
    if (bring.technologies) {
        std::vector<std::tuple<std::int64_t, int>> wanted;
        const std::int64_t limit = bring.technologies->max_cost ? bring.technologies->max_cost->at(level) : kNoLimit;
        for (const int t : bag.technologies) {
            // What has no cost is above every limit. The endless levels at the end of a branch are no technologies.
            const std::int64_t cost = technology_cost(rules.research, t).value_or(kNoLimit);
            const bool level_only = rules.research.app_field[static_cast<std::size_t>(t)] >= sim::kFirstRepeatField;
            // What the settings of this map leave out of the game waits in the bag, as what is locked.
            if (cost <= limit && !level_only && !sim::technology_locked(game.players, who, t) &&
                !sim::left_out_of_game(game.options, rules.research, t)) {
                wanted.emplace_back(cost, t);
            }
        }
        // The fields first, so that a technology of a field that is still open finds it open.
        const bool progress = bring.technologies->progress;
        bring_fields(game, who, rules.research, bag, limit, progress, [&](int field, int levels, bool behind) {
            const bool done = order(CampaignOrderKind::bring_field, field, levels, {}, behind);
            if (done && progress && levels > 0) {
                along.levels.push_back({.field = field, .count = levels});
            } else if (done && progress) {
                along.fields.push_back(field);
            }
            return done;
        });
        std::ranges::sort(along.fields);
        std::ranges::sort(along.levels, {}, &BagLevels::field);
        // In the order in which they would be researched: a field of which nothing is left opens the next one.
        std::ranges::sort(wanted);
        for (const auto& [cost, t] : wanted) {
            if (!knows(game, who, t)) {
                (void)order(CampaignOrderKind::give_technology, t, 0);
            }
        }
    }
    if (bring.leaders) {
        std::vector<BagLeader> wanted = bag.leaders;
        std::ranges::stable_sort(wanted, std::ranges::greater{}, &BagLeader::experience);
        const std::int64_t most = bring.leaders->choose ? bring.leaders->choose->at(level) : kNoLimit;
        for (const BagLeader& l : wanted) {
            if (marked && std::ranges::find(*marked, l.number) == marked->end()) {
                continue;
            }
            if (static_cast<std::int64_t>(along.leaders.size()) < most &&
                order(CampaignOrderKind::bring_leader, l.number, l.experience, l.skills)) {
                along.leaders.push_back(l);
            }
        }
        std::ranges::sort(along.leaders, {}, &BagLeader::number);
    }
    // Include gifts from leaders and technologies learned with another one.
    for (const int t : known_technologies(game, who)) {
        if (!std::ranges::binary_search(before, t)) {
            along.technologies.push_back(t);
        }
    }
    OPENMOO2_LOG_INFO("campaign",
                      "along come {} BC, {} technologies, {} fields, {} leaders; in the bag were {}, {}, {} and {}",
                      along.money, along.technologies.size(), along.fields.size(), along.leaders.size(), bag.money,
                      bag.technologies.size(), bag.fields.size(), bag.leaders.size());
    return along;
}

void drop_lost(const sim::TurnState& game, int empire, Bag& along) {
    if (empire < 0 || empire >= game.num_players) {
        return;
    }
    const std::size_t lost =
        std::erase_if(along.technologies, [&](int technology) { return !knows(game, empire, technology); });
    std::erase_if(along.fields, [&](int field) { return game.players.u8(empire, kFieldState + field) != kFinished; });
    if (lost > 0) {
        OPENMOO2_LOG_INFO("campaign", "{} technologies that came along are taken away again by the map", lost);
    }
}

void watch_leaders(sim::TurnState& game, int empire, const Bag& bag, const Bag& along) {
    if (game.players.mark(sim::kGuardianAlong) != sim::kGuardianGift &&
        std::ranges::find(along.leaders, sim::kGuardianOfficer, &BagLeader::number) != along.leaders.end()) {
        game.players.set_mark(sim::kGuardianAlong, 1);
    }
    const auto waits = [&along](const BagLeader& l) {
        return std::ranges::find(along.leaders, l.number, &BagLeader::number) == along.leaders.end();
    };
    if (empire >= 0 && empire < game.num_players && std::ranges::any_of(bag.leaders, waits)) {
        sim::watch_service(game.players, empire);
        // An older save can still tell us who is serving now.
        for (const BagLeader& l : bag.leaders) {
            if (waits(l) && game.leaders.u8(l.number, kLeaderStatus) <= kLastServing &&
                game.leaders.i8(l.number, kLeaderEmployer) == empire) {
                sim::note_hired(game.players, empire, l.number);
            }
        }
    }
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
    join(out.technologies, known_technologies(game, empire));
    std::vector<int> finished;
    for (int field = 1; field < sim::kUnreachableField; ++field) {
        if (game.players.u8(empire, kFieldState + field) == kFinished) {
            finished.push_back(field);
        }
    }
    join(out.fields, finished);
    out.levels.clear();
    for (int field = sim::kFirstRepeatField; field < sim::kResearchFields; ++field) {
        const auto had = std::ranges::find(bag.levels, field, &BagLevels::field);
        const int now = game.players.u8(empire, kFieldLevels + field);
        if (const int most = std::max(now, had == bag.levels.end() ? 0 : had->count); most > 0) {
            out.levels.push_back({.field = field, .count = most});
        }
    }
    const auto drop = [&out](int number) {
        std::erase_if(out.leaders, [number](const BagLeader& l) { return l.number == number; });
    };
    for (const BagLeader& l : along.leaders) {
        drop(l.number);
    }
    for (int l = 0; l < game.leaders.count(); ++l) {
        const int status = game.leaders.u8(l, kLeaderStatus);
        const bool serves = status <= kLastServing && game.leaders.i8(l, kLeaderEmployer) == empire;
        if (sim::was_let_go(game.players, l)) {  // also one who had stayed behind and was hired anew
            drop(l);
        }
        const auto stayed = std::ranges::find(out.leaders, l, &BagLeader::number);
        const int before = stayed == out.leaders.end() ? 0 : stayed->experience;
        if (serves || (status == kDead && sim::was_hired(game.players, l))) {
            drop(l);
        }
        if (serves) {
            BagLeader now{.number = l,
                          .experience = std::clamp<int>(game.leaders.i16(l, kLeaderExperience), before,
                                                        std::max(before, kHighestExperience))};
            if (draws_skills(l)) {
                now.skills = {game.leaders.u32(l, kLeaderGeneral), game.leaders.u32(l, kLeaderSpecial)};
            }
            out.leaders.push_back(now);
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
    const auto list = [&](std::string_view what, const std::vector<int>& numbers) {
        std::string line = std::format("{} {} ", word, what);
        for (const int n : numbers) {
            line += std::format("{}{}", line.ends_with(' ') ? "" : ",", n);
        }
        if (!numbers.empty()) {
            out.push_back(std::move(line));
        }
    };
    list("technologies", bag.technologies);
    list("fields", bag.fields);
    for (const BagLevels& l : bag.levels) {
        out.push_back(std::format("{} levels {} {}", word, l.field, l.count));
    }
    for (const BagLeader& l : bag.leaders) {
        out.push_back(std::format("{} leader {} {}", word, l.number, l.experience));
        if (l.skills != std::array<std::uint32_t, 2>{}) {
            out.back() += std::format(" {} {}", l.skills[0], l.skills[1]);
        }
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
        return read_numbers(line, sim::kResearchApps, bag.technologies);
    }
    if (what == "fields") {
        return read_numbers(line, sim::kUnreachableField, bag.fields);
    }
    if (what == "levels") {
        const std::int64_t low =
            bag.levels.empty() ? sim::kFirstRepeatField : std::int64_t{bag.levels.back().field} + 1;
        std::int64_t field = 0, count = 0;
        if (!read_number(cut(line, ' '), low, sim::kResearchFields - 1, field) ||
            !read_number(line, 1, kMostLevels, count)) {
            return false;
        }
        bag.levels.push_back({.field = static_cast<int>(field), .count = static_cast<int>(count)});
        return true;
    }
    if (what != "leader") {
        return false;
    }
    const std::int64_t low = bag.leaders.empty() ? 0 : std::int64_t{bag.leaders.back().number} + 1;
    std::int64_t number = 0, experience = 0;
    std::array<std::int64_t, 2> skills{};
    if (!read_number(cut(line, ' '), low, sim::kLeaderSlotCount - 1, number)) {
        return false;
    }
    // The skills only of the two who have others in every new game, and then not none at all.
    const bool with_skills = draws_skills(static_cast<int>(number)) && line.find(' ') != std::string_view::npos;
    if (!read_number(with_skills ? cut(line, ' ') : line, 0, kHighestExperience, experience) ||
        (with_skills && (!read_number(cut(line, ' '), 0, kHighestSkills, skills[0]) ||
                         !read_number(line, 0, kHighestSkills, skills[1]) || skills[0] + skills[1] == 0))) {
        return false;
    }
    bag.leaders.push_back({.number = static_cast<int>(number),
                           .experience = static_cast<int>(experience),
                           .skills = {static_cast<std::uint32_t>(skills[0]), static_cast<std::uint32_t>(skills[1])}});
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
