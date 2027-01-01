// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The run through a campaign and its lines in a save (run.hpp).
#include "openmoo2/campaign/run.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>

#include "checks.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/package/names.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::campaign {
namespace {

constexpr std::array<std::string_view, 4> kMedals{"none", "bronze", "silver", "gold"};
constexpr std::array<std::string_view, 3> kGoalStates{"open", "reached", "failed"};
constexpr std::array<std::string_view, 3> kPlayOn{"none", "offered", "chosen"};
constexpr std::int64_t kHighest = 1'000'000'000'000;
constexpr std::size_t kMostLines = 2000 + kMostWaiting + kShipLimit + 5 * kMaxStations;  // ships, arrivals, designs
// A map also has a line for every ship of its groups (mark_lines) and for every row of its counts.
constexpr std::size_t kMostMapLines = kMostLines + sim::kMostShipSlots + sim::kMostMapCounts + sim::kSpareMapCounts;
// The counts of a map in a line of the save, in the order of sim::MapCountKind.
constexpr std::array<std::string_view, sim::kMapCountKinds> kCounts{
    "battle_won", "battle_drawn", "ship_lost", "colony_lost", "theft", "spy_lost", "spy_caught", "hungry_turn"};

// The words of a line when it has exactly `count` of them, else nothing. No word is empty: the program writes none.
std::vector<std::string_view> words_of(std::string_view line, std::size_t count) {
    std::vector<std::string_view> out;
    while (!line.empty() && out.size() <= count) {
        const std::size_t space = std::min(line.find(' '), line.size());
        if (space == 0) {
            return {};
        }
        out.push_back(line.substr(0, space));
        line.remove_prefix(std::min(space + 1, line.size()));
    }
    return out.size() == count ? out : std::vector<std::string_view>{};
}

bool to_number(std::string_view s, std::int64_t& out) {
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), out);
    return !s.empty() && error == std::errc{} && end == s.data() + s.size() && out >= -kHighest && out <= kHighest;
}

template <std::size_t N>
std::optional<std::size_t> place_in(const std::array<std::string_view, N>& names, std::string_view name) {
    const auto found = std::ranges::find(names, name);
    return found == names.end() ? std::nullopt : std::optional{static_cast<std::size_t>(found - names.begin())};
}

// The first word of a line, which says what it is.
std::string_view key_of(std::string_view line) {
    return line.substr(0, std::min(line.find(' '), line.size()));
}

Unexpected<std::string> bad(std::string_view section, std::size_t line, std::string_view text) {
    return Unexpected{std::format("{} line {}: \"{}\" is not valid", section, line + 1, log::untrusted(text, 80))};
}

// A row of the counts of a map; the table itself refuses one that is out of its order or its limits.
bool read_count(std::string_view line, sim::MapCounts& counts) {
    const auto w = words_of(line, 6);
    const auto kind = w.empty() ? std::nullopt : place_in(kCounts, w[1]);
    std::array<std::int64_t, 3> values{};  // who, whom, detail
    sim::MapCount row;
    if (!kind || !to_number(w[5], row.n)) {
        return false;
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (!to_number(w[i + 2], values[i]) || values[i] < -1 || values[i] > std::numeric_limits<int>::max()) {
            return false;
        }
    }
    row.kind = static_cast<sim::MapCountKind>(*kind);
    row.who = static_cast<int>(values[0]);
    row.whom = static_cast<int>(values[1]);
    row.detail = static_cast<int>(values[2]);
    return counts.take(row);
}

// The result of a map in the line of a run.
bool read_result(std::string_view line, MapResult& r) {
    const auto w = words_of(line, 8);
    if (w.empty() || !to_number(w[3], r.turns) || !to_number(w[4], r.attempts) || !to_number(w[5], r.points)) {
        return false;
    }
    const auto medal = place_in(kMedals, w[6]);
    const auto level = parse_level(w[7]);
    if (!medal || !level) {
        return false;
    }
    r.station = w[1];
    r.result = w[2];
    r.medal = static_cast<Medal>(*medal);
    r.level = *level;
    return true;
}

}  // namespace

std::string_view to_string(Medal medal) noexcept {
    return kMedals[static_cast<std::size_t>(medal) % kMedals.size()];
}

Run start_run(const Package& package, Level level, std::uint32_t seed) {
    Run run{.campaign = package.campaign.id,
            .version = package.campaign.version,
            .sha256 = package.sha256,
            .seed = seed,
            .level = level,
            .station = package.campaign.start,
            .file_sha256 = package.files.file_sha256};
    for (const Variable& v : package.campaign.variables) {
        run.variables.push_back(v.start);
    }
    return run;
}

Run start_run(const Package& package, Level level, std::uint32_t seed, Choices choices) {
    const Campaign& c = package.campaign;
    level = level_of(choices, level);
    draw_by_lot(c, choices, level, seed);
    Run run = start_run(package, level, seed);
    run.station = c.unsettled ? settled(c, choices, level).start : c.start;
    run.choices = std::move(choices);
    return run;
}

std::uint32_t map_seed(const Run& run, const Station& station) noexcept {
    if (station.map.seed) {
        return *station.map.seed;
    }
    // FNV-1a over the seed of the run and the station's id.
    std::uint32_t hash = 2166136261U;
    const auto mix = [&hash](std::uint32_t byte) { hash = (hash ^ byte) * 16777619U; };
    for (int k = 0; k < 4; ++k) {
        mix((run.seed >> (8 * k)) & 0xFFU);
    }
    for (const char c : station.id) {
        mix(static_cast<unsigned char>(c));
    }
    return hash;
}

sim::MissionState start_map(const Run& run, const sim::Mission& mission) {
    return sim::start_mission(mission, run.variables);
}

bool holds(const Campaign& campaign, const std::vector<Condition>& when, const std::vector<std::int64_t>& variables,
           Level level) {
    return truth_of(campaign, when, {.level = level, .variables = &variables}) == Truth::yes;
}

bool asks_story(const std::vector<Condition>& when) {
    return std::ranges::any_of(when, [](const Condition& c) {
        return (c.asks == Asks::game &&
                (c.kind == sim::ConditionKind::flag || c.kind == sim::ConditionKind::counter)) ||
               asks_story(c.parts);
    });
}

std::string next_station(const Campaign& campaign, const Station& station, std::string_view result,
                         const std::vector<std::int64_t>& variables, Level level) {
    for (const Link& link : station.links) {
        const bool fits = link.on.empty() ? result != sim::kMissionLost : link.on == result;
        if (fits && holds(campaign, link.when, variables, level)) {
            return link.to;
        }
    }
    return {};
}

namespace {
// Flags and counters after the effects, each kept within its limits as on a map (sim/mission.cpp).
void change_story(const Campaign& campaign, const std::vector<Effect>& effects, Level level,
                  std::vector<std::int64_t>& variables) {
    for (const Effect& e : effects) {
        const auto found = std::ranges::find(campaign.variables, e.ref, &Variable::id);
        const auto at = static_cast<std::size_t>(found - campaign.variables.begin());
        if (at >= variables.size() || found == campaign.variables.end()) {
            continue;  // the reader and check_run() let none through
        }
        const std::int64_t amount = e.amount.at(level);
        const std::int64_t wanted = e.kind == sim::CampaignOrderKind::add ? variables[at] + amount : amount;
        variables[at] = std::clamp(wanted, found->min, found->max);
    }
}
}  // namespace

void release_officers(const Campaign& campaign, Run& run) {
    if (!run.bag.ships.empty() && !fleet_ahead(campaign, run.station, run.level)) {
        for (auto& ship : run.bag.ships) {
            ship.officer = -1;
        }
    }
}

Run after_sequence(const Campaign& campaign, const Run& run) {
    Run out = run;
    const Station* const station = campaign.station(run.station);
    if (station == nullptr || station->kind != StationKind::sequence) {
        return out;
    }
    change_story(campaign, station->sequence.then, run.level, out.variables);
    out.station = next_station(campaign, *station, {}, out.variables, run.level);
    if (out.station.empty() && !station->links.empty()) {
        out.station = station->links.back().to;  // the checks demand a link that always fits
    }
    release_officers(campaign, out);
    OPENMOO2_LOG_INFO("campaign", "sequence {} told: on to {}", run.station, out.station);
    return out;
}

Run after_fork(const Campaign& campaign, const Run& run, std::size_t option) {
    Run out = run;
    const Station* const station = campaign.station(run.station);
    if (station == nullptr || station->kind != StationKind::fork || option >= station->fork.options.size() ||
        !holds(campaign, station->fork.options[option].needs, run.variables, run.level)) {
        OPENMOO2_LOG_WARN("campaign", "option {} of {} cannot be taken", option, run.station);
        return out;
    }
    const ForkOption& taken = station->fork.options[option];
    change_story(campaign, taken.then, run.level, out.variables);
    out.decisions.push_back({.station = station->id, .option = taken.id});
    out.station = taken.to;
    release_officers(campaign, out);
    OPENMOO2_LOG_INFO("campaign", "choice {}: {} is taken, on to {}", station->id, taken.id, taken.to);
    return out;
}

Run after_answer(const Campaign& campaign, const Run& run, const SceneAnswer& answer) {
    Run out = run;
    if (holds(campaign, answer.needs, run.variables, run.level)) {
        change_story(campaign, answer.then, run.level, out.variables);
        OPENMOO2_LOG_INFO("campaign", "sequence {}: the answer {} is given", run.station, answer.id);
    }
    return out;
}

MapResult judge_map(const Run& run, const Station& station, const sim::Mission& mission, const sim::MissionState& state,
                    std::int64_t turns) {
    MapResult out{
        .station = station.id, .result = state.result, .turns = turns, .attempts = run.attempts, .level = run.level};
    bool optional_done = true;  // every optional goal that was shown
    for (std::size_t i = 0; i < mission.goals.size() && i < state.goals.size(); ++i) {
        const bool reached = state.goals[i].state == sim::GoalState::reached;
        out.points += reached ? mission.goals[i].points : 0;
        optional_done = optional_done && (mission.goals[i].required || reached || !state.goals[i].shown);
    }
    if (state.result != sim::kMissionWon) {
        return out;  // also an end of the author's own, as "fled" (#1576)
    }
    const std::int64_t silver = station.map.silver_turns.at(run.level), gold = station.map.gold_turns.at(run.level);
    // The turns after the victory cost nothing; only gold asks for the other goals, too, in its time.
    const std::int64_t won = state.play_on == sim::PlayOn::chosen ? std::min(state.won_turn, turns) : turns;
    out.medal = gold > 0 && turns <= gold && optional_done ? Medal::gold
                : silver > 0 && won <= silver              ? Medal::silver
                                                           : Medal::bronze;
    if (silver > won) {
        constexpr std::int64_t kPerTurn = 2, kMostTurns = 50;
        out.points += kPerTurn * std::min(silver - won, kMostTurns);
    }
    return out;
}

namespace {
// The numbers of an attempt go into the run: with the map that is over, or into what was tried before the next attempt.
// Called before the run counts on: `attempts` is still the one that has ended.
void note_numbers(Run& run, const MapResult& result, MapNumbers numbers, bool again) {
    if (!numbers.known()) {
        run.tried.reset();
        if (!again && !run.numbers.empty()) {
            run.numbers.resize(run.results.size());
        }
        return;
    }
    // Attempts nobody has noted make the sum unknown, not smaller.
    const std::optional<Tried> before = run.attempts <= 1 ? std::optional{Tried{}} : run.tried;
    const std::int64_t seconds = numbers.at(Figure::seconds);
    const std::int64_t together =
        !before || before->seconds < 0 || seconds < 0 ? kNotKnown : std::min(before->seconds + seconds, kHighestFigure);
    if (again) {
        run.tried.reset();
        if (before) {
            run.tried =
                Tried{.turns = std::min(before->turns + std::max<std::int64_t>(result.turns, 0), kHighestFigure),
                      .seconds = together};
        }
        return;
    }
    numbers.set(Figure::failed_turns, before ? before->turns : kNotKnown);
    numbers.set(Figure::seconds, together);
    run.numbers.resize(run.results.size());
    run.numbers.back() = numbers;
    run.tried.reset();
}
}  // namespace

Run after_map(const Campaign& campaign, const Run& run, const Station& station, const sim::MissionState& state,
              const MapResult& result, Bag bag, MapNumbers numbers) {
    Run out = run;
    const std::string next = next_station(campaign, station, result.result, state.variables, run.level);
    if (next.empty()) {
        note_numbers(out, result, numbers, true);
        ++out.attempts;
    } else {
        out.results.push_back(result);
        note_numbers(out, result, numbers, false);
        out.station = next;
        out.attempts = 1;
        out.variables = state.variables;
        out.bag = std::move(bag);
        release_officers(campaign, out);
    }
    OPENMOO2_LOG_INFO("campaign", "map {} ended with {} after {} turns, attempt {}: on to {}", station.id,
                      result.result, result.turns, run.attempts, next.empty() ? "the same map" : next);
    return out;
}

Score score_of(const Run& run, const Ending& ending) {
    static constexpr std::array<std::int64_t, kLevels> kPercent{80, 100, 130};
    Score out;
    Level lowest = run.results.empty() ? run.level : Level::hard;
    for (const MapResult& r : run.results) {
        out.maps += r.points;
        out.turns += r.turns;
        lowest = std::min(lowest, r.level);
    }
    out.ending = ending.points.at(run.level);
    out.percent = kPercent[static_cast<std::size_t>(lowest)];
    out.total = (out.maps + out.ending) * out.percent / 100;
    return out;
}

// ---- lines of the save ----

std::vector<std::string> run_lines(const Run& run) {
    std::vector<std::string> out{
        std::format("campaign {} {} {}", run.campaign, run.version, run.sha256),
        std::format("seed {}", run.seed),
        std::format("level {}", to_string(run.level)),
        std::format("station {} {}", run.station, run.attempts),
    };
    for (const std::int64_t v : run.variables) {
        out.push_back(std::format("variable {}", v));
    }
    for (const std::string& line : choice_lines(run.choices)) {
        out.push_back("chosen " + line);
    }
    for (const MapResult& r : run.results) {
        out.push_back(std::format("result {} {} {} {} {} {} {}", r.station, r.result, r.turns, r.attempts, r.points,
                                  to_string(r.medal), to_string(r.level)));
    }
    for (const Decision& d : run.decisions) {
        out.push_back(std::format("choice {} {}", d.station, d.option));
    }
    std::ranges::move(bag_lines(kBagWord, run.bag), std::back_inserter(out));
    // The last three: a save has each in a part of its own (save/remake_save, `PRIZ`, `FILE` and `AGIN`), so that an
    // older program says that a newer one wrote it. The first one counts the ships that 0.167 and 0.168 may refuse.
    if (const auto n = std::ranges::count_if(run.bag.ships, sim::built_by_nobody); n > 0) {
        out.push_back(std::format("prizes {}", n));
    }
    if (!run.file_sha256.empty()) {
        out.push_back(std::format("file {}", run.file_sha256));
    }
    if (run.again != 0) {
        out.push_back(std::format("again {}", run.again));
    }
    return out;
}

Expected<Run, std::string> parse_run(std::span<const std::string> lines) {
    Run out;
    if (lines.size() > kMostLines) {
        return Unexpected{std::format("the campaign's run has {} lines, at most {}", lines.size(), kMostLines)};
    }
    bool campaign = false, seed = false, level = false, station = false, prizes = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = lines[i];
        const std::string_view key = key_of(line);
        bool ok = false;
        if (key == "campaign" && !campaign) {
            if (const auto w = words_of(line, 4); !w.empty()) {
                out.campaign = w[1];
                out.version = w[2];
                out.sha256 = w[3];
                ok = campaign = true;
            }
        } else if (key == "seed" && !seed) {
            constexpr std::int64_t kHighestSeed = 0xFFFFFFFFLL;
            const auto w = words_of(line, 2);
            std::int64_t n = 0;
            if (!w.empty() && to_number(w[1], n) && n >= 0 && n <= kHighestSeed) {
                out.seed = static_cast<std::uint32_t>(n);
                ok = seed = true;
            }
        } else if (key == "again" && out.again == 0) {
            const auto w = words_of(line, 2);
            std::int64_t n = 0;
            if (!w.empty() && to_number(w[1], n) && n >= 1 && n <= std::numeric_limits<std::int32_t>::max()) {
                out.again = static_cast<std::uint32_t>(n);
                ok = true;
            }
        } else if (key == "prizes" && !prizes) {  // a word for older programs: the ships stand in the bag
            const auto w = words_of(line, 2);
            std::int64_t n = 0;
            ok = prizes = !w.empty() && to_number(w[1], n) && n >= 1 && n <= kMostWaiting;
        } else if (key == "file" && out.file_sha256.empty()) {
            const auto w = words_of(line, 2);
            if (!w.empty() && package::is_sha256(w[1])) {
                out.file_sha256 = w[1];
                ok = true;
            }
        } else if (key == "level" && !level) {
            const auto w = words_of(line, 2);
            if (const auto found = w.empty() ? std::nullopt : parse_level(w[1])) {
                out.level = *found;
                ok = level = true;
            }
        } else if (key == "station" && !station) {
            const auto w = words_of(line, 3);
            if (!w.empty() && to_number(w[2], out.attempts) && out.attempts >= 1) {
                out.station = w[1];
                ok = station = true;
            }
        } else if (key == "variable") {
            const auto w = words_of(line, 2);
            std::int64_t n = 0;
            if (!w.empty() && to_number(w[1], n)) {
                out.variables.push_back(n);
                ok = true;
            }
        } else if (key == "chosen") {
            const auto w = words_of(line, 3);
            ok = !w.empty() && read_choice(w[1], w[2], out.choices);
        } else if (key == "choice") {
            const auto w = words_of(line, 3);
            // Each fork lies on the way once: the chart has no circle.
            ok = !w.empty() && is_id(w[1]) && is_id(w[2]) &&
                 std::ranges::find(out.decisions, w[1], &Decision::station) == out.decisions.end();
            if (ok) {
                out.decisions.push_back({.station = std::string{w[1]}, .option = std::string{w[2]}});
            }
        } else if (key == kBagWord) {
            ok = read_bag_line(line, out.bag);
        } else if (key == "result") {
            MapResult r;
            if (read_result(line, r)) {
                out.results.push_back(std::move(r));
                ok = true;
            }
        }
        if (!ok) {
            return bad("run", i, line);
        }
    }
    if (!campaign || !seed || !level || !station) {
        return Unexpected{std::string{"the campaign's run is not complete"}};
    }
    return out;
}

std::vector<std::string> mission_lines(const sim::MissionState& state) {
    std::vector<std::string> out;
    for (const sim::GoalProgress& g : state.goals) {
        out.push_back(std::format("goal {} {} {}", kGoalStates[static_cast<std::size_t>(g.state) % kGoalStates.size()],
                                  g.shown ? 1 : 0, g.held));
    }
    for (const std::int64_t held : state.failures_held) {
        out.push_back(std::format("failure {}", held));
    }
    for (const sim::TriggerProgress& t : state.triggers) {
        out.push_back(std::format("event {} {}", t.times, t.last_turn));
    }
    for (const std::int64_t v : state.variables) {
        out.push_back(std::format("variable {}", v));
    }
    for (const std::int64_t made : state.groups) {
        out.push_back(std::format("group {}", made));
    }
    for (const std::int64_t n : state.bases) {
        out.push_back(std::format("start {}", n));
    }
    for (const sim::MapCount& row : state.counts.rows()) {
        out.push_back(std::format("count {} {} {} {} {}", kCounts[static_cast<std::size_t>(row.kind) % kCounts.size()],
                                  row.who, row.whom, row.detail, row.n));
    }
    for (const sim::WaitingScene& s : state.scenes) {
        // One that only waits is written as before there were answers.
        const bool plain = s.used == 0 && s.reply < 0 && !s.before;
        out.push_back(plain ? std::format("scene {} {}", s.scene, s.turn)
                            : std::format("talk {} {} {} {} {}", s.scene, s.turn, s.used, s.reply, s.before ? 1 : 0));
    }
    const auto turns = [&out](std::string_view key, const std::vector<std::int64_t>& list) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i] >= 0) {
                out.push_back(std::format("{} {} {}", key, i, list[i]));
            }
        }
    };
    turns("reached", state.goal_turns);
    turns("shown", state.scene_turns);
    if (state.asked != 0) {
        out.push_back(std::format("asked {}", state.asked));
    }
    if (state.play_on != sim::PlayOn::none) {
        out.push_back(std::format("play_on {} {}", kPlayOn[static_cast<std::size_t>(state.play_on) % kPlayOn.size()],
                                  state.won_turn));
    }
    if (!state.result.empty()) {
        out.push_back(std::format("result {}", state.result));
    }
    return out;
}

std::vector<std::string> mark_lines(const MapMarks& marks) {
    std::vector<std::string> out;
    for (std::size_t slot = 0; slot < marks.ships.size(); ++slot) {
        // Which ships came along is in came_lines: a program from before #2885 would call the line damaged.
        if (const std::uint32_t mark = marks.ships[slot]; (mark & ~sim::kShipBits) != 0) {
            out.push_back(std::format("ship {} {} {}", slot, (mark & ~sim::kShipBits) - 1,
                                      (mark & sim::kShipHeldBit) != 0 ? "held" : "free"));
        }
        if ((marks.ships[slot] & sim::kShipRaidBit) != 0) {
            out.push_back(std::format("raid {}", slot));
        }
    }
    for (int slot = 0; slot < sim::kMostShipSlots; ++slot) {
        const auto first = static_cast<std::size_t>(sim::refit_mark(slot));
        if (first + sim::kRefitWords > marks.players.size()) {
            break;
        }
        if (marks.players[first + sim::kRefitWords - 1]) {
            std::string line = std::format("refit {} ", slot);
            for (int j = 0; j < sim::kRefitWords; ++j) {
                line += std::format("{:08x}", marks.players[first + static_cast<std::size_t>(j)]);
            }
            out.push_back(std::move(line));
        }
    }
    for (std::size_t k = 0; k < marks.players.size(); ++k) {
        if (constexpr std::size_t kService = sim::kServiceMarks; marks.players[k] != 0 && k >= kService) {
            constexpr std::size_t kReserved = sim::kReservedMarks;
            if (k >= sim::kCouncilWars && k < sim::kRoadTurns) {
                out.push_back(std::format("council_war {} {}", k - sim::kCouncilWars, marks.players[k] - 1U));
                continue;
            }
            if (k == sim::kGuardianAlong && marks.players[k] == sim::kGuardianGift) {
                out.push_back("guardian 2");
                continue;
            }
            if (k == static_cast<std::size_t>(sim::kRoadTurns)) {
                out.push_back(std::format("roads {}", marks.players[k]));
                continue;
            }
            if (k >= kReserved && k < kReserved + sim::kLeaderWords) {
                out.push_back(std::format("reserved 0 {} {}", k - kReserved, marks.players[k]));
                continue;
            }
            if (k >= static_cast<std::size_t>(sim::kHiredMarks)) {
                continue;  // hires are in more_lines, arrivals in along.leaders
            }
            // Whose leaders are watched, or the bits of those who were let go (#2488).
            out.push_back(std::format("service {} {} {}", 0, k - kService, marks.players[k]));
        } else if (constexpr std::size_t kResearch = sim::kResearchMarks, kRow = sim::kResearchMarkRow;
                   marks.players[k] != 0 && k >= kResearch) {  // what is locked for an empire (#2502)
            out.push_back(
                std::format("research {} {} {}", (k - kResearch) / kRow, (k - kResearch) % kRow, marks.players[k]));
        } else if (marks.players[k] != 0) {
            out.push_back(std::format("treaty {} {} {}", k / sim::kLockRow, k % sim::kLockRow, marks.players[k]));
        }
    }
    return out;
}

Expected<MapMarks, std::string> parse_marks(std::span<const std::string> lines, int groups) {
    // The marks as the tables keep them.
    sim::RecordTable ships, players;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = lines[i];
        const std::string_view key = key_of(line);
        if (key == "refit") {
            const auto w = words_of(line, 3);
            std::int64_t slot = 0;
            if (w.empty() || !to_number(w[1], slot) || slot < 0 || slot >= sim::kMostShipSlots ||
                w[2].size() != 8 * sim::kRefitWords) {
                return bad("map", i, line);
            }
            const int first = sim::refit_mark(static_cast<int>(slot));
            const int last = first + sim::kRefitWords - 1;
            if (players.mark(last)) {
                return bad("map", i, line);
            }
            for (int j = 0; j < sim::kRefitWords; ++j) {
                const char* at = w[2].data() + 8 * j;
                std::uint32_t word = 0;
                if (std::from_chars(at, at + 8, word, 16).ptr != at + 8) {
                    return bad("map", i, line);
                }
                players.set_mark(first + j, word);
            }
            if ((players.mark(last) >> 24) != 1) {
                return bad("map", i, line);
            }
            continue;
        }
        // Old saves have only the treaty lines. Never infer a refusal from the election result.
        if (key == "council_war") {
            const auto w = words_of(line, 3);
            std::int64_t candidate = 0, person = 0;
            if (w.empty() || !to_number(w[1], candidate) || !to_number(w[2], person) || candidate < 0 ||
                candidate >= sim::kLockRow || person < 0 || person >= sim::kLockRow || candidate == person ||
                players.mark(sim::kCouncilWars + static_cast<int>(candidate)) != 0) {
                return bad("map", i, line);
            }
            sim::owe_council_war(players, static_cast<int>(candidate), static_cast<int>(person));
            continue;
        }
        if (key == "guardian") {
            if (line != "guardian 2" || players.mark(sim::kGuardianAlong) != 0) {
                return bad("map", i, line);
            }
            players.set_mark(sim::kGuardianAlong, sim::kGuardianGift);
            continue;
        }
        if (key == "raid" || key == "roads") {  // a ship of a raid; so many turns the roads stay closed (#2928)
            const auto w = words_of(line, 2);
            std::int64_t n = 0;
            const bool raid = key == "raid";
            if (w.empty() || !to_number(w[1], n) || n < (raid ? 0 : 1) ||
                n > (raid ? sim::kMostShipSlots - 1 : sim::kMissionClosedTurns)) {
                return bad("map", i, line);
            }
            if (raid) {
                const int slot = static_cast<int>(n);
                ships.set_mark(slot, ships.mark(slot) | sim::kShipRaidBit);
            } else {
                players.set_mark(sim::kRoadTurns, static_cast<std::uint32_t>(n));
            }
            continue;
        }
        if (key != "ship" && key != "treaty" && key != "research" && key != "service" && key != "reserved") {
            continue;
        }
        const auto w = words_of(line, 4);
        std::int64_t a = 0, b = 0, until = 0;
        constexpr std::int64_t kLast = 0xFFFF'FFFFLL;
        const bool numbers = !w.empty() && to_number(w[1], a) && to_number(w[2], b);
        if (key == "ship" && numbers && a >= 0 && a < sim::kMostShipSlots && b >= 0 && b < groups &&
            (w[3] == "held" || w[3] == "free")) {
            const int slot = static_cast<int>(a);
            ships.set_mark(
                slot, sim::ship_mark(static_cast<int>(b), w[3] == "held") | (ships.mark(slot) & sim::kShipRaidBit));
        } else if (key == "treaty" && numbers && a >= 0 && a < sim::kLockRow && b >= 0 && b < sim::kLockRow &&
                   to_number(w[3], until) && until > 0 && until <= kLast) {
            players.set_mark(static_cast<int>(a) * sim::kLockRow + static_cast<int>(b),
                             static_cast<std::uint32_t>(until));
        } else if (key == "research" && numbers && a >= 0 && a < sim::kLockRow && b >= 0 && b <= sim::kResearchNoted &&
                   to_number(w[3], until) && until > 0 && until <= (b == sim::kResearchNoted ? 1 : kLast)) {
            players.set_mark(sim::research_mark(static_cast<int>(a), static_cast<int>(b)),
                             static_cast<std::uint32_t>(until));
        } else if (key == "reserved" && numbers && a == 0 && b >= 0 && b < sim::kLeaderWords &&
                   to_number(w[3], until) && until > 0 && until <= kLast &&
                   (b < sim::kLeaderWords - 1 || (until >> (sim::kLeaderSlotCount % 32)) == 0)) {
            players.set_mark(sim::kReservedMarks + static_cast<int>(b), static_cast<std::uint32_t>(until));
        } else if (key == "service" && numbers && a == 0 && b >= 0 && b <= sim::kLeaderWords &&
                   to_number(w[3], until) && until > 0 && until <= (b == sim::kLeaderWords ? sim::kLockRow : kLast)) {
            players.set_mark(sim::kServiceMarks + static_cast<int>(b), static_cast<std::uint32_t>(until));
        } else {
            return bad("map", i, line);
        }
    }
    return MapMarks{.ships = ships.marks(), .players = players.marks()};
}

std::string guide_line(int step) {
    return std::format("guide {}", step);
}

Expected<int, std::string> parse_guide_step(std::span<const std::string> lines, std::size_t steps) {
    std::optional<std::int64_t> out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (key_of(lines[i]) != "guide") {
            continue;
        }
        const auto w = words_of(lines[i], 2);
        std::int64_t step = 0;
        if (out || w.empty() || !to_number(w[1], step) || step < 0 || step > static_cast<std::int64_t>(steps)) {
            return bad("map", i, lines[i]);
        }
        out = step;
    }
    return static_cast<int>(out.value_or(0));
}

namespace {
// "map harbour 2 1": the station, the attempt, and how many maps are behind the player.
std::string briefing_place(const Run& run) {
    return std::format("map {} {} {}", run.station, run.attempts, run.results.size());
}
}  // namespace

std::vector<std::string> pick_lines(const Run& run, const Bag& along) {
    std::vector<std::string> out{briefing_place(run)};
    for (const auto& leader : along.leaders) {
        out.push_back(std::format("leader {}", leader.number));
    }
    for (const auto& ship : along.ships) {
        if (ship.source >= 0) {
            out.push_back(std::format("ship {}", ship.source));
        }
    }
    return out;
}

std::vector<std::string> briefing_lines(const Run& run, const sim::MissionState& state) {
    std::vector<std::string> out;
    if (!state.briefed.empty()) {
        out.push_back(briefing_place(run));
    }
    for (const std::int64_t value : state.briefed) {
        out.push_back(std::format("value {}", value));
    }
    return out;
}

std::vector<std::int64_t> parse_briefing(std::span<const std::string> lines, const Run& run) {
    std::vector<std::int64_t> out;
    if (lines.empty() || lines.size() > kMaxVariables + 1 || lines.front() != briefing_place(run)) {
        return out;
    }
    for (const std::string& line : lines.subspan(1)) {
        const auto w = key_of(line) == "value" ? words_of(line, 2) : std::vector<std::string_view>{};
        std::int64_t value = 0;
        if (w.empty() || !to_number(w[1], value)) {
            return {};
        }
        out.push_back(value);
    }
    return out;
}

std::vector<std::string> more_lines(const Run& run, const std::vector<std::uint32_t>& players,
                                    const std::vector<sim::MissionNews>* opening) {
    std::vector<std::string> out;
    for (int word = 0; word < sim::kLeaderWords; ++word) {
        const auto at = static_cast<std::size_t>(sim::kHiredMarks + word);
        if (at < players.size() && players[at] != 0) {
            out.push_back(std::format("hired {} {}", word, players[at]));
        }
    }
    if (opening != nullptr) {
        out.emplace_back("opening");
        for (const sim::MissionNews& n : *opening) {
            if (n.kind == sim::MissionNews::Kind::script_stopped) {
                out.emplace_back("stopped");
            } else if (n.kind == sim::MissionNews::Kind::message) {
                out.push_back(std::format("{} {} {}", n.script ? "script" : "message", n.who, n.text));
            }
        }
    }
    if (!out.empty()) {
        out.insert(out.begin(), briefing_place(run));
    }
    return out;
}

MapMore parse_more(std::span<const std::string> lines, const Run& run) {
    constexpr std::size_t kMost = 2 + sim::kLeaderWords + 2 * sim::kMissionOrdersPerTurn;
    if (lines.empty() || lines.size() > kMost || lines.front() != briefing_place(run)) {
        return {};
    }
    MapMore out;
    for (const std::string& line : lines.subspan(1)) {
        const std::string_view key = key_of(line);
        const bool message = key == "message" || key == "script";
        const auto w = key == "hired" || message ? words_of(line, 3) : std::vector<std::string_view>{};
        std::int64_t a = 0, b = 0;
        if (line == "opening" && !out.opening) {
            out.opening.emplace();
        } else if (line == "stopped" && out.opening) {
            out.opening->push_back({.kind = sim::MissionNews::Kind::script_stopped});
        } else if (!w.empty() && message && out.opening && to_number(w[1], a) && a >= -1 && a < sim::kLockRow &&
                   is_text_key(w[2])) {
            out.opening->push_back({.kind = sim::MissionNews::Kind::message,
                                    .who = static_cast<int>(a),
                                    .text = std::string{w[2]},
                                    .script = key == "script"});
        } else if (!w.empty() && !message && !out.opening && to_number(w[1], a) && a >= 0 && a < sim::kLeaderWords &&
                   to_number(w[2], b) && b > 0 && b <= 0xFFFF'FFFFLL && out.hired[static_cast<std::size_t>(a)] == 0) {
            out.hired[static_cast<std::size_t>(a)] = static_cast<std::uint32_t>(b);
        } else {
            return {};  // nothing of it can be trusted
        }
    }
    return out;
}

std::vector<std::string> came_lines(const Run& run, const std::vector<std::uint32_t>& ships) {
    std::vector<std::string> out;
    for (std::size_t slot = 0; slot < ships.size(); ++slot) {
        if ((ships[slot] & sim::kShipBroughtBit) != 0) {
            out.push_back(std::format("ship {}", slot));
        }
    }
    if (!out.empty()) {
        out.insert(out.begin(), briefing_place(run));
    }
    return out;
}

std::vector<int> parse_came(std::span<const std::string> lines, const Run& run) {
    std::vector<int> out;
    if (lines.empty() || lines.size() > sim::kMostShipSlots + 1U || lines.front() != briefing_place(run)) {
        return out;
    }
    for (const std::string& line : lines.subspan(1)) {
        const auto w = key_of(line) == "ship" ? words_of(line, 2) : std::vector<std::string_view>{};
        std::int64_t slot = 0;
        if (w.empty() || !to_number(w[1], slot) || slot < 0 || slot >= sim::kMostShipSlots ||
            (!out.empty() && slot <= out.back())) {
            return {};  // nothing of it can be trusted
        }
        out.push_back(static_cast<int>(slot));
    }
    return out;
}

std::string date_line(int date) {
    return std::format("date {}", date);
}

int parse_date(std::span<const std::string> lines) {
    for (const std::string& line : lines) {
        const auto w = key_of(line) == "date" ? words_of(line, 2) : std::vector<std::string_view>{};
        std::int64_t date = 0;
        if (!w.empty() && to_number(w[1], date) && date >= kFirstDate && date <= kLastDate) {
            return static_cast<int>(date);
        }
    }
    return kUsualDate;
}

namespace {
// The lines of a map that came with the answers (#2101): a talk on its way, when something happened, whom the player
// has asked, whether he plays on.
bool read_talk(std::string_view line, sim::MissionState& out) {
    const auto w = words_of(line, 6);
    std::int64_t scene = 0, turn = 0, used = 0, reply = 0;
    if (w.empty() || !to_number(w[1], scene) || !to_number(w[2], turn) || !to_number(w[3], used) ||
        !to_number(w[4], reply) || (w[5] != "0" && w[5] != "1")) {
        return false;
    }
    const bool fits = scene >= 0 && scene < static_cast<std::int64_t>(kMaxScenes) && turn >= 0 && used >= 0 &&
                      used < (std::int64_t{1} << kMaxAnswers) && reply >= -1 &&
                      reply < static_cast<std::int64_t>(kMaxAnswers);
    if (!fits ||
        std::ranges::find(out.scenes, static_cast<int>(scene), &sim::WaitingScene::scene) != out.scenes.end()) {
        return false;
    }
    out.scenes.push_back({.scene = static_cast<int>(scene),
                          .turn = turn,
                          .used = static_cast<std::uint32_t>(used),
                          .reply = static_cast<int>(reply),
                          .before = w[5] == "1"});
    return true;
}
// "reached 2 14": in which turn number 2 happened; each once.
bool read_turn(std::string_view line, std::size_t most, std::vector<std::int64_t>& out) {
    const auto w = words_of(line, 3);
    std::int64_t index = 0, turn = 0;
    if (w.empty() || !to_number(w[1], index) || !to_number(w[2], turn) || index < 0 || turn < 0 ||
        index >= static_cast<std::int64_t>(most)) {
        return false;
    }
    const auto at = static_cast<std::size_t>(index);
    out.resize(std::max(out.size(), at + 1), -1);
    return std::exchange(out[at], turn) < 0;
}
bool read_asked(std::string_view line, std::uint32_t& out) {
    const auto w = words_of(line, 2);
    std::int64_t asked = 0;
    const bool ok = out == 0 && !w.empty() && to_number(w[1], asked) && asked > 0 && asked <= 0xFFFFFFFFLL;
    out = ok ? static_cast<std::uint32_t>(asked) : out;
    return ok;
}
bool read_play_on(std::string_view line, sim::MissionState& out) {
    const auto w = words_of(line, 3);
    const auto kind = w.empty() ? std::nullopt : place_in(kPlayOn, w[1]);
    if (!kind || *kind == 0 || out.play_on != sim::PlayOn::none || !to_number(w[2], out.won_turn) || out.won_turn < 0) {
        return false;
    }
    out.play_on = static_cast<sim::PlayOn>(*kind);
    return true;
}
}  // namespace

Expected<sim::MissionState, std::string> parse_mission(std::span<const std::string> lines) {
    sim::MissionState out;
    if (lines.size() > kMostMapLines) {
        return Unexpected{std::format("the campaign's map has {} lines, at most {}", lines.size(), kMostMapLines)};
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = lines[i];
        const std::string_view key = key_of(line);
        bool ok = false;
        if (key == "goal") {
            const auto w = words_of(line, 4);
            const auto state = w.empty() ? std::nullopt : place_in(kGoalStates, w[1]);
            sim::GoalProgress g;
            if (state && (w[2] == "0" || w[2] == "1") && to_number(w[3], g.held) && g.held >= 0) {
                g.state = static_cast<sim::GoalState>(*state);
                g.shown = w[2] == "1";
                out.goals.push_back(g);
                ok = true;
            }
        } else if (key == "count") {
            ok = read_count(line, out.counts);
        } else if (key == "failure" || key == "variable" || key == "group" || key == "start") {
            const auto w = words_of(line, 2);
            std::int64_t n = 0;
            if (!w.empty() && to_number(w[1], n) && (key == "variable" || n >= 0)) {
                (key == "failure" ? out.failures_held
                 : key == "group" ? out.groups
                 : key == "start" ? out.bases
                                  : out.variables)
                    .push_back(n);
                ok = true;
            }
        } else if (key == "scene") {
            const auto w = words_of(line, 3);
            std::int64_t scene = 0, turn = 0;
            // Which scenes there are fits_mission() knows; each waits once.
            ok = !w.empty() && to_number(w[1], scene) && to_number(w[2], turn) && scene >= 0 &&
                 scene < static_cast<std::int64_t>(kMaxScenes) && turn >= 0 &&
                 std::ranges::find(out.scenes, static_cast<int>(scene), &sim::WaitingScene::scene) == out.scenes.end();
            if (ok) {
                out.scenes.push_back({.scene = static_cast<int>(scene), .turn = turn});
            }
        } else if (key == "talk") {
            ok = read_talk(line, out);
        } else if (key == "reached" || key == "shown") {
            ok = key == "shown" ? read_turn(line, kMaxScenes, out.scene_turns)
                                : read_turn(line, kMaxGoals, out.goal_turns);
        } else if (key == "asked") {
            ok = read_asked(line, out.asked);
        } else if (key == "play_on") {
            ok = read_play_on(line, out);
        } else if (key == "refit" || key == "ship" || key == "treaty" || key == "research" || key == "service" ||
                   key == "guide" || key == "reserved" || key == "council_war" || key == "guardian" || key == "date" ||
                   key == "raid" || key == "roads" || key == kAlongWord || key.starts_with("script")) {
            ok = true;  // parse_marks, parse_guide_step, parse_date, parse_along and parse_script read them
        } else if (key == "event") {
            const auto w = words_of(line, 3);
            sim::TriggerProgress t;
            if (!w.empty() && to_number(w[1], t.times) && to_number(w[2], t.last_turn) && t.times >= 0) {
                out.triggers.push_back(t);
                ok = true;
            }
        } else if (key == "result" && out.result.empty()) {
            if (const auto w = words_of(line, 2); !w.empty()) {
                out.result = w[1];
                ok = !out.result.empty();
            }
        }
        if (!ok) {
            return bad("map", i, line);
        }
    }
    return out;
}

}  // namespace openmoo2::campaign
