// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/chart_check.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/editor/chart_edit.hpp"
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

// Whether the file says that the map belongs to another galaxy than the one the game makes: it would be refused. Only
// fingerprints of one kind can be compared.
bool other_galaxy(const Plan& plan, const GalaxyFacts& galaxy) {
    return !plan.fingerprint.empty() && plan.fingerprint != galaxy.fingerprint &&
           campaign::fingerprint_kind(plan.fingerprint) == campaign::fingerprint_kind(galaxy.fingerprint);
}

// The way without a condition that is missing behind those with one, where the reader says that the story stops there.
std::optional<WayRef> last_way(const Chart& chart, const std::string& station, const campaign::Problem& p) {
    const ChartStation* s = p.fault == Fault::no_way_fits ? chart.find(station) : nullptr;
    if (s == nullptr) {
        return std::nullopt;
    }
    const std::string result = p.values.empty() ? std::string{} : p.values.front();
    const WayKind kind = result == "won" ? WayKind::won : result.empty() ? WayKind::next : WayKind::result;
    const auto spare = std::ranges::find_if(s->ways, [&](const ChartWay& w) { return w.spare && w.kind == kind; });
    return spare != s->ways.end() ? std::optional{WayRef{s->id, static_cast<std::size_t>(spare - s->ways.begin())}}
                                  : std::nullopt;
}

// The place of a finding inside of its map; empty = elsewhere.
Path in_map(const Path& at) {
    constexpr std::size_t kNode = 3;
    const auto* list = at.size() > kNode ? std::get_if<std::string>(&at[1]) : nullptr;
    return list != nullptr && *list == kStations ? Path{at.begin() + kNode, at.end()} : Path{};
}
// The condition or effect of a goal, a defeat or an event that a place lies in, with the "not" round it.
Path part_to_take(Path at) {
    const auto* list = at.empty() ? nullptr : std::get_if<std::string>(&at.front());
    constexpr std::array<std::string_view, 4> kLists{"goals", "failures", "triggers", "at_start"};
    if (list == nullptr || std::ranges::find(kLists, *list) == kLists.end()) {
        return {};
    }
    const auto ends_part = [&] {
        const auto* name = std::get_if<std::string>(&at.back());
        return name == nullptr || (*name == "when" && at.size() == 3);
    };
    while (!at.empty() && !ends_part()) {
        at.pop_back();
    }
    return at.size() < 2 || (at.size() == 2 && *list != "at_start") ? Path{} : at;
}
bool speaks_of_nothing(Fault fault) {
    constexpr std::array kFaults{Fault::no_such_empire, Fault::no_such_place,  Fault::no_such_goal,
                                 Fault::no_such_group,  Fault::no_such_design, Fault::no_such_variable,
                                 Fault::no_such_scene,  Fault::no_such_event,  Fault::same_empire_twice};
    return std::ranges::find(kFaults, fault) != kFaults.end();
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
            } else if (way.kind == WayKind::result) {
                text = {std::format("The end \"{}\" of \"{}\" leads nowhere yet.", way.name, title),
                        std::format("Das Ende \"{}\" von \"{}\" führt noch nirgendwohin.", way.name, title)};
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
                           .station = s.id});
            if (chart.stations.size() > 1) {  // the last one has to stay
                out.back().repair = Point::Repair::remove;
                out.back().button = {"Take it out", "Herausnehmen"};
            }
        }
    }
}

}  // namespace

std::vector<Point> points_of(const Document& document, const Chart& chart, const std::vector<Finding>& found,
                             const std::vector<Plan>& plans, const KnownGalaxy& known, std::string_view naming) {
    std::vector<Point> out;
    open_ways(chart, out);
    // An ending has words: without the file for them none can be made, and the reader says what is wrong with it.
    if (!ChartEdit{document, chart}.has_words()) {
        for (Point& p : out) {
            if (p.repair == Point::Repair::ending) {
                p.repair = Point::Repair::none;
                p.button = {};
            }
        }
    }
    std::set<std::string, std::less<>> told;  // stations with a mistake that has its sentence already
    for (const Point& p : out) {
        if (p.kind == Advice::Kind::stop) {
            told.insert(p.repair == Point::Repair::begin ? std::string{} : p.station);
        }
    }
    for (const Plan& plan : plans) {
        const GalaxyFacts* galaxy = known(plan);
        const bool several = chart.maps > 1;
        const std::string title = shown_title(chart, plan.map);
        const auto on_map = [&](const std::string& text) {
            return several ? std::format("{}: {}", title, text) : text;
        };
        if (galaxy != nullptr && other_galaxy(plan, *galaxy)) {
            Plan again = plan;
            again.fingerprint = galaxy->fingerprint;
            out.push_back({.kind = Advice::Kind::stop,
                           .text = {on_map("This map was made for another galaxy."),
                                    on_map("Diese Karte wurde für eine andere Galaxie gemacht.")},
                           .station = plan.map,
                           .repair = Point::Repair::plan,
                           .button = {"Make it anew", "Neu machen"},
                           .plan = std::move(again)});
        }
        Advice advice = galaxy != nullptr && !plan.title.empty() ? advice_for(plan, *galaxy) : Advice{};
        if (advice.kind == Advice::Kind::fine) {
            continue;
        }
        if (advice.kind == Advice::Kind::stop) {
            told.insert(plan.map);
        }
        out.push_back({.kind = advice.kind,
                       .text = {on_map(advice.text.en), on_map(advice.text.de)},
                       .station = plan.map,
                       .repair = advice.repaired ? Point::Repair::plan : Point::Repair::none,
                       .button = std::move(advice.button),
                       .plan = std::move(advice.repaired),
                       .task = std::move(advice.task)});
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
        const auto way = last_way(chart, station, f.problem);
        if (way && ChartEdit{document, chart}.has_words()) {
            // The reader says it once for every people that has no way.
            if (std::ranges::find(out, way, &Point::way) == out.end()) {
                out.push_back({.kind = Advice::Kind::stop,
                               .text = words_of(chart, f.problem),
                               .station = station,
                               .way = way,
                               .repair = Point::Repair::ending,
                               .button = {"An ending", "Ein Ende"}});
            }
            continue;
        }
        out.push_back({.kind = f.problem.warning ? Advice::Kind::look : Advice::Kind::stop,
                       .text = words_of(chart, f.problem),
                       .station = station,
                       .at = in_map(f.at)});
        // Something that is not there: the part that speaks of it can go.
        if (const Path part = part_to_take(out.back().at); !part.empty() && speaks_of_nothing(f.problem.fault)) {
            out.back().at = part;
            out.back().repair = Point::Repair::rule;
            out.back().button = {"Take it out", "Herausnehmen"};
        }
    }
    std::ranges::stable_partition(out, [](const Point& p) { return p.kind == Advice::Kind::stop; });
    return out;
}

}  // namespace openmoo2::editor
