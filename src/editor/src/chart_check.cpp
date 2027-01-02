// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/chart_check.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/editor/plain_words.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "openmoo2/editor/rules.hpp"
#include "openmoo2/editor/text_table.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;
using campaign::Fault;

namespace {

// The faults whose values are stations; an author knows their titles, not their ids.
bool names_stations(Fault fault) {
    constexpr std::array kFaults{Fault::no_such_station, Fault::circle, Fault::never_reached, Fault::link_never_taken};
    return std::ranges::find(kFaults, fault) != kFaults.end();
}

// A sentence has two lines: what is long is cut, between two letters.
std::string shortened(std::string out, std::size_t most) {
    if (out.size() > most) {
        std::size_t end = most - 3;
        while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        out = out.substr(0, end) + "...";
    }
    return out;
}
std::string shown_title(const Chart& chart, const std::string& id) {
    const ChartStation* s = chart.find(id);
    return shortened(s != nullptr && !s->title.empty() ? s->title : id, 30);
}

// `called`: what the page says instead of the first value, which is a word of the file; empty = that one stays.
Words words_of(const Chart& chart, const campaign::Problem& problem, const Words& called) {
    campaign::Problem p = problem;
    if (!called.empty() && !p.values.empty()) {
        const auto said = [&](bool german) {
            campaign::Problem own = p;
            own.values.front() = german ? called.de : called.en;
            return plain_words(campaign::numbered(own.fault, std::move(own.values), own.file, own.line,
                                                  shown_title(chart, own.station), own.warning),
                               german);
        };
        return {said(false), said(true)};
    }
    if (p.fault != Fault::none && p.fault != Fault::cannot_open) {
        if (names_stations(p.fault)) {
            for (std::string& value : p.values) {
                value = shown_title(chart, value);
            }
        } else if (p.fault == Fault::leader_earlier && p.values.size() > 1) {  // the leader's number, then the map
            p.values[1] = shown_title(chart, p.values[1]);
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
    return p.fault == Fault::star_name && !p.values.empty() && trimmed(p.values.front()) != p.values.front() &&
           campaign::star_name_fault(trimmed(p.values.front()), false).empty();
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

// What the texts page calls a text: "The storm: page 2". A title is called by what it says. Of a text that only the
// file knows, or that is missing there, the name stays: whoever mends it looks for that (#2921).
Words called_text(const Chart& chart, const std::vector<NamedText>& texts, const campaign::Problem& p) {
    if (!names_a_text(p.fault) || p.fault == Fault::text_missing || p.fault == Fault::text_misspelt ||
        p.values.empty()) {
        return {};
    }
    std::string_view key = p.values.front();
    auto text = std::ranges::find(texts, key, &NamedText::key);
    if (text == texts.end() && key.ends_with(campaign::kLightText)) {  // the second text of a guide's page
        key.remove_suffix(campaign::kLightText.size());
        text = std::ranges::find(texts, key, &NamedText::key);
    }
    if (text == texts.end()) {
        return {};
    }
    const std::string title = text->station.empty() ? std::string{} : shown_title(chart, text->station);
    if (p.fault == Fault::title_long && !title.empty()) {
        Words out;
        out.en = out.de = title;
        return out;
    }
    const Words where = where_words(text->named);
    const std::string before = title.empty() ? std::string{} : title + ": ";
    return {before + where.en, before + where.de};
}

// What the page of the goals calls the goal, defeat or event a sentence is about: as its list shows it, never by the
// id, which only the file has (#2921).
Words called_rule(const Document& document, const std::string& station, const Path& at, Fault fault,
                  const GalaxyFacts* galaxy, const RuleNames& data) {
    constexpr std::array kFaults{Fault::true_at_once,  Fault::start_is_enough,  Fault::goal_too_late,
                                 Fault::goal_too_high, Fault::goal_lost_before, Fault::never_again,
                                 Fault::no_own_words,  Fault::waits_in_circle,  Fault::defeat_untold};
    if (std::ranges::find(kFaults, fault) == kFaults.end() || at.size() < 2) {
        return {};
    }
    const auto words = [&](bool german) {
        RuleNames names = data;
        names.empire = [&](std::string_view id) {  // an opponent is called as its people
            const JsonValue* list = document.find({std::string{kMain}, std::string{kStations}});
            const auto& maps = list != nullptr ? list->items : std::vector<JsonValue>{};
            const auto map =
                std::ranges::find_if(maps, [&](const JsonValue& m) { return text_in(m, "id") == station; });
            for (const JsonValue& e : map != maps.end() ? list_in(*map, "empires") : std::vector<JsonValue>{}) {
                const auto race = whole_in(e, "race");
                if (text_in(e, "id") == id && race && *race >= 0 && *race < 100 && data.race) {
                    return data.race(static_cast<int>(*race));
                }
            }
            return std::string{};
        };
        names.star = [&](int star) {
            const bool there = galaxy != nullptr && star >= 0 && static_cast<std::size_t>(star) < galaxy->stars.size();
            return there ? galaxy->stars[static_cast<std::size_t>(star)].name : std::string{};
        };
        const std::vector<Rule> rules = read_rules(document, station, names, german);
        const auto found = std::ranges::find_if(
            rules, [&](const Rule& r) { return r.at.size() == 2 && r.at[0] == at[0] && r.at[1] == at[1]; });
        std::string said = found != rules.end() ? shortened(found->short_words, 30) : std::string{};
        std::ranges::replace(said, '"', '\'');  // the sentence puts its own round all of it
        return said;
    };
    Words out{words(false), words(true)};
    return out.en.empty() || out.de.empty() ? Words{} : out;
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

// Adds the member of a goal that holds this field of the guide, so SHOW ME lights the very value (#2822).
void add_field(Path& goal, FieldKind field) {
    switch (field) {
        case FieldKind::count:
            goal.insert(goal.end(), {std::string{"when"}, std::string{"count"}});
            break;
        case FieldKind::rival:
            goal.insert(goal.end(), {std::string{"when"}, std::string{"whom"}});
            break;
        case FieldKind::star:
            goal.insert(goal.end(), {std::string{"when"}, std::string{"place"}});
            break;
        case FieldKind::until:
            goal.emplace_back(std::string{"until_turn"});
            break;
        case FieldKind::none:
        case FieldKind::must:
        case FieldKind::hold:
        case FieldKind::treaty:
            break;
    }
}

// The condition that asks for more systems than the galaxy has, when nothing beside it can make up for that; empty =
// it can come true on this level, as far as systems tell (#2821).
std::optional<Path> too_many_systems(const JsonValue& when, const Path& at, int systems, std::size_t level,
                                     int depth = 0) {
    constexpr int kDeepest = 8;  // the reader allows four
    if (!when.is_object() || depth > kDeepest) {
        return std::nullopt;
    }
    if (text_in(when, "is") == "owns_systems") {
        const RuleNumber n = number_in(when, *condition_form("owns_systems")->slot("count"));
        return n.there && !n.share && n.values[level] > systems ? std::optional{at} : std::nullopt;
    }
    for (const std::string_view group : {"all", "any", "some"}) {
        const std::vector<JsonValue>& parts = list_in(when, group);
        std::vector<Path> never;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            Path inner = at;
            inner.insert(inner.end(), {std::string{group}, i});
            if (auto found = too_many_systems(parts[i], inner, systems, level, depth + 1)) {
                never.push_back(std::move(*found));
            }
        }
        if (never.empty()) {
            continue;
        }
        const RuleNumber count = number_in(when, Slot{.member = "count", .kind = SlotKind::amount});
        const auto all = static_cast<std::int64_t>(parts.size());
        const std::int64_t needed = group == "all"   ? all
                                    : group == "any" ? 1
                                                     : std::clamp<std::int64_t>(count.values[level], 1, all);
        if (all - static_cast<std::int64_t>(never.size()) < needed) {
            return never.front();
        }
    }
    return std::nullopt;
}

struct Level {
    std::string_view id;
    Words name;
};
const std::array<Level, 3>& all_levels() {
    static const std::array<Level, 3> kLevels{
        {{"easy", {"Easy", "Leicht"}}, {"normal", {"Normal", "Normal"}}, {"hard", {"Hard", "Schwer"}}}};
    return kLevels;
}
// Whether the campaign can be begun on this level.
bool offers(const Document& document, std::string_view level) {
    const JsonValue* difficulty = document.find({std::string{kMain}, std::string{"difficulty"}});
    const JsonValue* list = difficulty != nullptr ? difficulty->find("levels") : nullptr;
    return list == nullptr || !list->is_array() ||
           std::ranges::any_of(list->items, [&](const JsonValue& v) { return v.is_string() && v.string == level; });
}

// The place of a finding in campaign.json; of a text the member that names it, for the file of a language says nothing
// about where the player reads it.
Path place_of(const Document& document, const Chart& chart, const std::vector<NamedText>& texts, const Finding& f) {
    const campaign::Problem& p = f.problem;
    if (p.fault == Fault::star_name && p.values.size() > 1) {
        return in_list(document, chart, p.station, "places", p.values[1]);
    }
    if (p.fault == Fault::star_taken && !p.values.empty()) {  // which star it is, not its name
        Path place = in_list(document, chart, p.station, "places", p.values.front());
        place.emplace_back(std::string{"star"});
        return place;
    }
    if (p.fault == Fault::goal_too_late && !p.values.empty()) {
        Path goal = in_list(document, chart, p.station, "goals", p.values.front());
        add_field(goal, FieldKind::until);
        return goal;
    }
    if (names_a_text(p.fault) && !p.values.empty()) {
        const auto text = std::ranges::find(texts, p.values.front(), &NamedText::key);
        return text != texts.end() ? text->named : Path{};
    }
    const auto* file = f.at.empty() ? nullptr : std::get_if<std::string>(&f.at.front());
    return file != nullptr && *file == kMain ? f.at : Path{};
}

// Whether a page can change what is wrong in the goals and events of a map, and in which field (#2746, #2747). A map
// is read once for all its mistakes.
class InRules {
public:
    explicit InRules(const Document& document) : document_(document) {}
    void tell(Point& p) {
        const Path at = in_map(p.where);
        const auto* list = at.empty() ? nullptr : std::get_if<std::string>(&at.front());
        constexpr std::array<std::string_view, 4> kLists{"goals", "failures", "triggers", "at_start"};
        if (list == nullptr || std::ranges::find(kLists, *list) == kLists.end()) {
            return;
        }
        constexpr std::ptrdiff_t kNode = 3;
        const JsonValue* whole = document_.find({p.where.begin(), p.where.begin() + kNode + 1});
        const auto [rules, fresh] = known_.try_emplace(p.station);
        if (fresh) {
            rules->second = read_rules(document_, p.station, {}, false);
        }
        const RulePlace place = place_in_rules(rules->second, at);
        p.by_hand = place.by_hand || (whole != nullptr && !whole->is_array());
        p.member = place.member;
    }

private:
    const Document& document_;
    std::map<std::string, std::vector<Rule>> known_{};
};

// A goal that is none of the guide's cards, because it has a text or a number for each level: its systems are counted
// all the same.
void count_systems(const Document& document, const Chart& chart, const Plan& plan, const GalaxyFacts& galaxy,
                   const std::function<std::string(const std::string&)>& on_map, InRules& in_rules,
                   std::vector<Point>& out) {
    const int systems = look_around(galaxy).systems;
    for (const Task& task : plan.tasks) {
        Path at = task.card == Card::by_hand ? in_list(document, chart, plan.map, "goals", task.id) : Path{};
        const JsonValue* goal = at.empty() ? nullptr : document.find(at);
        const JsonValue* when = goal != nullptr ? goal->find("when") : nullptr;
        if (when == nullptr) {
            continue;
        }
        at.emplace_back(std::string{"when"});
        std::optional<Path> wrong;
        // What is asked for, and on which levels: each may have a number of its own (#2920).
        std::vector<std::pair<std::int64_t, Words>> asked;
        bool every = true;
        for (std::size_t i = 0; i < all_levels().size(); ++i) {
            const Level& level = all_levels()[i];
            if (!offers(document, level.id)) {
                continue;
            }
            const auto found = too_many_systems(*when, at, systems, i);
            if (!found) {
                every = false;
                continue;
            }
            wrong = wrong ? wrong : found;
            const std::int64_t number =
                number_in(*document.find(*found), *condition_form("owns_systems")->slot("count")).values[i];
            auto same = std::ranges::find(asked, number, &std::pair<std::int64_t, Words>::first);
            if (same == asked.end()) {
                same = asked.insert(asked.end(), {number, Words{}});
            }
            same->second.en += (same->second.en.empty() ? "" : ", ") + level.name.en;
            same->second.de += (same->second.de.empty() ? "" : ", ") + level.name.de;
        }
        if (!wrong) {
            continue;
        }
        const auto numbers = [&](bool german) {
            std::string out_of;
            for (const auto& [number, levels] : asked) {
                out_of += (out_of.empty() ? "" : ", ") + std::to_string(number);
                out_of += every && asked.size() == 1 ? "" : " (" + (german ? levels.de : levels.en) + ")";
            }
            return out_of;
        };
        wrong->emplace_back(std::string{"count"});
        out.push_back({.kind = Advice::Kind::look,
                       .text = {on_map(std::format("Systems you can settle in this galaxy: {}. The goal asks for {}.",
                                                   systems, numbers(false))),
                                on_map(std::format("Besiedelbare Systeme in dieser Galaxie: {}. Das Ziel verlangt {}.",
                                                   systems, numbers(true)))},
                       .station = plan.map,
                       .where = std::move(*wrong)});
        in_rules.tell(out.back());
    }
}

// What the chart and the guide have told already, in better words than the reader's. Everything else is a mistake of
// its own, also at the same station.
struct Told {
    bool start = false;                                     // the story has no beginning
    std::vector<WayRef> ways{};                             // that lead nowhere
    std::set<std::string, std::less<>> no_victory{};        // maps nobody can win
    std::set<std::pair<std::string, std::string>> names{};  // map and place: the name does not fit
    std::set<std::pair<std::string, std::string>> stars{};  // map and place: another one has this star
    std::set<std::pair<std::string, std::string>> late{};   // map and goal: its time is too short
};

// Whether a sentence of the reader says that this member is missing.
bool misses(const campaign::Problem& p, std::string_view member) {
    return p.fault == Fault::none && (p.text.ends_with(std::format("needs \"{}\"", member)) ||
                                      p.text.starts_with(std::format("\"{}\" is missing", member)));
}

bool told_before(const Document& document, const Told& told, const Chart& chart, const Finding& f,
                 const std::string& station, std::string_view words_file) {
    const campaign::Problem& p = f.problem;
    // Whether a way was told that is of this station and fits.
    const auto way = [&](const auto& fits) {
        return std::ranges::any_of(told.ways, [&](const WayRef& ref) {
            const ChartWay* w = ref.station == station ? find_way(chart, ref) : nullptr;
            return w != nullptr && fits(*w);
        });
    };
    const auto around = [&](const ChartWay& w) {  // the mistake lies in this way
        return !w.at.empty() && f.at.size() >= w.at.size() && std::equal(w.at.begin(), w.at.end(), f.at.begin());
    };
    const auto not_there = [](const ChartWay& w) { return w.at.empty(); };
    const auto place = [&](std::size_t value) {
        return std::pair{station, value < p.values.size() ? p.values[value] : std::string{}};
    };
    switch (p.fault) {
        case Fault::none:
            return (misses(p, "start") && told.start) || (misses(p, "links") && way(not_there)) ||
                   (misses(p, "to") && way(around));
        case Fault::list_length: {  // "There are 0 of them": the list of the ways, or of the goals, itself
            const auto* last = f.at.empty() ? nullptr : std::get_if<std::string>(&f.at.back());
            if (last == nullptr) {
                return false;
            }
            // No goal at all: the guide says that nobody can win the map (#3018). Too many of them is not said there.
            const bool no_goal = *last == "goals" && p.values.size() > 1 && p.values[1] == "0";
            return (*last == "links" && way(not_there)) || (no_goal && told.no_victory.contains(station));
        }
        case Fault::no_such_station:
            return station.empty() ? told.start : way(around);
        case Fault::victory_leads_nowhere:
            return way([](const ChartWay& w) { return w.kind == WayKind::won; });
        case Fault::result_leads_nowhere:
            return way([](const ChartWay& w) { return w.kind == WayKind::result; });
        case Fault::no_way_fits:
            return way([](const ChartWay&) { return true; });
        case Fault::nothing_wins:
            return told.no_victory.contains(station);
        case Fault::star_name:  // the guide knows the words of the main language only
            return p.file == words_file && told.names.contains(place(1));
        case Fault::goal_too_late:
            return told.late.contains(place(0));
        case Fault::star_taken:
            return told.stars.contains(place(0)) || told.stars.contains(place(2));
        case Fault::number_out_of_range: {  // the star of a place that the guide offers another one for (#2922)
            const Path at = in_map(f.at);
            const auto* list = at.empty() ? nullptr : std::get_if<std::string>(&at.front());
            if (list == nullptr || *list != "places" || at.size() < 2 || p.values.empty() ||
                p.values.front() != "star") {
                return false;
            }
            const JsonValue* there =
                document.find({f.at.begin(), f.at.begin() + (std::ssize(f.at) - std::ssize(at)) + 2});
            return there != nullptr && told.stars.contains({station, text_in(*there, "id")});
        }
        default:
            return false;
    }
}

// ---- other languages ----

// The language of "text/de.json" when the campaign has it, else "".
std::string language_of_file(const Document& document, std::string_view file) {
    for (const std::string& language : languages_of(document)) {
        if (campaign::text_file_name(language) == file) {
            return language;
        }
    }
    return {};
}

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
    std::set<std::string_view> named;  // there can be thousands, and as many findings
    for (const NamedText& text : texts) {
        named.insert(text.key);
    }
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
            } else if (p.fault == Fault::translation_missing && !named.contains(p.values.front())) {
                missing.push_back({.key = p.values.front()});
            }
        }
        if (!missing.empty()) {
            // Of the whole campaign: SHOW ME leads to the first of them, but no lamp of a station is lit for all.
            out.push_back({.kind = Advice::Kind::look,
                           .text = not_translated_words(missing.size(), language),
                           .where = missing.front().named,
                           .file = campaign::text_file_name(language),
                           .language = language});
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

bool only_in_file(const Document& document, const Plan& plan, const Advice& advice) {
    Path named;
    if (advice.about == Advice::About::title) {
        named = {std::string{kMain}, std::string{"package"}, std::string{"title"}};
    } else if (const auto task = std::ranges::find(plan.tasks, advice.task, &Task::id);
               advice.about == Advice::About::star_name && task != plan.tasks.end()) {
        named = name_named(document, task->place, plan.map);
    }
    const JsonValue* name = named.empty() ? nullptr : document.find(named);
    const JsonValue* words =
        name != nullptr && name->is_string() ? document.find({words_file_of(document), name->string}) : nullptr;
    return words != nullptr && !words->is_string();
}

std::vector<Point> points_of(const Document& document, const Chart& chart, const std::vector<Finding>& found,
                             const std::vector<Plan>& plans, const KnownGalaxy& known, std::string_view naming,
                             const RuleNames& names) {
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
    const std::string words_file = words_file_of(document);
    Told told;
    InRules in_rules{document};
    for (const Point& p : out) {
        told.start = told.start || p.repair == Point::Repair::begin;
        if (p.way && !p.way->station.empty()) {
            told.ways.push_back(*p.way);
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
                           .plan = std::move(again),
                           .where = in_node(chart, plan.map, {std::string{"galaxy"}})});
        }
        for (Advice& advice : galaxy != nullptr ? all_advice(plan, *galaxy) : std::vector<Advice>{}) {
            if (advice.about == Advice::About::title) {
                continue;  // the reader says it of every text
            }
            if (only_in_file(document, plan, advice)) {
                advice.repaired.reset();
                advice.button = {};
            }
            // The place of a goal; when the name of its star is what is wrong, the place with that name.
            const auto task = std::ranges::find(plan.tasks, advice.task, &Task::id);
            const std::string star = task != plan.tasks.end() ? task->place : std::string{};
            Path where = advice.about == Advice::About::star_name
                             ? in_list(document, chart, plan.map, "places", star)
                             : in_list(document, chart, plan.map, "goals", advice.task);
            if (advice.about == Advice::About::victory) {
                told.no_victory.insert(plan.map);
            } else if (advice.about == Advice::About::star_name) {
                told.names.emplace(plan.map, star);
            } else if (advice.about == Advice::About::star) {
                told.stars.emplace(plan.map, star);
            } else if (advice.field == FieldKind::until) {
                told.late.emplace(plan.map, advice.task);
            }
            const bool field = advice.field != FieldKind::none;
            if (field) {
                add_field(where, advice.field);
            }
            out.push_back({.kind = advice.kind,
                           .text = {on_map(advice.text.en), on_map(advice.text.de)},
                           .station = plan.map,
                           .repair = advice.repaired ? Point::Repair::plan : Point::Repair::none,
                           .button = std::move(advice.button),
                           .plan = std::move(advice.repaired),
                           .task = std::move(advice.task),
                           .where = std::move(where)});
            if (field) {
                in_rules.tell(out.back());
            }
        }
        if (galaxy != nullptr) {
            count_systems(document, chart, plan, *galaxy, on_map, in_rules, out);
        }
    }
    std::optional<std::set<std::string>> listed;  // the texts that the table has; read only when it is asked for
    for (const Finding& f : found) {
        if (f.problem.fault == Fault::translation_missing) {
            continue;  // one line for all of them, below
        }
        const std::string station = station_of(document, f);
        const bool blank = only_blank(f.problem);
        const bool typed = blank && station == naming && f.problem.file == words_file;
        if (f.problem.fault == Fault::never_reached || typed ||
            ((!f.problem.warning || f.problem.fault == Fault::goal_too_late) &&
             told_before(document, told, chart, f, station, words_file))) {
            continue;
        }
        Path where = place_of(document, chart, texts, f);
        // Whoever speaks of that star, and in whatever language: the very text loses its blank (#2745).
        const JsonValue* star = blank ? document.find(where) : nullptr;
        if (const std::string name = star != nullptr ? text_in(*star, "name") : std::string{}; !name.empty()) {
            // Two places may share a text.
            if (std::ranges::any_of(out, [&](const Point& p) {
                    return p.repair == Point::Repair::blank && p.file == f.problem.file && p.text_key == name;
                })) {
                continue;
            }
            // The pages of the guide have a button of their own for the star of a goal.
            std::optional<Plan> clean;
            const auto plan = std::ranges::find(plans, station, &Plan::map);
            if (plan != plans.end() && f.problem.file == words_file && f.problem.values.size() > 1 &&
                std::ranges::find(plan->tasks, f.problem.values[1], &Task::place) != plan->tasks.end()) {
                clean = *plan;
                for (Task& t : clean->tasks) {
                    t.name = trimmed(t.name);
                }
            }
            out.push_back(
                {.kind = Advice::Kind::stop,
                 .text = {"The name of a star has a blank at its end.",
                          "Der Name eines Sterns hat ein Leerzeichen am Ende."},
                 .station = station,
                 .repair = Point::Repair::blank,
                 .button = {"Take it off", "Wegnehmen"},
                 .plan = std::move(clean),
                 .where = std::move(where),
                 .file = f.problem.file,
                 .line = f.problem.line,
                 .language = f.problem.file != words_file ? language_of_file(document, f.problem.file) : std::string{},
                 .text_key = name});
            continue;
        }
        Words called = called_text(chart, texts, f.problem);
        if (called.empty()) {
            const auto plan = std::ranges::find(plans, station, &Plan::map);
            called = called_rule(document, station, in_map(f.at), f.problem.fault,
                                 plan != plans.end() ? known(*plan) : nullptr, names);
        }
        const Words text = words_of(chart, f.problem, called);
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
        if ((f.problem.fault == Fault::leader_earlier || f.problem.fault == Fault::leader_brought) &&
            !f.problem.values.empty()) {
            const std::string& number = f.problem.values.front();
            (void)std::from_chars(number.data(), number.data() + number.size(), out.back().leader);
        }
        in_rules.tell(out.back());
        if (f.problem.fault == Fault::language_missing && f.problem.warning && !f.problem.values.empty()) {
            out.back().language = f.problem.values.front();  // the main one is no matter of translating
        } else if (const std::string language = language_of_file(document, f.problem.file);
                   !language.empty() && f.problem.file != words_file) {
            // The words of another language are wrong: the table of all texts has them beside the right ones.
            const JsonValue* named = f.problem.fault == Fault::star_name ? document.find(out.back().where) : nullptr;
            std::string name = named != nullptr                                             ? text_in(*named, "name")
                               : names_a_text(f.problem.fault) && !f.problem.values.empty() ? f.problem.values.front()
                                                                                            : std::string{};
            if (!name.empty() && !listed) {
                listed = keys_of_table(document);
            }
            if (!name.empty() && !listed->contains(name)) {
                name.clear();  // not in the table: the file and its line are told
            }
            out.back().language = name.empty() ? std::string{} : language;
            out.back().text_key = name;
        }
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
