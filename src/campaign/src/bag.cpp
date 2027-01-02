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
#include <map>
#include <numeric>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>

#include "fleet.hpp"
#include "openmoo2/campaign/research.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/design_editor.hpp"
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

// The stations behind this one, each once; itself only when a way leads back to it.
std::vector<const Station*> stations_behind(const Campaign& campaign, std::string_view station) {
    std::vector<const Station*> out;
    std::set<std::string_view> visited;
    std::vector<std::string_view> open;
    const auto follow = [&](const Station& from) {
        for (const auto& way : ways_of(from)) {
            open.push_back(way.to);
        }
    };
    if (const auto* here = campaign.station(station)) {
        follow(*here);
    }
    while (!open.empty()) {
        const auto id = open.back();
        open.pop_back();
        const auto* next = campaign.station(id);
        if (!next || !visited.insert(id).second) {
            continue;
        }
        out.push_back(next);
        follow(*next);
    }
    return out;
}
bool takes_leaders(const Station& s, Level level) {
    const auto& leaders = s.map.bring.leaders;
    return leaders && (!leaders->choose || leaders->choose->at(level) > 0);
}
bool takes_ships(const Station& s, Level level) {
    return s.map.bring.ships && s.map.bring.ships->choose.at(level) > 0;
}

}  // namespace

namespace {
// The technologies that the map locks at its start, by name or by their cost (limit_research), ascending.
std::vector<int> locked_at_start(const Campaign& campaign, const Map& map, Level level, const sim::TurnRules* rules) {
    const ResearchLimits limits = research_on(campaign, map);
    std::vector<int> out;
    for (int t = 1; t < sim::kResearchApps; ++t) {
        if (sim::start_technology(t)) {
            continue;  // never locked
        }
        const auto cost = rules && limits.max_cost ? technology_cost(rules->research, t) : std::nullopt;
        if (locked_by_name(limits, t) || (cost && *cost > limits.max_cost->at(level))) {
            out.push_back(t);
        }
    }
    return out;
}
// Whether the ship has a part that this map locks.
bool locked_there(const LaterMap& map, const sim::TurnRules* rules, const sim::FleetShip& ship) {
    return rules && sim::fleet_uses(rules->design, ship,
                                    [&map](int app) { return std::ranges::binary_search(map.locked, app); });
}
bool reserved_there(const LaterMap& map, int leader) {
    return std::ranges::find(map.reserved, leader) != map.reserved.end();
}
}  // namespace

bool TakenBehind::takes(const sim::FleetShip& ship) const {
    if (!ships || ship.design.hull > (ship.officer >= 0 ? officer_hull : hull)) {
        return false;
    }
    return maps.empty() || std::ranges::any_of(maps, [&](const LaterMap& m) {
               return m.ships && ship.design.hull <= m.max_hull &&
                      (ship.officer < 0 || (m.leaders && !reserved_there(m, ship.officer))) &&
                      !locked_there(m, rules.get(), ship);
           });
}

bool TakenBehind::takes_design(const sim::FleetShip& design) const {
    auto plan = design;
    plan.drive = plan.armour = 0;  // the map fits its own (install_design)
    return designs && (maps.empty() || std::ranges::any_of(maps, [&](const LaterMap& m) {
                           return m.designs && !locked_there(m, rules.get(), plan);
                       }));
}

bool TakenBehind::takes_leader(int number) const {
    return leaders && (maps.empty() || std::ranges::any_of(maps, [number](const LaterMap& m) {
                           return m.leaders && !reserved_there(m, number);
                       }));
}

bool TakenBehind::takes_officer(const sim::FleetShip& ship) const {
    const bool alone = maps.empty() ? officer_alone : std::ranges::any_of(maps, [&ship](const LaterMap& m) {
        return m.officer_alone && !reserved_there(m, ship.officer);
    });
    return takes_leader(ship.officer) && (!ships || alone || takes(ship));
}

TakenBehind taken_behind(const Campaign& campaign, std::string_view station, Level level,
                         std::shared_ptr<const sim::TurnRules> rules) {
    TakenBehind out{.hull = -1, .officer_hull = -1};
    for (const Station* const s : stations_behind(campaign, station)) {
        LaterMap map{.leaders = takes_leaders(*s, level),
                     .ships = takes_ships(*s, level),
                     .designs = s->map.bring.designs && s->map.tactical_combat,
                     .max_hull = takes_ships(*s, level) ? s->map.bring.ships->max_hull : -1};
        out.leaders = out.leaders || map.leaders;
        out.designs = out.designs || s->map.bring.designs;
        out.money = out.money || s->map.bring.money.has_value();
        out.technologies = out.technologies || s->map.bring.technologies.has_value();
        if (map.ships) {
            out.ships = true;
            out.hull = std::max(out.hull, map.max_hull);
            out.officer_hull = std::max(out.officer_hull, map.leaders ? map.max_hull : -1);
        } else if (map.leaders) {  // see release_officers()
            map.officer_alone = std::ranges::none_of(stations_behind(campaign, s->id),
                                                     [&](const Station* l) { return takes_ships(*l, level); });
            out.officer_alone = out.officer_alone || map.officer_alone;
        }
        if (map.leaders || map.ships || map.designs) {
            map.reserved = s->map.reserved_leaders;
            map.locked = locked_at_start(campaign, s->map, level, rules.get());
        }
        out.maps.push_back(std::move(map));
    }
    out.rules = std::move(rules);
    return out;
}

bool fleet_ahead(const Campaign& campaign, std::string_view station, Level level, bool designs) {
    const auto* here = campaign.station(station);
    if (!here) {
        return false;
    }
    const auto& bring = here->map.bring;
    if (designs ? bring.designs : bring.ships && bring.ships->choose.at(level) > 0) {
        return true;
    }
    const auto behind = taken_behind(campaign, station, level);
    return designs ? behind.designs : behind.ships;
}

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

int LeaderChoice::ship_count() const {
    return static_cast<int>(std::ranges::count_if(rows, [](const Row& row) { return row.ship >= 0 && row.marked; }));
}

std::array<int, 2> LeaderChoice::counts() const {
    std::array<int, 2> out{};
    for (const Row& row : rows) {
        if (row.marked && row.leader.number >= 0) {
            ++out[row.kind];
        }
    }
    return out;
}

std::vector<int> LeaderChoice::marked() const {
    std::vector<int> out;
    for (const Row& row : rows) {
        if (row.marked) {
            if (row.leader.number >= 0) {
                out.push_back(row.leader.number);
            }
            if (row.ship >= 0) {
                out.push_back(-1 - row.ship);  // negative ids are positions in the ship list
            }
        }
    }
    return out;
}

bool LeaderChoice::toggle(std::size_t index) {
    if (index >= rows.size()) {
        return false;
    }
    Row& row = rows[index];
    if (!row.marked) {
        if (!row.available || (row.ship >= 0 && ship_count() >= ship_limit)) {
            return false;
        }
        if (row.leader.number >= 0) {
            const auto used = counts();
            if (used[0] + used[1] >= limit || used[row.kind] >= places[row.kind]) {
                return false;
            }
        }
    }
    row.marked = !row.marked;
    return true;
}

namespace {
using sim::ShipPass;

struct Plan {
    LeaderChoice choice{};
    std::vector<ShipPass> reasons{};
    bool ask = false;
};

Plan plan_for(const sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission, const Bag& bag,
              const Bring& bring, Level level, const std::vector<int>* marked = nullptr) {
    Plan plan;
    auto& out = plan.choice;
    out.limit = !bring.leaders          ? 0
                : bring.leaders->choose ? static_cast<int>(bring.leaders->choose->at(level))
                                        : sim::kLeaderSlotCount;
    const int room = arrival_room(game, mission);
    out.ship_limit = bring.ships ? std::min(room, static_cast<int>(bring.ships->choose.at(level))) : 0;
    out.ships = bag.ships;
    // Offers can give way, leaders in service cannot (campaign_orders.cpp).
    constexpr int kKind = 0x23;
    const auto kind = [&](int id) -> std::size_t { return game.leaders.u8(id, kKind) == 0 ? 0 : 1; };
    out.places.fill(rules.leaders.max_per_kind);
    for (int id = 0; id < game.leaders.count(); ++id) {
        if (game.leaders.i8(id, kLeaderEmployer) == mission.human &&
            game.leaders.u8(id, kLeaderStatus) <= kLastServing) {
            int& left = out.places[kind(id)];
            left = std::max(0, left - 1);
        }
    }
    for (const BagLeader& leader : bag.leaders) {
        if (!bring.leaders || leader.number < 0 || leader.number >= game.leaders.count()) {
            continue;
        }
        const CampaignOrder order{.kind = CampaignOrderKind::bring_leader,
                                  .who = mission.human,
                                  .number = leader.number,
                                  .amount = leader.experience,
                                  .skills = leader.skills};
        const bool free = sim::campaign_order_fault(game, mission, {}, order).empty();
        // Nobody can be marked for a place that is not there.
        const bool place = out.limit > 0 && out.places[kind(leader.number)] > 0;
        out.rows.push_back({leader, kind(leader.number), free && place});
    }
    std::ranges::stable_sort(out.rows, std::ranges::greater{}, [](const auto& row) { return row.leader.experience; });
    // The best ships first, as the most experienced leaders: warships, the larger hull, the better crew.
    std::vector<std::size_t> order(bag.ships.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, std::ranges::greater{}, [&](std::size_t i) {
        const auto& ship = bag.ships[i];
        return std::tuple{ship.kind == 0, ship.design.hull, ship.experience};
    });
    plan.reasons.resize(bag.ships.size());
    for (const std::size_t i : order) {
        const auto& ship = bag.ships[i];
        auto why = ship.kind < 0                                        ? ShipPass::unsupported  // lost, wherever it is
                   : !bring.ships || bring.ships->choose.at(level) == 0 ? ShipPass::absent
                   : ship.design.hull > bring.ships->max_hull           ? ShipPass::size
                                                              : sim::ship_pass(game, rules, mission.human, ship);
        if (why == ShipPass::ready && room == 0) {
            why = ShipPass::space;
        }
        auto row = ship.officer < 0
                       ? out.rows.end()
                       : std::ranges::find_if(
                             out.rows, [&](const auto& r) { return r.leader.number == ship.officer && r.ship < 0; });
        if (row == out.rows.end()) {
            out.rows.push_back({.leader = {.number = -1}, .available = true});
            row = out.rows.end() - 1;
        }
        if (why == ShipPass::ready && ship.officer >= 0 &&
            (row->leader.number < 0 || !row->available || row->kind != 0 || !out.limit || !out.places[0])) {
            why = ShipPass::officer;
        }
        row->ship = static_cast<int>(i);
        row->available = why == ShipPass::ready && out.ship_limit > 0;
        plan.reasons[i] = why;
    }
    std::set<int> selected;
    if (marked) {
        selected.insert(marked->begin(), marked->end());
    }
    bool waiting = false, any = false;
    int ships = 0;
    std::array<int, 2> used{};
    for (auto& row : out.rows) {
        if (marked && !selected.contains(row.ship < 0 ? row.leader.number : -1 - row.ship)) {
            continue;
        }
        if (!row.available || (row.leader.number >= 0 && (!out.limit || out.places[row.kind] == 0))) {
            continue;
        }
        if ((row.ship >= 0 && ships >= out.ship_limit) ||
            (row.leader.number >= 0 && (used[0] + used[1] >= out.limit || used[row.kind] >= out.places[row.kind]))) {
            waiting = true;
            continue;
        }
        row.marked = true;
        any = true;
        ships += row.ship >= 0 ? 1 : 0;
        used[row.kind] += row.leader.number >= 0 ? 1 : 0;
    }
    plan.ask = waiting && any;
    return plan;
}
}  // namespace

std::optional<LeaderChoice> leader_choice(const sim::TurnState& game, const sim::TurnRules& rules,
                                          const sim::Mission& mission, const Bag& bag, const Bring& bring,
                                          Level level) {
    auto plan = plan_for(game, rules, mission, bag, bring, level);
    if (plan.ask) {
        return std::move(plan.choice);
    }
    return std::nullopt;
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
    auto plan = bag.ships.empty() ? Plan{} : plan_for(game, rules, mission, bag, bring, level, marked);
    const auto chosen = plan.choice.marked();
    const auto* selection = bag.ships.empty() ? marked : &chosen;
    if (bring.leaders) {
        std::vector<BagLeader> wanted = bag.leaders;
        std::ranges::stable_sort(wanted, std::ranges::greater{}, &BagLeader::experience);
        const std::int64_t most = bring.leaders->choose ? bring.leaders->choose->at(level) : kNoLimit;
        for (const BagLeader& l : wanted) {
            if (selection && std::ranges::find(*selection, l.number) == selection->end()) {
                continue;
            }
            if (static_cast<std::int64_t>(along.leaders.size()) < most &&
                order(CampaignOrderKind::bring_leader, l.number, l.experience, l.skills)) {
                along.leaders.push_back(l);
            }
        }
        std::ranges::sort(along.leaders, {}, &BagLeader::number);
    }
    along.ship_results = std::move(plan.reasons);
    land_fleet(along, bag, bring, level, plan.choice, game, rules, mission, state);
    if (!along.ships.empty()) {
        step.game_changed = true;
        step.journal.push_back(std::format("bring_fleet ships={} group={}", along.ships.size(), mission.arrival_group));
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

std::array<std::uint32_t, sim::kLeaderWords> serving_leaders(const sim::TurnState& game, int empire) {
    constexpr int kBits = 32;
    std::array<std::uint32_t, sim::kLeaderWords> out{};
    for (int l = 0; l < std::min(game.leaders.count(), sim::kLeaderWords * kBits); ++l) {
        if (game.leaders.u8(l, kLeaderStatus) <= kLastServing && game.leaders.i8(l, kLeaderEmployer) == empire) {
            out.at(static_cast<std::size_t>(l / kBits)) |= std::uint32_t{1} << (l % kBits);
        }
    }
    return out;
}

Bag bag_after(const Bag& bag, const Bag& along, const sim::TurnState& game, int empire, bool ships, bool designs,
              const sim::DesignRules* rules) {
    Bag out = bag;
    if (empire < 0 || empire >= game.num_players) {
        return out;
    }
    out.given_up = 0;  // told on the map that has just ended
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
    pack_fleet(out, along, game, empire, ships, designs, rules);
    OPENMOO2_LOG_INFO("campaign", "in the bag are now {} BC, {} technologies, {} leaders", out.money,
                      out.technologies.size(), out.leaders.size());
    return out;
}

namespace {
constexpr std::size_t kMaxFleet = kMostWaiting;
constexpr std::size_t kMaxBlueprints = kMaxStations * sim::kDesignScratchSlot;

bool read_ship_line(std::string_view line, Bag& bag, bool blueprint, bool arrival) {
    auto& list = blueprint ? bag.designs : bag.ships;
    if (line.size() > 512 || list.size() >= (blueprint ? kMaxBlueprints : arrival ? kShipLimit : kMaxFleet)) {
        return false;
    }
    sim::FleetShip ship;
    // Each with the limit of its own: the same that fleet_numbers() has, so that all that is written can be read
    // (#2850).
    struct Field {
        int& value;
        int low, most;
    };
    for (const Field& field :
         {Field{ship.source, -1, kMostWaiting - 1}, Field{ship.kind, -1, sim::kLastShipKind},
          Field{ship.drive, 0, sim::kDesignDrives - 1}, Field{ship.armour, 0, sim::kDesignArmours - 1},
          Field{ship.level, 0, sim::kMostCrewLevel}, Field{ship.experience, 0, sim::kMostCrewExperience},
          Field{ship.officer, -1, sim::kLeaderSlotCount - 1}}) {
        std::int64_t n = 0;
        if (!read_number(cut(line, ' '), field.low, field.most, n)) {
            return false;
        }
        field.value = static_cast<int>(n);
    }
    if (!blueprint) {
        ship.captured = line.starts_with("captured ");
        if (ship.captured) {
            (void)cut(line, ' ');
        }
        ship.refitting = line.starts_with("refit ");
        if (ship.refitting) {
            (void)cut(line, ' ');
        }
        if (line.starts_with("extra ")) {
            (void)cut(line, ' ');
            std::int64_t bits = 0;
            if (!read_number(cut(line, ' '), 1, (std::int64_t{1} << 39) - 1, bits)) {
                return false;
            }
            ship.extra = static_cast<std::uint64_t>(bits);
        }
    }
    auto design = sim::design_from_text(line);
    if (!design) {
        return false;
    }
    ship.design = std::move(*design);
    if (!sim::fleet_numbers(ship)) {
        return false;
    }
    if (blueprint) {
        if (ship.source < 0 || ship.source >= sim::kDesignScratchSlot || ship.kind > 0 || ship.level ||
            ship.experience || ship.officer != -1 || std::ranges::find(list, ship) != list.end()) {
            return false;
        }
    } else if ((!arrival && ship.source != -1) ||
               (ship.officer >= 0 &&
                (std::ranges::find(list, ship.officer, &sim::FleetShip::officer) != list.end() ||
                 std::ranges::find(bag.leaders, ship.officer, &BagLeader::number) == bag.leaders.end()))) {
        return false;
    }
    list.push_back(std::move(ship));
    return true;
}
}  // namespace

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
    const auto fleet = [&](std::string_view key, const auto& records) {
        std::map<std::string, std::size_t> first;
        for (std::size_t i = 0; i < records.size(); ++i) {
            const auto& s = records[i];
            const auto text = (s.extra ? std::format("extra {} ", s.extra) : "") + sim::design_to_text(s.design);
            if (word == kBagWord && key == "ship" && s.officer == -1 && s.source == -1) {
                const auto type = std::format("{} {} {} {} {} {}", s.kind, s.drive, s.armour, s.captured, s.refitting,
                                              text.substr(0, text.rfind('/')));
                const auto [it, fresh] = first.emplace(type, i);
                if (!fresh) {
                    const auto& name = s.design.name;
                    const auto changed = name == records[it->second].design.name ? "" : " " + sim::name_to_text(name);
                    out.push_back(std::format("bag twin {} {} {}{}", it->second, s.level, s.experience, changed));
                    continue;
                }
            }
            out.push_back(std::format(
                "{} {} {} {} {} {} {} {} {} {}", word, key, s.source, s.kind, s.drive, s.armour, s.level, s.experience,
                s.officer, std::string{s.captured ? "captured " : ""} + (s.refitting ? "refit " : "") + text));
        }
    };
    fleet("ship", bag.ships);
    fleet("design", bag.designs);
    const auto report = [&](std::string_view key, const auto& results) {
        if (!results.empty()) {
            std::string line;
            std::size_t index = 0;
            for (const auto why : results) {
                if (line.empty()) {
                    line = std::format("{} {} {} ", word, key, index);
                }
                line.push_back(static_cast<char>('0' + static_cast<int>(why)));
                ++index;
                if (line.size() == 4000) {
                    out.push_back(std::move(line));
                    line.clear();
                }
            }
            if (!line.empty()) {
                out.push_back(std::move(line));
            }
        }
    };
    report("fleet", bag.ship_results);
    report("plans", bag.design_results);
    list("gone", bag.gone);
    if (bag.given_up > 0) {
        out.push_back(std::format("{} given_up {}", word, bag.given_up));
    }
    if (bag.missing || bag.command_cost) {
        out.push_back(std::format("{} command {} {}", word, bag.missing, bag.command_cost));
    }
    return out;
}

bool read_bag_line(std::string_view line, Bag& bag) {
    const bool arrival = cut(line, ' ') == kAlongWord;
    const std::string_view what = cut(line, ' ');
    if (!arrival && what == "twin") {
        std::int64_t index = 0, level = 0, xp = 0;
        if (bag.ships.empty() || bag.ships.size() >= kMaxFleet || line.size() > 100 ||
            !read_number(cut(line, ' '), 0, static_cast<std::int64_t>(bag.ships.size()) - 1, index) ||
            !read_number(cut(line, ' '), 0, sim::kMostCrewLevel, level) ||
            !read_number(cut(line, ' '), 0, sim::kMostCrewExperience, xp)) {
            return false;
        }
        auto ship = bag.ships[static_cast<std::size_t>(index)];
        if (!line.empty()) {
            const auto name = sim::name_from_text(line);
            if (!name) {
                return false;
            }
            ship.design.name = *name;
        }
        ship.level = static_cast<int>(level);
        ship.experience = static_cast<int>(xp);
        if (ship.officer != -1 || !sim::fleet_numbers(ship)) {
            return false;
        }
        bag.ships.push_back(std::move(ship));
        return true;
    }
    if (what == "ship" || what == "design") {
        return read_ship_line(line, bag, what == "design", arrival);
    }
    if (arrival && (what == "fleet" || what == "plans")) {
        auto& results = what == "fleet" ? bag.ship_results : bag.design_results;
        const std::size_t most = what == "fleet" ? kMaxFleet : kMaxBlueprints;
        std::int64_t start = 0;
        if (!read_number(cut(line, ' '), 0, static_cast<std::int64_t>(most), start) ||
            static_cast<std::size_t>(start) != results.size() || line.empty() || results.size() + line.size() > most ||
            line.find_first_not_of("012345678") != std::string_view::npos) {
            return false;
        }
        for (char c : line) {
            results.push_back(static_cast<ShipPass>(c - '0'));
        }
        return true;
    }
    if (arrival && what == "gone") {
        return read_numbers(line, kShipLimit + 1, bag.gone);
    }
    if (arrival && what == "command") {
        std::int64_t missing = 0, cost = 0;
        if (bag.missing || bag.command_cost || !read_number(cut(line, ' '), 0, kShipLimit, missing) ||
            !read_number(line, 0, 65535, cost) || !(missing || cost)) {
            return false;
        }
        bag.missing = static_cast<int>(missing);
        bag.command_cost = static_cast<int>(cost);
        return true;
    }
    if (!arrival && what == "given_up") {  // of all that a fleet table can hold
        std::int64_t n = 0;
        const bool ok = bag.given_up == 0 && read_number(line, 1, sim::kMostShipSlots, n);
        bag.given_up = static_cast<int>(n);
        return ok;
    }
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

namespace {
bool fleet_fits(const Bag& before, const Bag& along) {
    if (before.ships.size() != along.ship_results.size() ||
        (!along.design_results.empty() && before.designs.size() != along.design_results.size())) {
        return false;
    }
    auto remaining = along.ship_results;
    for (auto ship : along.ships) {
        if (ship.source == -1) {
            if (ship.officer >= 0 || ship.kind < 0) {
                return false;
            }
            continue;
        }
        const auto i = static_cast<std::size_t>(ship.source);
        ship.source = -1;
        if (i >= remaining.size() || remaining[i] != sim::ShipPass::ready || ship != before.ships[i]) {
            return false;
        }
        remaining[i] = sim::ShipPass::left;
    }
    std::size_t next = 0;
    for (std::size_t i = 0; i < along.design_results.size(); ++i) {
        if (along.design_results[i] == sim::ShipPass::ready &&
            (next >= along.designs.size() || along.designs[next++] != before.designs[i])) {
            return false;
        }
    }
    return next == along.designs.size() && std::ranges::find(remaining, sim::ShipPass::ready) == remaining.end();
}
}  // namespace

Expected<Bag, std::string> parse_along(std::span<const std::string> lines, const Bag* before) {
    Bag out;
    for (const std::string& line : lines) {
        if (std::string_view rest = line; cut(rest, ' ') == kAlongWord && !read_bag_line(line, out)) {
            return Unexpected{
                std::format("what came along into the map: \"{}\" is not valid", log::untrusted(line, 80))};
        }
    }
    if (!out.gone.empty() && static_cast<std::size_t>(out.gone.back()) > out.ships.size()) {
        return Unexpected{std::string{"more ships are gone than came along"}};
    }
    if (before && !fleet_fits(*before, out)) {
        return Unexpected{std::string{"the ships or designs that came along do not match the bag"}};
    }
    return out;
}

}  // namespace openmoo2::campaign
