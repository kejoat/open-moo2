// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/chart_check.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/named_texts.hpp"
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

// ---- where a point is (show_me.hpp) ----

// The faults whose first value is the name of a text.
bool names_a_text(Fault fault) {
    constexpr std::array kFaults{Fault::text_missing,        Fault::text_misspelt,
                                 Fault::translation_missing, Fault::name_cut,
                                 Fault::summary_long,        Fault::title_long,
                                 Fault::text_empty,          Fault::unknown_placeholder,
                                 Fault::letters_not_shown,   Fault::signs_of_german_letters,
                                 Fault::text_too_long};
    return std::ranges::find(kFaults, fault) != kFaults.end();
}

Path in_node(const Chart& chart, const std::string& station, std::initializer_list<Step> more) {
    const ChartStation* s = chart.find(station);
    if (s == nullptr) {
        return {};
    }
    Path out{std::string{kMain}, std::string{kStations}, s->node};
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
// The part of a list of the station with this id; without it the list itself.
Path in_list(const Document& document, const Chart& chart, const std::string& station, std::string_view list,
             std::string_view id) {
    Path out = in_node(chart, station, {std::string{list}});
    const JsonValue* all = out.empty() ? nullptr : document.find(out);
    if (const std::size_t at = all != nullptr ? index_of(all->items, id) : kNoIndex; at != kNoIndex) {
        out.emplace_back(at);
    }
    return out;
}

// The place of a finding in campaign.json; of a text the member that names it, for the file of a language says nothing
// about where the player reads it.
Path place_of(const Document& document, const Chart& chart, const std::vector<NamedText>& texts, const Finding& f) {
    const campaign::Problem& p = f.problem;
    if (p.fault == Fault::star_name && p.values.size() > 1) {
        return in_list(document, chart, p.station, "places", p.values[1]);
    }
    if (names_a_text(p.fault) && !p.values.empty()) {
        const auto text = std::ranges::find(texts, p.values.front(), &NamedText::key);
        return text != texts.end() ? text->named : Path{};
    }
    const auto* file = f.at.empty() ? nullptr : std::get_if<std::string>(&f.at.front());
    return file != nullptr && *file == kMain ? f.at : Path{};
}

// Whether the chart or the guide has told this mistake already, in better words: the reader says that a way is missing,
// too, and that a map cannot be won. Everything else at the same station is a mistake of its own.
bool told_before(const std::vector<Point>& points, const Chart& chart, const Finding& f, const std::string& station) {
    constexpr std::array kSame{Fault::no_such_station, Fault::victory_leads_nowhere, Fault::result_leads_nowhere,
                               Fault::no_way_fits,     Fault::nothing_wins,          Fault::star_name,
                               Fault::star_taken};
    // Asked for here: MSVC gives a lambda a copy of its own of the list, and the iterators of two lists do not compare.
    const bool same = std::ranges::find(kSame, f.problem.fault) != kSame.end();
    // "There are 0 of them": the list of the ways itself.
    const auto* last = f.at.empty() ? nullptr : std::get_if<std::string>(&f.at.back());
    const bool empty_list = f.problem.fault == Fault::list_length && last != nullptr && *last == "links";
    const auto inside = [&](const Path& at) {
        return !at.empty() && f.at.size() >= at.size() && std::equal(at.begin(), at.end(), f.at.begin());
    };
    constexpr std::size_t kNode = 3;  // campaign.json, nodes, its number
    return std::ranges::any_of(points, [&](const Point& p) {
        const bool begin = p.repair == Point::Repair::begin;
        if (p.kind != Advice::Kind::stop || (begin ? std::string{} : p.station) != station) {
            return false;
        }
        const ChartWay* way = p.way ? find_way(chart, *p.way) : nullptr;
        return same || (f.problem.fault == Fault::none && f.at.size() <= (begin ? std::size_t{2} : kNode)) ||
               (way != nullptr && (inside(way->at) || (way->at.empty() && empty_list)));
    });
}

// ---- other languages ----

// "42 texts have no German version."
Words not_translated_words(std::size_t count, const std::string& language) {
    struct Name {
        std::string_view code, en, de;
    };
    constexpr std::array<Name, 5> kNames{{{"en", "English", "englische"},
                                          {"de", "German", "deutsche"},
                                          {"fr", "French", "französische"},
                                          {"es", "Spanish", "spanische"},
                                          {"it", "Italian", "italienische"}}};
    const std::string en = count == 1 ? "1 text has no" : std::format("{} texts have no", count);
    const std::string de = count == 1 ? "1 Text hat keine" : std::format("{} Texte haben keine", count);
    if (const auto name = std::ranges::find(kNames, language, &Name::code); name != kNames.end()) {
        return {std::format("{} {} version.", en, name->en), std::format("{} {} Fassung.", de, name->de)};
    }
    return {std::format("{} version in the language \"{}\".", en, language),
            std::format("{} Fassung in der Sprache \"{}\".", de, language)};
}

// One point for each language in which words are missing: fifty sentences would hide everything else.
void other_languages(const Document& document, const std::vector<NamedText>& texts, const std::vector<Finding>& found,
                     std::vector<Point>& out) {
    const std::vector<std::string> languages = languages_of(document);
    for (std::size_t i = 1; i < languages.size(); ++i) {  // the first is the main one
        const std::string& language = languages[i];
        std::vector<NamedText> missing = not_translated(document, texts, language);
        // One that is there under a misspelt name has a sentence of its own; those a script shows only the reader
        // knows.
        for (const Finding& f : found) {
            const campaign::Problem& p = f.problem;
            if (p.values.size() < 2 || p.values[1] != language) {
                continue;
            }
            if (p.fault == Fault::text_misspelt) {
                std::erase_if(missing, [&](const NamedText& t) { return t.key == p.values.front(); });
            } else if (p.fault == Fault::translation_missing &&
                       std::ranges::find(texts, p.values.front(), &NamedText::key) == texts.end()) {
                missing.push_back({.key = p.values.front()});
            }
        }
        if (!missing.empty()) {
            // Of the whole campaign: SHOW ME leads to the first of them, but no lamp of a station is lit for all.
            out.push_back({.kind = Advice::Kind::look,
                           .text = not_translated_words(missing.size(), language),
                           .where = missing.front().named,
                           .file = campaign::text_file_name(language)});
        }
    }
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
    const std::vector<NamedText> texts = named_texts(document);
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
                           .plan = std::move(again),
                           .where = in_node(chart, plan.map, {std::string{"galaxy"}})});
        }
        Advice advice = galaxy != nullptr && !plan.title.empty() ? advice_for(plan, *galaxy) : Advice{};
        if (advice.kind == Advice::Kind::fine) {
            continue;
        }
        // A goal; when the name of its star is what is wrong, the place with that name.
        const auto task = std::ranges::find(plan.tasks, advice.task, &Task::id);
        const bool unnamed = task != plan.tasks.end() && task->card == Card::settle &&
                             !campaign::star_name_fault(trimmed(task->name)).empty();
        Path where = unnamed ? in_list(document, chart, plan.map, "places", task->place)
                             : in_list(document, chart, plan.map, "goals", advice.task);
        out.push_back({.kind = advice.kind,
                       .text = {on_map(advice.text.en), on_map(advice.text.de)},
                       .station = plan.map,
                       .repair = advice.repaired ? Point::Repair::plan : Point::Repair::none,
                       .button = std::move(advice.button),
                       .plan = std::move(advice.repaired),
                       .task = std::move(advice.task),
                       .where = std::move(where)});
    }
    const std::vector<Point> before = out;  // what the chart and the guide have said
    for (const Finding& f : found) {
        const std::string station = station_of(document, f);
        const bool blank = only_blank(f.problem);
        if (f.problem.fault == Fault::never_reached || f.problem.fault == Fault::translation_missing ||
            (blank && station == naming) || (!f.problem.warning && told_before(before, chart, f, station))) {
            continue;
        }
        Path where = place_of(document, chart, texts, f);
        if (const auto plan = std::ranges::find(plans, station, &Plan::map); blank && plan != plans.end()) {
            // In every language the same repair: it is told once.
            if (std::ranges::any_of(
                    out, [&](const Point& p) { return p.station == station && p.button.en == "Take it off"; })) {
                continue;
            }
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
                           .plan = std::move(clean),
                           .where = std::move(where),
                           .file = f.problem.file,
                           .line = f.problem.line});
            continue;
        }
        const Words text = words_of(chart, f.problem);
        // A text that two parts share is one text: the first map has the title of the campaign until it gets its own.
        if (!where.empty() && std::ranges::any_of(out, [&](const Point& p) {
                return p.where == where && p.file == f.problem.file && p.text.en == text.en;
            })) {
            continue;
        }
        const auto way = last_way(chart, station, f.problem);
        if (way && ChartEdit{document, chart}.has_words()) {
            // The reader says it once for every people that has no way.
            if (std::ranges::find(out, way, &Point::way) == out.end()) {
                out.push_back({.kind = Advice::Kind::stop,
                               .text = text,
                               .station = station,
                               .way = way,
                               .repair = Point::Repair::ending,
                               .button = {"An ending", "Ein Ende"}});
            }
            continue;
        }
        out.push_back({.kind = f.problem.warning ? Advice::Kind::look : Advice::Kind::stop,
                       .text = text,
                       .station = station,
                       .at = in_map(f.at),
                       .where = std::move(where),
                       .file = f.problem.file,
                       .line = f.problem.line});
        // Something that is not there: the part that speaks of it can go.
        if (const Path part = part_to_take(out.back().at); !part.empty() && speaks_of_nothing(f.problem.fault)) {
            out.back().at = part;
            out.back().repair = Point::Repair::rule;
            out.back().button = {"Take it out", "Herausnehmen"};
        }
    }
    other_languages(document, texts, found, out);
    std::ranges::stable_partition(out, [](const Point& p) { return p.kind == Advice::Kind::stop; });
    return out;
}

}  // namespace openmoo2::editor
