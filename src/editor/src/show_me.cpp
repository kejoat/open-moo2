// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/show_me.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;
using Where = Target::Where;

namespace {

constexpr std::size_t kNode = 3;  // campaign.json, nodes, its number

bool begins_with(const Path& path, const Path& start) {
    return path.size() >= start.size() && std::equal(start.begin(), start.end(), path.begin());
}
std::string_view word_at(const Path& path, std::size_t i) {
    const auto* word = i < path.size() ? std::get_if<std::string>(&path[i]) : nullptr;
    return word != nullptr ? std::string_view{*word} : std::string_view{};
}
std::size_t number_at(const Path& path, std::size_t i) {
    const auto* number = i < path.size() ? std::get_if<std::size_t>(&path[i]) : nullptr;
    return number != nullptr ? *number : std::size_t{0};
}

// The way a place lies in: its target and an answer's words are changed on the chart, conditions and the like are not.
std::optional<Target> in_ways(const std::vector<ChartWay>& ways, const std::string& station, const Path& at) {
    for (std::size_t w = 0; w < ways.size(); ++w) {
        if (ways[w].at.empty() || !begins_with(at, ways[w].at)) {
            continue;
        }
        const std::string_view member = word_at(at, ways[w].at.size());
        if (member == "text") {
            return Target{.where = Where::answer, .station = station, .number = w};
        }
        if (member.empty() || member == "to" || member == "on") {
            return Target{.where = Where::way, .station = station, .number = w};
        }
        return Target{};
    }
    return std::nullopt;
}

// The first part of the goals and events that speaks of a place of the map: there its name can be typed.
std::optional<Target> speaks_of(const JsonValue& part, std::string_view place, Path& at) {
    for (const std::string_view member : {"place", "look_at"}) {
        if (part.is_object() && text_in(part, member) == place) {
            return Target{.where = Where::rule, .at = at, .member = std::string{member}};
        }
    }
    for (std::size_t i = 0; i < part.items.size(); ++i) {
        at.emplace_back(i);
        if (auto found = speaks_of(part.items[i], place, at)) {
            return found;
        }
        at.pop_back();
    }
    for (const JsonMember& m : part.members) {
        at.emplace_back(m.key);
        if (auto found = speaks_of(m.value, place, at)) {
            return found;
        }
        at.pop_back();
    }
    return std::nullopt;
}

bool is_rule(std::string_view member) {
    constexpr std::array<std::string_view, 4> kLists{"goals", "failures", "triggers", "at_start"};
    return std::ranges::find(kLists, member) != kLists.end();
}

Target in_map(const Document& document, const ChartStation& s, bool guided, const Path& at) {
    const std::string_view member = word_at(at, kNode);
    if (is_rule(member)) {
        return {.where = Where::rule, .at = {at.begin() + kNode, at.end()}};
    }
    if (member == "places") {
        const JsonValue* place =
            document.find({at.begin(), at.begin() + static_cast<std::ptrdiff_t>(std::min(at.size(), kNode + 2))});
        const JsonValue* map = document.find({at.begin(), at.begin() + kNode});
        if (const std::string id = place != nullptr ? text_in(*place, "id") : std::string{}; !id.empty()) {
            for (const JsonMember& list : map->members) {
                Path in{list.key};
                if (!is_rule(list.key)) {
                    continue;
                }
                if (auto found = speaks_of(list.value, id, in)) {
                    found->names =
                        word_at(at, kNode + 2) != "star";  // two places with one star: another star is chosen
                    return *found;
                }
            }
        }
        return {};
    }
    if (!guided) {
        return {};
    }
    if (member == "briefing") {
        const Path named = begin_named(document, s.id);
        return !named.empty() && (begins_with(at, named) || begins_with(named, at)) ? Target{.where = Where::words}
                                                                                    : Target{};
    }
    if (member == "galaxy") {
        return {.where = Where::galaxy};
    }
    const std::string_view of_empire = word_at(at, kNode + 2);
    if (member != "empires" || (!of_empire.empty() && of_empire != "race")) {
        return {};
    }
    // The player is the first of them; the list as a whole leads to the first opponent, as the page begins.
    return {.where = Where::who, .number = at.size() > kNode + 1 ? number_at(at, kNode + 1) : std::size_t{1}};
}

Target in_station(const Document& document, const ChartStation& s, bool guided, const Path& at) {
    if (at.size() == kNode) {
        return {.where = Where::station};
    }
    if (const auto way = in_ways(s.ways, s.id, at)) {
        return *way;
    }
    const std::string_view member = word_at(at, kNode);
    if (member == "title") {
        return {.where = Where::title};
    }
    // Lists that are changed on the station as a whole, and the switches for what comes along into a map (#2488,
    // #2525), which a first map does not have. The row of a map also takes a leader out of its list (#2543).
    const bool has_switch = s.behind_map || s.brings || s.brings_ships || s.brings_designs;
    const JsonValue* const part = document.find(at);
    if (at.size() == kNode + 1 && (member == "options" || member == "steps" || member == "epilogue" ||
                                   // A "bring" that is no list of parts has no switch: only the file can change it.
                                   (member == "bring" && has_switch && part != nullptr && part->is_object()))) {
        return {.where = Where::station};
    }
    if (member == "reserved_leaders" && s.kind == StationKind::map) {
        // One of the list that the row can show; any other mistake in the list is for the file.
        if (at.size() == kNode + 2 && part != nullptr && part->is_integer() && part->integer >= 0 &&
            part->integer <= kMostLeader) {
            return {.where = Where::station,
                    .number = static_cast<std::size_t>(part->integer),
                    .member = std::string{member}};
        }
        return {};
    }
    switch (s.kind) {
        case StationKind::map:
            return in_map(document, s, guided, at);
        case StationKind::scene:
        case StationKind::ending:
            // A step that shows something else than words is made by hand.
            if (const std::size_t page = number_at(at, kNode + 1);
                member == (s.kind == StationKind::scene ? "steps" : "epilogue") &&
                !page_of(document, s, page).named.empty() &&
                (at.size() == kNode + 2 || word_at(at, kNode + 2) == "text")) {
                return {.where = Where::page, .number = page};
            }
            break;
        case StationKind::choice:
            if (member == "text") {
                return {.where = Where::page};
            }
            break;
        case StationKind::unknown:
            break;
    }
    return {};
}

Target in_campaign(const Document& document, const Chart& chart, const Guided& guided, const Path& at) {
    const std::string_view part = word_at(at, 1);
    if (part == "package") {
        return word_at(at, 2) == "title" ? Target{.where = Where::campaign} : Target{};
    }
    if (part == "start") {
        return in_ways(chart.start, {}, at).value_or(Target{.where = Where::way});
    }
    if (part != kStations || at.size() < kNode) {
        return {};
    }
    const auto station = std::ranges::find(chart.stations, number_at(at, 2), &ChartStation::node);
    if (station == chart.stations.end()) {
        return {};
    }
    Target out = in_station(document, *station, guided(station->id), at);
    out.station = station->id;
    return out;
}

}  // namespace

Target target_of(const Document& document, const Chart& chart, const Guided& guided, const Point& point) {
    if (point.way && find_way(chart, *point.way) != nullptr) {
        return {.where = Where::way, .station = point.way->station, .number = point.way->way};
    }
    if (!point.language.empty()) {
        return {.where = Where::texts, .member = point.language, .text_key = point.text_key};
    }
    Target out;
    // The words of another language are wrong: the field of the main one is right, and its text would be changed.
    const bool other =
        point.line != 0 && !point.file.empty() && point.file != kMain && point.file != words_file_of(document);
    if (!other && word_at(point.where, 0) == kMain) {
        out = in_campaign(document, chart, guided, point.where);
        if (out.where == Where::rule && point.by_hand) {
            out = {};  // no sentence shows it: the file and its line are told
        } else if (out.where == Where::rule && out.member.empty()) {
            out.member = point.member;
        }
    } else if (point.where.empty() && point.file.empty() && chart.find(point.station) != nullptr) {
        out.where = Where::station;
    }
    if (out.where == Where::station && point.leader >= 0 && point.leader <= kMostLeader) {
        out.member = "reserved_leaders";
        out.number = static_cast<std::size_t>(point.leader);
    }
    if (out.where == Where::file) {
        out.file = !point.file.empty() ? point.file : std::string{word_at(point.where, 0)};
        out.line = point.line;
    }
    if (out.station.empty() && out.where != Where::way) {  // a way without a station is one of the start
        out.station = point.station;
    }
    return out;
}

}  // namespace openmoo2::editor
