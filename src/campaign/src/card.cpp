// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/campaign/card.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "openmoo2/sim/mission.hpp"

namespace openmoo2::campaign {
namespace {

bool any(const Number& n) noexcept {
    return std::ranges::any_of(n.values, [](std::int64_t v) { return v > 0; });
}

// The maps and endings the story can come to next, in the order of the ways: what is told and decided on the way there
// is passed through.
std::vector<const Station*> next_places(const Campaign& campaign, const Station* from, std::string_view first = {}) {
    std::vector<const Station*> out, open;
    std::set<const Station*> met;
    const auto come_to = [&](std::string_view id) {
        const Station* const s = campaign.station(id);
        if (s == nullptr || !met.insert(s).second) {
            return;
        }
        const bool place = s->kind == StationKind::map || s->kind == StationKind::ending;
        (place ? out : open).push_back(s);
    };
    if (from == nullptr) {
        come_to(first);
    } else {
        for (const Way& way : ways_of(*from)) {
            come_to(way.to);
        }
    }
    for (std::size_t i = 0; i < open.size(); ++i) {  // it grows on the way
        const Station* const through = open[i];
        for (const Way& way : ways_of(*through)) {
            come_to(way.to);
        }
    }
    return out;
}

constexpr std::string_view kMapWord{"map"}, kTriedWord{"tried"}, kNowWord{"now"};

std::vector<std::string_view> words(std::string_view line) {
    constexpr std::size_t kMost = 64;
    std::vector<std::string_view> out;
    while (!line.empty() && out.size() < kMost) {
        const std::size_t space = std::min(line.find(' '), line.size());
        out.push_back(line.substr(0, space));
        line.remove_prefix(std::min(space + 1, line.size()));
    }
    return out;
}

bool number(std::string_view word, std::int64_t& out) {
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), out);
    return !word.empty() && error == std::errc{} && end == word.data() + word.size();
}
// A figure of this card: a whole number, or kNotKnown.
bool figure(std::string_view word, std::int64_t& out) {
    return number(word, out) && out >= kNotKnown && out <= kHighestFigure;
}

// What tells a map of a run from every other one: its place in the order, and how it was ended.
using MapKey = std::tuple<std::size_t, std::string, std::int64_t, std::int64_t, std::int64_t>;
MapKey key_of_map(std::size_t place, const MapResult& r) {
    return {place, r.station, r.turns, r.attempts, r.points};
}
// And an attempt at a map: the station, the attempt, the maps behind the player.
using TriedKey = std::tuple<std::string, std::int64_t, std::size_t>;
TriedKey key_of_try(const Run& run) {
    return {run.station, run.attempts, run.results.size()};
}

constexpr std::string_view kNoLeaders{"-"};

std::string map_line(const MapKey& key, const MapNumbers& n) {
    const auto& [place, station, turns, attempts, points] = key;
    std::string out = std::format("{} {} {} {} {} {}", kMapWord, place, station, turns, attempts, points);
    for (const std::int64_t f : n.figures) {
        out += std::format(" {}", f);
    }
    for (std::size_t w = 0; w < sim::kLeaderWords; ++w) {
        out += n.leaders ? std::format(" {}", n.leaders->at(w)) : std::format(" {}", kNoLeaders);
    }
    return out;
}

// Nothing when it is no such line. Words behind the last one are of a later program and mean nothing here.
std::optional<std::pair<MapKey, MapNumbers>> read_map(const std::vector<std::string_view>& w) {
    constexpr std::size_t kHead = 6, kWords = kHead + kFigures + static_cast<std::size_t>(sim::kLeaderWords);
    std::int64_t place = 0, turns = 0, attempts = 0, points = 0;
    if (w.size() < kWords || w[0] != kMapWord || !number(w[1], place) || place < 0 || !number(w[3], turns) ||
        !number(w[4], attempts) || !number(w[5], points)) {
        return std::nullopt;
    }
    MapNumbers out;
    for (std::size_t i = 0; i < kFigures; ++i) {
        if (!figure(w[kHead + i], out.figures.at(i))) {
            return std::nullopt;
        }
    }
    std::array<std::uint32_t, sim::kLeaderWords> bits{};
    bool all = true;
    for (std::size_t i = 0; i < bits.size(); ++i) {
        std::int64_t n = 0;
        constexpr std::int64_t kHighestWord = 0xFFFFFFFFLL;
        all = all && number(w[kHead + kFigures + i], n) && n >= 0 && n <= kHighestWord;
        bits.at(i) = all ? static_cast<std::uint32_t>(n) : 0U;
    }
    if (all) {
        out.leaders = bits;
    }
    return std::pair{MapKey{static_cast<std::size_t>(place), std::string{w[2]}, turns, attempts, points}, out};
}

}  // namespace

bool tells_card(const Campaign& campaign) noexcept {
    return campaign.saving != Saving::never || campaign.tried_out;
}

Awards awards_of(const Campaign& campaign) noexcept {
    Awards out;
    if (!tells_card(campaign)) {
        return out;
    }
    for (const Station& s : campaign.stations) {
        const bool silver = any(s.map.silver_turns);
        out.medals = out.medals || silver || any(s.map.gold_turns);
        out.points = out.points || silver || any(s.ending.points) ||
                     std::ranges::any_of(s.map.goals, [](const Goal& g) { return any(g.points); });
    }
    return out;
}

void note_goals(MapNumbers& numbers, const sim::MissionState& state) noexcept {
    std::int64_t shown = 0, reached = 0;
    for (const sim::GoalProgress& g : state.goals) {
        shown += g.shown ? 1 : 0;
        reached += g.shown && g.state == sim::GoalState::reached ? 1 : 0;
    }
    numbers.set(Figure::goals, reached);
    numbers.set(Figure::goals_of, shown);
}

MapNumbers numbers_of(const Run& run, std::size_t place) {
    return place < run.numbers.size() ? run.numbers[place] : MapNumbers{};
}

std::int64_t sum_of(const Run& run, Figure figure) {
    if (run.results.empty()) {
        return kNotKnown;
    }
    std::int64_t out = 0;
    for (std::size_t i = 0; i < run.results.size(); ++i) {
        const std::int64_t n = numbers_of(run, i).at(figure);
        if (n < 0) {
            return kNotKnown;
        }
        out += n;
    }
    return out;
}

std::int64_t turns_with_failed(const Run& run) {
    const std::int64_t failed = sum_of(run, Figure::failed_turns);
    if (failed < 0) {
        return kNotKnown;
    }
    std::int64_t out = failed;
    for (const MapResult& r : run.results) {
        out += r.turns;
    }
    return out;
}

std::vector<int> leaders_all_the_way(const Run& run) {
    std::vector<int> out;
    if (run.results.size() < 2) {
        return out;
    }
    std::array<std::uint32_t, sim::kLeaderWords> all{};
    all.fill(~std::uint32_t{0});
    for (std::size_t i = 0; i < run.results.size(); ++i) {
        const MapNumbers n = numbers_of(run, i);
        if (!n.leaders) {
            return out;
        }
        for (std::size_t w = 0; w < all.size(); ++w) {
            all.at(w) &= n.leaders->at(w);
        }
    }
    constexpr int kBits = 32;
    for (int leader = 0; leader < sim::kLeaderWords * kBits; ++leader) {
        if ((all.at(static_cast<std::size_t>(leader / kBits)) >> (leader % kBits) & 1U) != 0) {
            out.push_back(leader);
        }
    }
    return out;
}

std::int64_t points_to_have(const Campaign& campaign, const Run& run, const Ending& ending) {
    std::int64_t out = ending.points.at(run.level);
    for (const MapResult& r : run.results) {
        if (const Station* const s = campaign.station(r.station); s != nullptr) {
            for (const Goal& g : s->map.goals) {
                out += g.points.at(r.level);
            }
        }
    }
    return out;
}

std::optional<RankNow> rank_of(const Campaign& campaign, const Run& run, const Ending& ending) {
    if (!awards_of(campaign).points) {
        return std::nullopt;
    }
    const std::int64_t total = score_of(run, ending).total;
    std::optional<RankNow> out;
    if (!campaign.ranks.empty()) {
        for (std::size_t i = 0; i < campaign.ranks.size() && campaign.ranks[i].points <= total; ++i) {
            out = RankNow{.place = i, .name = campaign.ranks[i].name};
        }
        return out;
    }
    const std::int64_t whole = points_to_have(campaign, run, ending);
    if (whole <= 0) {
        return std::nullopt;  // nothing on this way had points: there is nothing to measure by
    }
    for (std::size_t i = 0; i < kRankShares.size() && whole * kRankShares.at(i) <= total * 100; ++i) {
        out = RankNow{.place = i};
    }
    return out;
}

std::vector<std::string> lines_now(const Campaign& campaign, const std::vector<CardLine>& lines,
                                   const std::vector<std::int64_t>& variables, Level level, std::string_view result) {
    std::vector<std::string> out;
    for (const CardLine& l : shown_now(campaign, lines, variables, level)) {
        if (l.on.empty() ? result != sim::kMissionLost : l.on == result) {
            out.push_back(l.text);
        }
    }
    return out;
}

StoryWay way_through(const Campaign& campaign, const Run& run, std::span<const std::string> seen) {
    std::set<std::string_view> known{seen.begin(), seen.end()};
    std::vector<std::string_view> path;
    for (const MapResult& r : run.results) {
        path.push_back(r.station);
    }
    const Station* const here = campaign.station(run.station);
    if (here != nullptr && (here->kind == StationKind::map || here->kind == StationKind::ending)) {
        path.push_back(run.station);
    }
    known.insert(path.begin(), path.end());

    StoryWay out;
    const Station* from = nullptr;
    for (const std::string_view id : path) {
        WayStop stop{.station = std::string{id}};
        for (const Station* const s : next_places(campaign, from, campaign.start)) {
            stop.other += known.contains(s->id) ? 0U : 1U;
        }
        out.stops.push_back(std::move(stop));
        from = campaign.station(id);
    }
    // Everything a way of the story can lead to.
    std::vector<const Station*> open = next_places(campaign, nullptr, campaign.start);
    std::set<const Station*> met{open.begin(), open.end()};
    for (std::size_t i = 0; i < open.size(); ++i) {
        const Station* const s = open[i];
        if (!known.contains(s->id)) {
            ++(s->kind == StationKind::map ? out.maps_unseen : out.endings_unseen);
        }
        for (const Station* const next : next_places(campaign, s)) {
            if (met.insert(next).second) {
                open.push_back(next);
            }
        }
    }
    return out;
}

// ---- the part `card` ----

std::vector<std::string> card_lines(std::span<const Run* const> runs) {
    std::map<MapKey, MapNumbers> maps;
    std::map<TriedKey, Tried> tried;
    for (const Run* const run : runs) {
        for (std::size_t i = 0; i < run->results.size() && i < run->numbers.size(); ++i) {
            if (run->numbers[i].known()) {
                maps.try_emplace(key_of_map(i, run->results[i]), run->numbers[i]);
            }
        }
        if (run->tried) {
            tried.try_emplace(key_of_try(*run), *run->tried);
        }
    }
    std::vector<std::string> out;
    out.reserve(maps.size() + tried.size());
    for (const auto& [key, numbers] : maps) {
        out.push_back(map_line(key, numbers));
    }
    for (const auto& [key, t] : tried) {
        const auto& [station, attempts, behind] = key;
        out.push_back(std::format("{} {} {} {} {} {}", kTriedWord, station, attempts, behind, t.turns, t.seconds));
    }
    return out;
}

std::vector<std::string> card_lines(const Run& run, std::optional<Playing> now) {
    const Run* const one = &run;
    std::vector<std::string> out = card_lines(std::span<const Run* const>{&one, 1});
    if (now) {
        out.push_back(std::format("{} {} {} {} {} {}", kNowWord, run.station, run.attempts, run.results.size(),
                                  now->turn, std::min(now->seconds, kHighestFigure)));
    }
    return out;
}

void read_card(std::span<const std::string> lines, std::span<Run* const> runs) {
    std::map<MapKey, MapNumbers> maps;
    std::map<TriedKey, Tried> tried;
    for (const std::string& line : lines) {
        const auto w = words(line);
        if (auto map = read_map(w)) {
            maps.insert(std::move(*map));
            continue;
        }
        constexpr std::size_t kWords = 6;
        std::int64_t attempts = 0, behind = 0;
        Tried t;
        if (w.size() >= kWords && w[0] == kTriedWord && number(w[2], attempts) && number(w[3], behind) && behind >= 0 &&
            figure(w[4], t.turns) && t.turns >= 0 && figure(w[5], t.seconds)) {
            tried.try_emplace(TriedKey{std::string{w[1]}, attempts, static_cast<std::size_t>(behind)}, t);
        }
    }
    if (maps.empty() && tried.empty()) {
        return;
    }
    for (Run* const run : runs) {
        std::vector<MapNumbers> numbers(run->results.size());
        bool found = false;
        for (std::size_t i = 0; i < run->results.size(); ++i) {
            if (const auto at = maps.find(key_of_map(i, run->results[i])); at != maps.end()) {
                numbers[i] = at->second;
                found = found || at->second.known();
            }
        }
        if (found) {
            run->numbers = std::move(numbers);
        }
        if (const auto at = tried.find(key_of_try(*run)); at != tried.end()) {
            run->tried = at->second;
        }
    }
}

std::int64_t seconds_played(std::span<const std::string> lines, const Run& run, std::int64_t turn) {
    for (const std::string& line : lines) {
        const auto w = words(line);
        constexpr std::size_t kWords = 6;
        std::int64_t attempts = 0, behind = 0, at = 0, seconds = 0;
        if (w.size() >= kWords && w[0] == kNowWord && w[1] == run.station && number(w[2], attempts) &&
            attempts == run.attempts && number(w[3], behind) &&
            behind == static_cast<std::int64_t>(run.results.size()) && number(w[4], at) && at == turn &&
            figure(w[5], seconds)) {
            return seconds;
        }
    }
    return kNotKnown;
}

}  // namespace openmoo2::campaign
