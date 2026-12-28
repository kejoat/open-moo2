// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/chart_check.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/editor/plain_words.hpp"

namespace openmoo2::editor {

using namespace parts;
using campaign::Fault;

namespace {

// The faults whose values are stations; an author knows their titles, not their ids.
bool names_stations(Fault fault) {
    constexpr std::array kFaults{Fault::no_such_station, Fault::circle, Fault::never_reached, Fault::link_never_taken};
    return std::ranges::find(kFaults, fault) != kFaults.end();
}

std::string shown_title(const Chart& chart, const std::string& id) {
    const ChartStation* s = chart.find(id);
    std::string out = s != nullptr && !s->title.empty() ? s->title : id;
    // A sentence has two lines: a long title is cut, between two letters.
    constexpr std::size_t kMost = 30;
    if (out.size() > kMost) {
        std::size_t end = kMost - 3;
        while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        out = out.substr(0, end) + "...";
    }
    return out;
}

Words words_of(const Chart& chart, const campaign::Problem& problem) {
    campaign::Problem p = problem;
    if (p.fault != Fault::none && p.fault != Fault::cannot_open) {
        if (names_stations(p.fault)) {
            for (std::string& value : p.values) {
                value = shown_title(chart, value);
            }
        }
        p = campaign::numbered(p.fault, std::move(p.values), p.file, p.line, shown_title(chart, p.station), p.warning);
    }
    return {plain_words(p, false), plain_words(p, true)};
}

// The station a finding is about: named by the reader, else the one its place lies in.
std::string station_of(const Document& document, const Finding& f) {
    if (!f.problem.station.empty()) {
        return f.problem.station;
    }
    constexpr std::size_t kNode = 3;  // campaign.json, nodes, its number
    const auto* list = f.at.size() >= kNode ? std::get_if<std::string>(&f.at[1]) : nullptr;
    if (list == nullptr || *list != kStations) {
        return {};
    }
    const JsonValue* node = document.find({f.at.begin(), f.at.begin() + kNode});
    return node != nullptr ? text_in(*node, "id") : std::string{};
}

// Whether nothing is wrong with a star's name but blanks at its ends.
bool only_blank(const campaign::Problem& p) {
    return p.fault == Fault::star_name && !p.values.empty() &&
           campaign::star_name_fault(trimmed(p.values.front())).empty();
}

// The ways at which the story stops.
void open_ways(const Chart& chart, std::vector<Point>& out) {
    const std::vector<bool> can_come = reached(chart);
    const auto start = std::ranges::find_if(chart.start, &ChartWay::open);
    if (start != chart.start.end() && !chart.stations.empty()) {
        // The first station nobody leads to is where the story begins.
        const std::vector<std::size_t> order = in_order(chart);
        const std::string& first = chart.stations[order.front()].id;
        out.push_back({.kind = Advice::Kind::stop,
                       .text = {"The story has no beginning.", "Die Geschichte hat keinen Anfang."},
                       .way = WayRef{{}, static_cast<std::size_t>(start - chart.start.begin())},
                       .repair = Point::Repair::begin,
                       .button = {"Begin there", "Dort beginnen"}});
        out.back().station = first;
    }
    for (std::size_t i = 0; i < chart.stations.size(); ++i) {
        const ChartStation& s = chart.stations[i];
        const std::string title = shown_title(chart, s.id);
        for (std::size_t w = 0; w < s.ways.size(); ++w) {
            const ChartWay& way = s.ways[w];
            if (way.broken()) {
                out.push_back(
                    {.kind = Advice::Kind::stop,
                     .text = {std::format("The defeat on \"{}\" leads to a station that is not there.", title),
                              std::format("Die Niederlage auf \"{}\" führt zu einer Station, die es nicht "
                                          "gibt.",
                                          title)},
                     .station = s.id,
                     .way = WayRef{s.id, w},
                     .repair = Point::Repair::again,
                     .button = {"Try again", "Noch einmal"}});
            }
            if (!way.open()) {
                continue;
            }
            Words text;
            if (way.kind == WayKind::answer) {
                text = {std::format("The answer \"{}\" leads nowhere yet.", way.name),
                        std::format("Die Antwort \"{}\" führt noch nirgendwohin.", way.name)};
            } else if (way.kind == WayKind::next) {
                text = {std::format("After \"{}\" a way or an ending is missing.", title),
                        std::format("Nach \"{}\" fehlt ein Weg oder ein Ende.", title)};
            } else {
                text = {std::format("After a victory on \"{}\" a way or an ending is missing.", title),
                        std::format("Nach einem Sieg auf \"{}\" fehlt ein Weg oder ein Ende.", title)};
            }
            out.push_back({.kind = Advice::Kind::stop,
                           .text = std::move(text),
                           .station = s.id,
                           .way = WayRef{s.id, w},
                           .repair = Point::Repair::ending,
                           .button = {"An ending", "Ein Ende"}});
        }
        if (!can_come[i]) {
            out.push_back({.kind = Advice::Kind::look,
                           .text = {std::format("Nobody ever gets to \"{}\": no way leads there.", title),
                                    std::format("Zu \"{}\" kommt niemand: Kein Weg führt dorthin.", title)},
                           .station = s.id,
                           .repair = Point::Repair::remove,
                           .button = {"Take it out", "Herausnehmen"}});
        }
    }
}

}  // namespace

std::vector<Point> points_of(const Document& document, const Chart& chart, const std::vector<Finding>& found,
                             const std::vector<Plan>& plans, const KnownGalaxy& known, std::string_view naming) {
    std::vector<Point> out;
    open_ways(chart, out);
    std::set<std::string, std::less<>> told;  // stations with a mistake that has its sentence already
    for (const Point& p : out) {
        if (p.kind == Advice::Kind::stop) {
            told.insert(p.repair == Point::Repair::begin ? std::string{} : p.station);
        }
    }
    for (const Plan& plan : plans) {
        const GalaxyFacts* galaxy = known(plan);
        Advice advice = galaxy != nullptr && !plan.title.empty() ? advice_for(plan, *galaxy) : Advice{};
        if (advice.kind == Advice::Kind::fine) {
            continue;
        }
        if (advice.kind == Advice::Kind::stop) {
            told.insert(plan.map);
        }
        const bool several = chart.maps > 1;
        const std::string title = shown_title(chart, plan.map);
        const auto on_map = [&](const std::string& text) {
            return several ? std::format("{}: {}", title, text) : text;
        };
        out.push_back({.kind = advice.kind,
                       .text = {on_map(advice.text.en), on_map(advice.text.de)},
                       .station = plan.map,
                       .repair = advice.repaired ? Point::Repair::plan : Point::Repair::none,
                       .button = std::move(advice.button),
                       .plan = std::move(advice.repaired)});
    }
    for (const Finding& f : found) {
        const std::string station = station_of(document, f);
        const bool blank = only_blank(f.problem);
        if (f.problem.fault == Fault::never_reached || (blank && station == naming) ||
            (!f.problem.warning && told.contains(station))) {
            continue;
        }
        if (const auto plan = std::ranges::find(plans, station, &Plan::map); blank && plan != plans.end()) {
            Plan clean = *plan;
            for (Task& t : clean.tasks) {
                t.name = trimmed(t.name);
            }
            out.push_back({.kind = Advice::Kind::stop,
                           .text = {"The name of a star has a blank at its end.",
                                    "Der Name eines Sterns hat ein Leerzeichen am Ende."},
                           .station = station,
                           .repair = Point::Repair::plan,
                           .button = {"Take it off", "Wegnehmen"},
                           .plan = std::move(clean)});
            told.insert(station);
            continue;
        }
        out.push_back({.kind = f.problem.warning ? Advice::Kind::look : Advice::Kind::stop,
                       .text = words_of(chart, f.problem),
                       .station = station});
    }
    std::ranges::stable_partition(out, [](const Point& p) { return p.kind == Advice::Kind::stop; });
    return out;
}

}  // namespace openmoo2::editor
