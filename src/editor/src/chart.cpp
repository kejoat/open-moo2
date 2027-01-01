// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/chart.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "json_parts.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/rule_forms.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

// Whether the player may stay after the victory: what the map says itself, else the campaign, else yes.
bool play_on_in(const JsonValue& v, const JsonValue* campaign) {
    const JsonValue* own = v.find("play_on");
    if (own != nullptr && own->is_bool()) {
        return own->boolean;
    }
    return campaign == nullptr || play_on_in(*campaign, nullptr);
}

// Whether something comes along into the map, and whether not everything does.
std::pair<bool, bool> bring_in(const JsonValue& v) {
    const JsonValue* bring = v.find("bring");
    if (bring == nullptr || !bring->is_object() || bring->members.empty()) {
        return {false, false};
    }
    const bool all = std::ranges::all_of(kComesAlong, [&](std::string_view name) {
        const JsonValue* part = bring->find(name);
        return part != nullptr && part->is_object() && part->members.empty();
    });
    const auto parts = std::ranges::count_if(
        bring->members, [](const auto& member) { return member.key != "ships" && member.key != "designs"; });
    return {parts != 0, parts != 0 && (!all || parts != static_cast<int>(kComesAlong.size()))};
}

// Marks what lies behind a map on any way.
void mark_behind_maps(Chart& chart) {
    std::vector<std::string> open;
    const auto follow = [&](const ChartStation& s) {
        open.insert(open.end(), s.more_to.begin(), s.more_to.end());
        for (const ChartWay& w : s.ways) {
            open.push_back(w.to);
        }
    };
    for (const ChartStation& s : chart.stations) {
        if (s.kind == StationKind::map) {
            follow(s);
        }
    }
    while (!open.empty()) {
        const auto at = std::ranges::find(chart.stations, open.back(), &ChartStation::id);
        open.pop_back();
        if (at != chart.stations.end() && !std::exchange(at->behind_map, true)) {
            follow(*at);
        }
    }
}

using Index = std::map<std::string_view, std::size_t>;
Index index_by_id(const Chart& chart) {
    Index out;
    for (std::size_t i = 0; i < chart.stations.size(); ++i) {
        out.emplace(chart.stations[i].id, i);
    }
    return out;
}
// The stations the ways lead to, in their order, by number.
std::vector<std::size_t> targets(const std::vector<ChartWay>& ways, const Index& index,
                                 const std::vector<std::string>& more = {}) {
    std::vector<std::size_t> out;
    const auto take = [&](const std::string& to) {
        if (const auto at = index.find(to); !to.empty() && at != index.end()) {
            out.push_back(at->second);
        }
    };
    for (const ChartWay& w : ways) {
        take(w.to);
    }
    std::ranges::for_each(more, take);
    return out;
}
std::vector<std::size_t> targets(const ChartStation& s, const Index& index) {
    return targets(s.ways, index, s.more_to);
}

Path station_path(std::size_t node) {
    return {std::string{kMain}, std::string{kStations}, node};
}
Path longer(Path path, std::initializer_list<Step> more) {
    path.insert(path.end(), more.begin(), more.end());
    return path;
}

// ---- words ----

Words by_hand_condition() {
    return {"a condition made by hand", "eine Bedingung von Hand"};
}
// The parts of a condition with "and" or "or" between them.
Words joined(const std::vector<Words>& parts, std::string_view en, std::string_view de) {
    Words out;
    for (const Words& w : parts) {
        out.en += (out.en.empty() ? "" : std::string{en}) + w.en;
        out.de += (out.de.empty() ? "" : std::string{de}) + w.de;
    }
    return out;
}
// A condition outside of a map, as far as a person would say it. Deeper groups are told as made by hand.
Words condition_words(const JsonValue& v, int depth = 0) {
    constexpr std::size_t kMostParts = 3;
    for (const auto& [name, en, de] : {std::tuple{"all", " and ", " und "}, std::tuple{"any", " or ", " oder "}}) {
        const std::vector<JsonValue>& list = list_in(v, name);
        if (!list.empty() && list.size() <= kMostParts && depth == 0) {
            std::vector<Words> all;
            for (const JsonValue& part : list) {
                all.push_back(condition_words(part, depth + 1));
            }
            return joined(all, en, de);
        }
    }
    if (const JsonValue* no = v.find("not"); no != nullptr && depth < 2 && text_in(*no, "is") == "flag") {
        const std::string id = shown_id(text_in(*no, "variable"));
        return {std::format("not \"{}\"", id), std::format("nicht \"{}\"", id)};
    }
    const std::string is = text_in(v, "is"), id = shown_id(text_in(v, "variable"));
    if (is == "flag" && only(v, {"is", "variable"})) {
        return {std::format("\"{}\"", id), std::format("\"{}\"", id)};
    }
    if (const auto least = whole_in(v, "at_least");
        is == "counter" && least && only(v, {"is", "variable", "at_least"})) {
        return {std::format("\"{}\" is {} or more", id, *least), std::format("\"{}\" ist {} oder mehr", id, *least)};
    }
    if (is == "difficulty") {
        const std::string level = text_in(v, "level");
        return level == "easy"   ? Words{"the game is easy", "das Spiel leicht ist"}
               : level == "hard" ? Words{"the game is hard", "das Spiel schwer ist"}
                                 : Words{"the game is normal", "das Spiel normal ist"};
    }
    if (is == "chosen" || is == "race_pick") {
        return {"the player began with it", "der Spieler so begonnen hat"};
    }
    return by_hand_condition();
}
Words condition_in(const JsonValue& v, std::string_view name) {
    const JsonValue* c = v.find(name);
    return c != nullptr ? condition_words(*c) : Words{};
}

// ---- reading ----

StationKind kind_of(std::string_view name) {
    return name == "map"        ? StationKind::map
           : name == "sequence" ? StationKind::scene
           : name == "choice"   ? StationKind::choice
           : name == "ending"   ? StationKind::ending
                                : StationKind::unknown;
}

// What reads a chart: the document and the words of its main language.
struct Reader {
    const Document& document;
    const JsonValue* file = document.find({std::string{kMain}});
    std::string words_file = [this] {
        const JsonValue* package = file != nullptr ? file->find("package") : nullptr;
        return package != nullptr ? campaign::text_file_name(text_in(*package, "default_language")) : std::string{};
    }();
    const JsonValue* words = words_file.empty() ? nullptr : document.find({words_file});

    [[nodiscard]] std::string word(const std::string& name) const {
        return words != nullptr && !name.empty() ? text_in(*words, name) : std::string{};
    }
    // The text the member `name` of the part at `part` names.
    [[nodiscard]] ChartText text(const Path& part, const std::string& name) const {
        const JsonValue* v = document.find(part);
        const std::string text = v != nullptr ? text_in(*v, name) : std::string{};
        return words == nullptr || text.empty()
                   ? ChartText{}
                   : ChartText{.at = {words_file, text}, .named = longer(part, {name}), .words = word(text)};
    }
    [[nodiscard]] const JsonValue* node(const ChartStation& station) const {
        return document.find(station_path(station.node));
    }

    // The links of a map or a scene.
    void links(const JsonValue& v, ChartStation& s) const {
        const bool map = s.kind == StationKind::map;
        const std::vector<JsonValue>& list = list_in(v, "links");
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (!list[i].is_object()) {  // by hand, and no way: the reader tells it, and nothing here writes into it
                s.by_hand = true;
                continue;
            }
            const std::string on = text_in(list[i], "on");
            ChartWay w{.only_if = condition_in(list[i], "when"),
                       .to = text_in(list[i], "to"),
                       .at = longer(station_path(s.node), {std::string{"links"}, i})};
            w.kind = !map                        ? WayKind::next
                     : on == "won" || on.empty() ? WayKind::won
                     : on == "lost"              ? WayKind::lost
                                                 : WayKind::result;
            w.name = w.kind == WayKind::result ? shown_id(on) : std::string{};
            s.by_hand = s.by_hand || !only(list[i], {"on", "to"});
            s.ways.push_back(std::move(w));
        }
        // The ways everybody expects: those without a condition.
        const auto expect = [&](WayKind kind, std::size_t place) {
            const auto there = std::ranges::find_if(s.ways, [&](const ChartWay& w) {
                return w.kind == kind && (w.only_if.en.empty() || kind == WayKind::lost);
            });
            if (there != s.ways.end()) {
                return;
            }
            // Behind those with a condition, as the game looks at them.
            for (std::size_t i = 0; i < s.ways.size(); ++i) {
                place = s.ways[i].kind == kind ? i + 1 : place;
            }
            const bool spare = std::ranges::find(s.ways, kind, &ChartWay::kind) != s.ways.end();
            s.ways.insert(s.ways.begin() + static_cast<std::ptrdiff_t>(std::min(place, s.ways.size())),
                          {.kind = kind, .spare = spare});
        };
        if (map) {
            expect(WayKind::won, 0);
            expect(WayKind::lost, s.ways.size());
        } else {
            expect(WayKind::next, s.ways.size());
        }
    }

    void answers(const JsonValue& v, ChartStation& s) const {
        // Only what can be shown: a file may have thousands of answers with one text as long as a book. It stays as it
        // is, and the game's reader says what is too much (#2789).
        constexpr std::size_t kMostShown = 100, kLetters = 300;
        const std::vector<JsonValue>& list = list_in(v, "options");
        s.by_hand = s.by_hand || list.size() > kMostShown;
        for (std::size_t i = 0; i < std::min(list.size(), kMostShown); ++i) {
            if (!list[i].is_object()) {
                s.by_hand = true;
                continue;
            }
            s.by_hand = s.by_hand || !only(list[i], {"id", "text", "to"});
            s.ways.push_back({.kind = WayKind::answer,
                              .name = shortened(word(text_in(list[i], "text")), kLetters),
                              .only_if = condition_in(list[i], "needs"),
                              .to = text_in(list[i], "to"),
                              .at = longer(station_path(s.node), {std::string{"options"}, i})});
        }
        // Where the others lead counts all the same: nobody may be told that nothing leads there.
        std::set<std::string, std::less<>> more;
        for (std::size_t i = kMostShown; i < list.size(); ++i) {
            if (std::string to = text_in(list[i], "to"); !to.empty()) {
                more.insert(std::move(to));
            }
        }
        s.more_to.assign(more.begin(), more.end());
    }

    [[nodiscard]] ChartStation station(const JsonValue& v, std::size_t node) const {
        ChartStation s{.id = text_in(v, "id"), .title = word(text_in(v, "title")), .node = node};
        s.kind = kind_of(text_in(v, "kind"));
        switch (s.kind) {
            case StationKind::map:
                s.by_hand = !read_plan(document, s.id).has_value();
                s.play_on = play_on_in(v, document.find({std::string{kMain}}));
                std::tie(s.brings, s.brings_part) = bring_in(v);
                if (const auto* bring = v.find("bring")) {
                    s.brings_ships = bring->find("ships") != nullptr;
                    const auto* designs = bring->find("designs");
                    s.brings_designs = designs && designs->is_bool() && designs->boolean;
                }
                for (const JsonValue& n : list_in(v, "reserved_leaders")) {
                    if (n.is_integer() && n.integer >= 0 && n.integer <= kMostLeader) {
                        s.reserved_leaders.push_back(static_cast<int>(n.integer));
                    }
                }
                if (const JsonValue* const medals = v.find("medals")) {
                    s.silver_turns = award_number(medals->find("silver_turns"));
                    s.gold_turns = award_number(medals->find("gold_turns"));
                }
                s.own_lines = own_lines_in(v, s.kind);
                links(v, s);
                break;
            case StationKind::scene: {
                const std::vector<JsonValue>& steps = list_in(v, "steps");
                s.pages = steps.size();
                s.by_hand = !only(v, {"id", "kind", "title", "at", "steps", "links"}) ||
                            !std::ranges::all_of(steps, [](const JsonValue& step) {
                                return only(step, {"show", "text"}) && text_in(step, "show") == "text";
                            });
                links(v, s);
                break;
            }
            case StationKind::choice:
                s.by_hand = !only(v, {"id", "kind", "title", "at", "text", "options"});
                answers(v, s);
                break;
            case StationKind::ending: {
                const std::vector<JsonValue>& pages = list_in(v, "epilogue");
                s.pages = pages.size();
                s.victory = text_in(v, "result") != "defeat";
                s.points = award_number(v.find("points"));
                s.own_lines = own_lines_in(v, s.kind);
                s.by_hand = !only(v, {"id", "kind", "title", "at", "result", "points", "epilogue", "card_lines"}) ||
                            !std::ranges::all_of(pages, [](const JsonValue& page) { return only(page, {"text"}); });
                break;
            }
            case StationKind::unknown:
                s.by_hand = true;
                break;
        }
        return s;
    }
};

// Where the file puts the stations; empty when one has no place or two share one.
std::vector<Cell> cells_of_file(const Chart& chart, const std::vector<JsonValue>& nodes) {
    std::vector<Cell> out;
    std::set<Cell> taken;
    for (const ChartStation& s : chart.stations) {
        constexpr std::int64_t kFarthest = 1000;  // as the game's reader has it
        const std::vector<JsonValue>& at = list_in(nodes[s.node], "at");
        const bool good = at.size() == 2 && std::ranges::all_of(at, [](const JsonValue& n) {
                              return n.is_integer() && n.integer >= -kFarthest && n.integer <= kFarthest;
                          });
        if (!good) {
            return {};
        }
        const Cell cell{static_cast<int>(at[0].integer), static_cast<int>(at[1].integer)};
        if (!taken.insert(cell).second) {
            return {};
        }
        out.push_back(cell);
    }
    return out;
}

// By station how many steps the longest way to it has; one that lies on a circle counts the first time only.
std::vector<int> depths(const Chart& chart, const std::vector<std::vector<std::size_t>>& next) {
    std::vector<int> open(chart.stations.size(), 0), depth(chart.stations.size(), 0);
    for (const std::vector<std::size_t>& to : next) {
        for (const std::size_t t : to) {
            ++open[t];
        }
    }
    std::vector<std::size_t> free;
    std::vector<bool> done(chart.stations.size(), false), listed(chart.stations.size(), false);
    const auto list = [&](std::size_t i) {
        if (!listed[i]) {
            listed[i] = true;
            free.push_back(i);
        }
    };
    for (std::size_t i = 0; i < open.size(); ++i) {
        if (open[i] == 0) {
            list(i);
        }
    }
    for (std::size_t from = 0, circle = 0;; ++from) {
        if (from == free.size()) {  // only circles are left: one of them is opened
            while (circle < listed.size() && listed[circle]) {
                ++circle;
            }
            if (circle == listed.size()) {
                break;
            }
            list(circle);
        }
        const std::size_t at = free[from];
        done[at] = true;
        for (const std::size_t t : next[at]) {
            if (!done[t]) {
                depth[t] = std::max(depth[t], depth[at] + 1);
                if (--open[t] == 0) {
                    list(t);
                }
            }
        }
    }
    return depth;
}

}  // namespace

const ChartStation* Chart::find(std::string_view id) const noexcept {
    const auto at = std::ranges::find(stations, id, &ChartStation::id);
    return at != stations.end() ? &*at : nullptr;
}

const ChartWay* find_way(const Chart& chart, const WayRef& ref) noexcept {
    const ChartStation* s = ref.station.empty() ? nullptr : chart.find(ref.station);
    if (!ref.station.empty() && s == nullptr) {
        return nullptr;
    }
    const std::vector<ChartWay>& ways = s != nullptr ? s->ways : chart.start;
    return ref.way < ways.size() ? &ways[ref.way] : nullptr;
}

Chart read_chart(const Document& document) {
    Chart out;
    const Reader read{document};
    if (read.file == nullptr) {
        return out;
    }
    const std::vector<JsonValue>& nodes = list_in(*read.file, kStations);
    std::set<std::string, std::less<>> ids;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        ChartStation s = read.station(nodes[i], i);
        if (!s.id.empty() && ids.insert(s.id).second) {
            out.maps += s.kind == StationKind::map ? std::size_t{1} : std::size_t{0};
            out.stations.push_back(std::move(s));
        }
    }
    const Path start{std::string{kMain}, std::string{"start"}};
    if (const JsonValue* s = read.file->find("start"); s != nullptr && s->is_array()) {
        for (std::size_t i = 0; i < s->items.size(); ++i) {
            if (!s->items[i].is_object()) {
                continue;
            }
            out.start.push_back({.kind = WayKind::start,
                                 .only_if = condition_in(s->items[i], "when"),
                                 .to = text_in(s->items[i], "to"),
                                 .at = longer(start, {i})});
        }
        out.by_hand = true;
    } else {
        out.start.push_back({.kind = WayKind::start, .to = text_in(*read.file, "start"), .at = start});
    }
    // A name no station has leads nowhere.
    const auto clean = [&](std::vector<ChartWay>& ways) {
        for (ChartWay& w : ways) {
            w.to = ids.contains(w.to) ? w.to : std::string{};
        }
    };
    clean(out.start);
    for (ChartStation& s : out.stations) {
        clean(s.ways);
    }
    mark_behind_maps(out);
    out.play_on = play_on_in(*read.file, nullptr);
    out.ranks = read.file->find("ranks") != nullptr;
    const JsonValue* player = read.file->find("player");
    out.by_hand =
        out.by_hand || read.file->find("script") != nullptr || player == nullptr || !whole_in(*player, "race");
    std::vector<Cell> cells = cells_of_file(out, nodes);
    if (cells.empty()) {
        cells = arranged_cells(out);
    }
    for (std::size_t i = 0; i < out.stations.size(); ++i) {
        out.stations[i].cell = cells[i];
    }
    return out;
}

std::vector<WayRef> ways_to(const Chart& chart, std::string_view station) {
    std::vector<WayRef> out;
    const auto look = [&](const std::string& id, const std::vector<ChartWay>& ways) {
        for (std::size_t w = 0; w < ways.size(); ++w) {
            if (ways[w].to == station) {
                out.push_back({id, w});
            }
        }
    };
    look({}, chart.start);
    for (const ChartStation& s : chart.stations) {
        look(s.id, s.ways);
    }
    return out;
}

namespace {

// Everything the story can come to from these stations, themselves among them.
std::vector<bool> reached_from(const Chart& chart, const Index& index, std::vector<std::size_t> todo) {
    std::vector<bool> seen(chart.stations.size(), false);
    while (!todo.empty()) {
        const std::size_t at = todo.back();
        todo.pop_back();
        if (seen[at]) {
            continue;
        }
        seen[at] = true;
        std::ranges::copy(targets(chart.stations[at], index), std::back_inserter(todo));
    }
    return seen;
}

}  // namespace

std::vector<bool> reached(const Chart& chart) {
    const Index index = index_by_id(chart);
    return reached_from(chart, index, targets(chart.start, index));
}

std::optional<Words> why_not(const Chart& chart, const WayRef& way, std::string_view to) {
    const Index index = index_by_id(chart);
    const auto from = index.find(way.station), at = index.find(to);
    if (at == index.end()) {
        return Words{"There is no such station.", "Diese Station gibt es nicht."};
    }
    if (from == index.end()) {
        return std::nullopt;  // the start leads anywhere
    }
    if (from == at) {
        return Words{"A station cannot lead to itself.", "Eine Station kann nicht zu sich selbst führen."};
    }
    if (reached_from(chart, index, {at->second})[from->second]) {
        return Words{"That would be a circle: the story comes from there.",
                     "Das wäre ein Kreis: Von dort kommt die Geschichte."};
    }
    return std::nullopt;
}

std::set<std::string, std::less<>> before(const Chart& chart, std::string_view station) {
    std::set<std::string, std::less<>> out;
    if (chart.find(station) == nullptr) {
        return out;
    }
    const Index index = index_by_id(chart);
    std::vector<std::vector<std::size_t>> from(chart.stations.size());
    for (std::size_t i = 0; i < chart.stations.size(); ++i) {
        for (const std::size_t to : targets(chart.stations[i], index)) {
            from[to].push_back(i);
        }
    }
    std::vector<std::size_t> todo{index.at(station)};
    while (!todo.empty()) {
        const std::size_t at = todo.back();
        todo.pop_back();
        if (out.insert(chart.stations[at].id).second) {
            todo.insert(todo.end(), from[at].begin(), from[at].end());
        }
    }
    return out;
}

std::vector<std::size_t> in_order(const Chart& chart) {
    std::vector<std::size_t> out(chart.stations.size());
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = i;
    }
    const std::vector<Cell> cells = cells_in_one_line(chart);
    std::ranges::stable_sort(out, {}, [&](std::size_t i) { return cells[i]; });
    return out;
}

std::vector<Cell> cells_in_one_line(const Chart& chart) {
    const Index index = index_by_id(chart);
    std::vector<std::vector<std::size_t>> next;
    for (const ChartStation& s : chart.stations) {
        next.push_back(targets(s, index));
    }
    const std::vector<int> depth = depths(chart, next);
    std::vector<Cell> out(chart.stations.size());
    std::vector<bool> placed(chart.stations.size(), false);
    std::set<Cell> taken;
    int lowest = -1;
    // The main way goes straight on, the others below it; what nobody gets to stands under everything else.
    const auto place_from = [&](std::size_t first, int row) {
        std::vector<std::pair<std::size_t, int>> todo{{first, row}};
        while (!todo.empty()) {
            const auto [at, wanted] = todo.back();
            todo.pop_back();
            if (placed[at]) {
                continue;
            }
            placed[at] = true;
            Cell cell{depth[at], wanted};
            while (!taken.insert(cell).second) {
                ++cell.row;
            }
            out[at] = cell;
            lowest = std::max(lowest, cell.row);
            for (std::size_t i = next[at].size(); i-- > 0;) {
                todo.emplace_back(next[at][i], cell.row + static_cast<int>(i));
            }
        }
    };
    for (const std::size_t first : targets(chart.start, index)) {
        place_from(first, 0);
    }
    for (std::size_t i = 0; i < placed.size(); ++i) {
        if (!placed[i]) {
            place_from(i, lowest + 1);
        }
    }
    return out;
}

std::vector<Cell> arranged_cells(const Chart& chart) {
    std::vector<Cell> out = cells_in_one_line(chart);
    constexpr std::size_t kFew = 15;  // stations
    const int columns = chart.stations.size() <= kFew ? 5 : 8;
    // What nobody gets to stands below all the rest and is no part of these lines.
    const std::vector<bool> on_way = reached(chart);
    std::map<int, std::pair<int, int>> rows;  // of each part of the story: its first and last row
    int last = -1;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (on_way[i]) {
            const auto [at, fresh] = rows.emplace(out[i].column / columns, std::pair{out[i].row, out[i].row});
            at->second = {std::min(at->second.first, out[i].row), std::max(at->second.second, out[i].row)};
            last = std::max(last, out[i].row);
        }
    }
    std::map<int, int> top;
    int next = 0;
    for (const auto& [part, range] : rows) {
        top[part] = next;
        next += range.second - range.first + 1;
    }
    std::set<Cell> taken;
    for (std::size_t i = 0; i < out.size(); ++i) {
        Cell& c = out[i];
        const int part = c.column / columns;
        c = on_way[i] ? Cell{c.column % columns, top[part] + c.row - rows[part].first}
                      : Cell{c.column % columns, next + c.row - last - 1};
        while (!taken.insert(c).second) {
            ++c.row;
        }
    }
    return out;
}

ChartText title_of(const Document& document, const ChartStation& station) {
    return Reader{document}.text(station_path(station.node), "title");
}

ChartText page_of(const Document& document, const ChartStation& station, std::size_t number) {
    const Reader read{document};
    if (station.kind == StationKind::choice) {
        return read.text(station_path(station.node), "text");
    }
    if (number >= station.pages) {
        return {};
    }
    const Path at = longer(station_path(station.node),
                           {std::string{station.kind == StationKind::scene ? "steps" : "epilogue"}, number});
    ChartText out = read.text(at, "text");
    const JsonValue* page = document.find(at);
    out.only_if = page != nullptr ? condition_in(*page, "when") : Words{};
    return out;
}

ChartText answer_of(const Document& document, const ChartStation& station, std::size_t number) {
    if (number >= station.ways.size() || station.ways[number].kind != WayKind::answer) {
        return {};
    }
    return Reader{document}.text(station.ways[number].at, "text");
}

Words kind_words(StationKind kind) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kWords{
        {{"map", "Karte"}, {"scene", "Szene"}, {"choice", "Entscheidung"}, {"ending", "Ende"}, {"part", "Teil"}}};
    const auto& [en, de] = kWords[static_cast<std::size_t>(kind)];
    return {std::string{en}, std::string{de}};
}

}  // namespace openmoo2::editor
