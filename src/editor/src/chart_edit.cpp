// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/chart_edit.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

Path node_path(std::size_t node, std::initializer_list<Step> more = {}) {
    Path out{std::string{kMain}, std::string{kStations}, node};
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
JsonValue cell_value(Cell cell) {
    return list_of({number_value(cell.column), number_value(cell.row)});
}
ChartResult refuse(std::string_view en, std::string_view de) {
    return Unexpected<Words>{Words{std::string{en}, std::string{de}}};
}
ChartResult no_words() {
    return refuse("The texts of this campaign are missing.", "Die Texte dieser Kampagne fehlen.");
}
ChartResult not_there() {
    return refuse("There is no such station.", "Diese Station gibt es nicht.");
}

// The name of every text below a value; `use` also gets whether a guide shows it.
template <class F>
void each_text(const JsonValue& v, F&& use, bool guide = false) {
    for (const JsonValue& item : v.items) {
        each_text(item, use, guide);
    }
    for (const JsonMember& m : v.members) {
        if (!m.value.is_string()) {
            each_text(m.value, use, guide || m.key == "guide");
        } else if (names_text(v, m.key)) {
            use(m.value.string, guide);
        }
    }
}
// Gives texts of a part other names.
void rename_texts(JsonValue& v, const std::vector<std::pair<std::string, std::string>>& names) {
    for (JsonValue& item : v.items) {
        rename_texts(item, names);
    }
    for (JsonMember& m : v.members) {
        if (!m.value.is_string()) {
            rename_texts(m.value, names);
        } else if (names_text(m.key)) {
            const auto at = std::ranges::find(names, m.value.string, &std::pair<std::string, std::string>::first);
            m.value.string = at != names.end() ? at->second : m.value.string;
        }
    }
}

std::string_view name_in_file(StationKind kind) {
    constexpr std::array<std::string_view, 5> kNames{"map", "sequence", "choice", "ending", ""};
    return kNames[static_cast<std::size_t>(kind)];
}

}  // namespace

// ---- the program's own words ----

Words own_station_title(const Chart& chart, StationKind kind) {
    Words base = kind_words(kind);
    base.en.front() = static_cast<char>(base.en.front() - 'a' + 'A');
    // Counted on until no station is called so: messages name the stations by their titles.
    for (auto n = std::ranges::count(chart.stations, kind, &ChartStation::kind) + 1;; ++n) {
        const Words out = n == 1 ? base : Words{std::format("{} {}", base.en, n), std::format("{} {}", base.de, n)};
        if (std::ranges::none_of(chart.stations,
                                 [&](const ChartStation& s) { return s.title == out.en || s.title == out.de; })) {
            return out;
        }
    }
}
Words own_page(StationKind kind, bool victory) {
    if (kind == StationKind::scene) {
        return {"Days go by, and the stars keep their secret.", "Tage vergehen, und die Sterne hüten ihr Geheimnis."};
    }
    return victory ? Words{"The stars are ours. This is how the story ends.",
                           "Die Sterne gehören uns. So endet die Geschichte."}
                   : Words{"It is over. Others will tell what has happened here.",
                           "Es ist vorbei. Andere werden erzählen, was hier geschehen ist."};
}
Words own_question() {
    return {"What do we do now?", "Was tun wir jetzt?"};
}
Words own_answer(std::size_t number) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, kMostAnswers> kAnswers{
        {{"We go on.", "Wir machen weiter."},
         {"We take another way.", "Wir gehen einen anderen Weg."},
         {"We wait.", "Wir warten ab."},
         {"We ask for help.", "Wir bitten um Hilfe."},
         {"We turn back.", "Wir kehren um."},
         {"We say nothing.", "Wir schweigen."}}};
    const auto& [en, de] = kAnswers[std::min(number, kAnswers.size() - 1)];
    return {std::string{en}, std::string{de}};
}

// ---- the texts ----

std::string ChartEdit::words_file() const {
    return words_file_of(document_);
}
bool ChartEdit::has_words() const {
    return !words_file().empty() && document_.find({words_file()}) != nullptr;
}
bool ChartEdit::german() const {
    const JsonValue* package = document_.find({std::string{kMain}, std::string{"package"}});
    return package != nullptr && text_in(*package, "default_language") == "de";
}
// A name no text of the campaign has.
std::string ChartEdit::free_text(const std::string& name) const {
    std::string out = name;
    for (int n = 2; has_text(document_, out); ++n) {  // a leftover of another language would be shown there
        out = std::format("{}.{}", name, n);
    }
    return out;
}
void ChartEdit::put_text(std::vector<Command>& out, const std::string& name, std::string_view words) const {
    out.push_back(set_value({words_file(), name}, text_value(words)));
}

// Takes away the texts of a part that goes, in every language, unless somebody else shows them, too. A script may name
// any text, so with one all of them stay.
void ChartEdit::erase_texts(std::vector<Command>& out, const JsonValue& gone, const Path& at) const {
    const JsonValue* file = document_.find({std::string{kMain}});
    if (file == nullptr || has_script(document_)) {
        return;
    }
    std::set<std::string, std::less<>> names;
    each_text(gone, [&](const std::string& s, bool /*guide*/) { names.insert(s); });
    // What the rest of the file shows: everything without this part.
    const auto keep = [&](const std::string& s, bool guide) {
        names.erase(s);
        if (guide) {  // and the second text of the page
            names.erase(s + std::string{campaign::kLightText});
        }
    };
    const auto look = [&](const auto& self, const JsonValue& v, Path& here, bool guide) -> void {
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            here.emplace_back(i);
            if (here != at) {
                self(self, v.items[i], here, guide);
            }
            here.pop_back();
        }
        for (const JsonMember& m : v.members) {
            here.emplace_back(m.key);
            if (here != at) {
                if (!m.value.is_string()) {
                    self(self, m.value, here, guide || m.key == "guide");
                } else if (names_text(v, m.key)) {
                    keep(m.value.string, guide);
                }
            }
            here.pop_back();
        }
    };
    Path here{std::string{kMain}};
    look(look, *file, here, false);
    for (const std::string& name : names) {
        erase_text(document_, name, out);
    }
}

// ---- ways ----

// One way gets another target. A link that ends is taken out, so whoever turns several of a station begins with the
// last one.
void ChartEdit::turn(std::vector<Command>& out, const WayRef& ref, std::string_view to) const {
    const ChartWay& way = *find_way(chart_, ref);
    const auto list_of_links = [&] { return node_path(chart_.find(ref.station)->node, {std::string{"links"}}); };
    const auto links = [&] {
        const JsonValue* list = document_.find(list_of_links());
        return list != nullptr ? list->items.size() : std::size_t{0};
    };
    if (way.at.empty()) {  // one everybody expects, but the file does not have it yet
        if (to.empty()) {
            return;
        }
        std::vector<Member> link;
        if (way.kind != WayKind::next) {
            link.emplace_back("on", text_value(way.kind == WayKind::won ? "won" : "lost"));
        }
        link.emplace_back("to", text_value(to));
        Path at = list_of_links();
        if (const std::size_t count = links(); count == 0) {
            out.push_back(set_value(std::move(at), list_of({object_of(std::move(link))})));
        } else {
            // A victory first, as everybody writes it; behind links with a condition, for the first that fits is
            // taken; what a scene does without a condition stands last.
            at.emplace_back(way.kind == WayKind::won && !way.spare ? std::size_t{0} : count);
            out.push_back(insert_value(std::move(at), object_of(std::move(link))));
        }
        return;
    }
    Path target = way.at;
    const JsonValue* there = document_.find(way.at);  // null: the file has no start
    if (way.kind != WayKind::start || (there != nullptr && there->is_object())) {
        target.emplace_back(std::string{"to"});
    }
    if (!to.empty()) {
        out.push_back(set_value(std::move(target), text_value(to)));
    } else if (way.kind == WayKind::answer) {
        if (document_.find(target) != nullptr) {
            out.push_back(erase_value(std::move(target)));  // the answer stays, and it is told that it leads nowhere
        }
    } else if (way.kind != WayKind::start) {
        // The file has no empty list of links.
        const Path list = list_of_links();
        const auto gone = std::ranges::count_if(out, [&](const Command& c) {
            return c.kind == Command::Kind::erase && c.at.size() == list.size() + 1 &&
                   std::equal(list.begin(), list.end(), c.at.begin());
        });
        out.push_back(erase_value(links() == static_cast<std::size_t>(gone) + 1 ? list : way.at));
    }
}

ChartResult ChartEdit::lead(const WayRef& way, std::string_view to) const {
    const ChartWay* w = find_way(chart_, way);
    if (w == nullptr) {
        return not_there();
    }
    if (to.empty() && w->kind == WayKind::start) {
        return refuse("The story has to begin somewhere.", "Irgendwo muss die Geschichte beginnen.");
    }
    if (!to.empty()) {
        if (auto why = why_not(chart_, way, to)) {
            return Unexpected<Words>{std::move(*why)};
        }
    }
    ChartChange out{.chosen = way.station};
    if (w->to != to || (to.empty() && w->broken())) {
        turn(out.commands, way, to);
    }
    return out;
}

// ---- places ----

void ChartEdit::put_cells(std::vector<Command>& out, const std::vector<Cell>& cells) const {
    for (std::size_t i = 0; i < chart_.stations.size(); ++i) {
        const std::size_t node = chart_.stations[i].node;
        Path at = node_path(node, {std::string{"at"}});
        const JsonValue value = cell_value(cells[i]);
        const JsonValue* now = document_.find(at);
        if (now == nullptr) {
            constexpr std::size_t kBehindTitle = 3;
            out.push_back(insert_value(std::move(at), value, kBehindTitle));
        } else if (!same_json(*now, value)) {
            out.push_back(set_value(std::move(at), value));
        }
    }
}

void ChartEdit::push(std::string_view station, std::vector<Cell>& cells) const {
    const std::vector<ChartStation>& all = chart_.stations;
    const auto number = [&](std::string_view id) {
        return static_cast<std::size_t>(std::ranges::find(all, id, &ChartStation::id) - all.begin());
    };
    std::vector<bool> moved(all.size(), false);
    std::vector<std::size_t> todo{number(station)};
    while (!todo.empty()) {
        const std::size_t at = todo.back();
        todo.pop_back();
        if (at >= all.size() || moved[at]) {
            continue;
        }
        moved[at] = true;
        ++cells[at].column;
        for (const ChartWay& w : all[at].ways) {
            if (const std::size_t to = number(w.to); to < all.size() && all[to].cell.column > all[at].cell.column) {
                todo.push_back(to);
            }
        }
        for (std::size_t i = 0; i < all.size(); ++i) {  // whoever stands there now
            if (i != at && !moved[i] && cells[i] == cells[at]) {
                todo.push_back(i);
            }
        }
    }
}

Cell ChartEdit::room_for(const WayRef& way, std::string_view target, std::vector<Cell>& cells) const {
    const ChartStation* from = way.station.empty() ? nullptr : chart_.find(way.station);
    const ChartStation* to = target.empty() ? nullptr : chart_.find(target);
    // The start stands before the first station.
    const Cell source = from != nullptr ? from->cell
                        : to != nullptr ? Cell{to->cell.column - 1, to->cell.row}
                                        : Cell{-1, 0};
    Cell out{source.column + 1, source.row};
    const bool straight = way.way == 0 && to != nullptr && to->cell.column > source.column;
    out.row = straight ? to->cell.row : source.row + (way.way > 0 ? 1 : 0);
    if (to != nullptr && to->cell.column == out.column) {
        push(target, cells);
    }
    while (std::ranges::find(cells, out) != cells.end()) {
        ++out.row;
    }
    return out;
}

ChartResult ChartEdit::move(std::string_view station, Cell cell) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr) {
        return not_there();
    }
    constexpr int kFarthest = 999;
    cell = {std::clamp(cell.column, -kFarthest, kFarthest), std::clamp(cell.row, -kFarthest, kFarthest)};
    std::vector<Cell> cells;
    for (const ChartStation& other : chart_.stations) {
        cells.push_back(&other == s ? cell : other.cell == cell ? s->cell : other.cell);
    }
    ChartChange out{.chosen = s->id};
    if (s->cell != cell) {
        put_cells(out.commands, cells);
    }
    return out;
}

ChartResult ChartEdit::arrange() const {
    ChartChange out;
    put_cells(out.commands, arranged_cells(chart_));
    return out;
}

// ---- stations ----

Expected<WayRef, Words> ChartEdit::way_for(StationKind kind, std::string_view station) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr) {
        return WayRef{};  // before everything else
    }
    const auto choose = [&](std::size_t way) { return WayRef{s->id, way}; };
    for (std::size_t i = 0; i < s->ways.size(); ++i) {
        if (s->ways[i].open()) {
            return choose(i);
        }
    }
    if (s->kind == StationKind::choice) {
        // An answer that leads where one before it leads makes nobody homeless.
        for (std::size_t i = s->ways.size(); i-- > 1;) {
            const auto before = s->ways.begin() + static_cast<std::ptrdiff_t>(i);
            if (std::ranges::find(s->ways.begin(), before, s->ways[i].to, &ChartWay::to) != before) {
                return choose(i);
            }
        }
    }
    if (kind != StationKind::ending && !s->ways.empty()) {
        return choose(0);
    }
    if (const auto spare = std::ranges::find(s->ways, true, &ChartWay::spare); spare != s->ways.end()) {
        return choose(static_cast<std::size_t>(spare - s->ways.begin()));
    }
    const auto lost =
        std::ranges::find_if(s->ways, [](const ChartWay& w) { return w.kind == WayKind::lost && w.to.empty(); });
    if (lost != s->ways.end()) {
        return choose(static_cast<std::size_t>(lost - s->ways.begin()));
    }
    return Unexpected<Words>{Words{"Every way from here leads somewhere already. Choose one of them first.",
                                   "Jeder Weg von hier führt schon irgendwohin. Wähle zuerst einen davon."}};
}

ChartEdit::Sides ChartEdit::comes_from(const WayRef& way) const {
    Sides out;
    std::vector<WayRef> todo{way};
    std::set<std::string, std::less<>> seen;
    for (std::size_t i = 0; i < todo.size(); ++i) {
        const WayRef ref = todo[i];
        const ChartWay* w = find_way(chart_, ref);
        const ChartStation* s = chart_.find(ref.station);
        if (w == nullptr || s == nullptr) {
            out.other = true;
        } else if (s->kind == StationKind::map) {
            (w->kind == WayKind::won ? out.good : w->kind == WayKind::lost ? out.bad : out.other) = true;
        } else if (seen.insert(s->id).second) {
            const std::vector<WayRef> before = ways_to(chart_, s->id);
            out.other = out.other || before.empty();
            todo.insert(todo.end(), before.begin(), before.end());
        }
    }
    return out;
}

ChartEdit::Sides ChartEdit::goes_to(std::string_view station) const {
    Sides out;
    std::vector<std::string> todo{std::string{station}};
    std::set<std::string, std::less<>> seen;
    for (std::size_t i = 0; i < todo.size(); ++i) {
        const ChartStation* s = chart_.find(todo[i]);
        if (s == nullptr || s->kind == StationKind::map || s->kind == StationKind::unknown) {
            out.other = true;
        } else if (s->kind == StationKind::ending) {
            (s->victory ? out.good : out.bad) = true;
        } else if (seen.insert(s->id).second) {
            for (const ChartWay& w : s->ways) {
                if (!w.spare) {
                    todo.push_back(w.to);
                }
            }
        }
    }
    return out;
}

bool ChartEdit::fits(const Sides& from, std::string_view to) const {
    const Sides behind = goes_to(to);
    return !(from.good && behind.only_bad()) && !(from.bad && behind.only_good());
}

std::string ChartEdit::without(const WayRef& way, const ChartStation& gone) const {
    const Sides from = comes_from(way);
    const bool after_defeat = gone.kind == StationKind::map && from.only_bad();
    // Its main way first: one without a condition, and no other result of a map.
    std::vector<const ChartWay*> ways;
    for (const ChartWay& w : gone.ways) {
        if (!w.to.empty() && (w.kind == WayKind::lost) == after_defeat) {
            ways.push_back(&w);
        }
    }
    std::ranges::stable_partition(
        ways, [](const ChartWay* w) { return w->kind != WayKind::result && w->only_if.en.empty(); });
    const auto good = std::ranges::find_if(ways, [&](const ChartWay* w) { return fits(from, w->to); });
    if (good != ways.end()) {
        return (*good)->to;
    }
    // Through a scene or a choice the author has led it there already.
    return ways.empty() || fits(from, gone.id) ? std::string{} : ways.front()->to;
}

bool ChartEdit::stays_open(const WayRef& way, const ChartStation& gone) const {
    const ChartStation* s = chart_.find(way.station);
    const ChartWay* w = find_way(chart_, way);
    if (s == nullptr || w == nullptr || w->at.empty() || (w->kind != WayKind::next && w->kind != WayKind::won)) {
        return false;
    }
    Sides left;
    for (std::size_t i = 0; i < s->ways.size(); ++i) {
        const ChartWay& other = s->ways[i];
        if (other.kind != w->kind || other.spare) {
            continue;
        }
        const std::string to = other.to == gone.id ? without({s->id, i}, gone) : other.to;
        if (!to.empty()) {
            const Sides behind = goes_to(to);
            left = {left.good || behind.good, left.bad || behind.bad, left.other || behind.other};
        }
    }
    const Sides from = comes_from(way);
    // Where the author has led it there already, nothing is lost with the way: each side for itself, for the story can
    // come here from both.
    const Sides was = goes_to(gone.id);
    return (from.good && left.only_bad() && !was.only_bad()) || (from.bad && left.only_good() && !was.only_good());
}

ChartResult ChartEdit::add_at(StationKind kind, const std::vector<WayRef>& ways, const std::string& target, Cell cell,
                              std::vector<Cell> cells, const Document* map) const {
    const JsonValue* nodes = document_.find({std::string{kMain}, std::string{kStations}});
    if (nodes == nullptr || !nodes->is_array()) {
        return refuse("This campaign has no place for stations: it was made by hand, and something is missing in it.",
                      "In dieser Kampagne ist kein Platz für Stationen: Sie wurde von Hand gemacht, und etwas fehlt "
                      "darin.");
    }
    if (nodes->items.size() >= campaign::kMaxStations) {  // also those the chart leaves out, as two with one id
        return refuse("A campaign has at most 200 stations.", "Eine Kampagne hat höchstens 200 Stationen.");
    }
    if (!has_words()) {
        return no_words();
    }
    const bool in_german = german();
    const auto say = [&](const Words& w) -> const std::string& { return in_german ? w.de : w.en; };
    ChartChange out;
    const Ids taken = ids_of(document_, IdKind::station);
    const bool sad =
        !ways.empty() && std::ranges::all_of(ways, [&](const WayRef& w) { return comes_from(w).only_bad(); });
    const std::string id = id_from(kind_words(kind).en, taken);
    out.chosen = id;
    std::string title = free_text(id + ".title");
    put_text(out.commands, title, say(own_station_title(chart_, kind)));

    JsonValue node;
    if (kind == StationKind::map) {
        // The map of the other campaign, with names of texts that are free here.
        const JsonValue* made = map != nullptr ? map->find(node_path(0)) : nullptr;
        const JsonValue* words = map != nullptr ? map->find({words_file()}) : nullptr;
        if (made == nullptr || words == nullptr) {
            return refuse("The map could not be made.", "Die Karte ließ sich nicht anlegen.");
        }
        node = *made;
        std::set<std::string, std::less<>> shown;
        each_text(node, [&](const std::string& s, bool /*guide*/) { shown.insert(s); });
        std::vector<std::pair<std::string, std::string>> names{{text_in(node, "title"), title}};
        for (const JsonMember& m : words->members) {
            if (m.key != names.front().first && shown.contains(m.key)) {
                const std::size_t dot = m.key.starts_with("map.") ? m.key.find('.') + 1 : 0;
                names.emplace_back(m.key, free_text(std::format("{}.{}", id, m.key.substr(dot))));
                put_text(out.commands, names.back().second, m.value.string);
            }
        }
        rename_texts(node, names);
        for (JsonMember& m : node.members) {
            m.value = m.key == "id" ? text_value(id) : std::move(m.value);
        }
        std::erase_if(node.members, [](const JsonMember& m) { return m.key == "links"; });
    } else {
        node =
            object_of({{"id", text_value(id)}, {"kind", text_value(name_in_file(kind))}, {"title", text_value(title)}});
    }
    node.members.insert(node.members.begin() + 3, {std::string{"at"}, cell_value(cell)});
    const auto put = [&](std::string_view name, JsonValue value) {
        node.members.push_back({std::string{name}, std::move(value)});
    };
    const std::string text = free_text(id + ".text");
    switch (kind) {
        case StationKind::map:
            if (!target.empty()) {
                // Before the end of a defeat: that is where losing this map leads, and the victory is still open.
                const std::string_view on = fits({.good = true}, target) ? "won" : "lost";
                put("links", list_of({object_of({{"on", text_value(on)}, {"to", text_value(target)}})}));
            }
            break;
        case StationKind::scene:
            put_text(out.commands, text, say(own_page(kind, true)));
            put("steps", list_of({object_of({{"show", text_value("text")}, {"text", text_value(text)}})}));
            if (!target.empty()) {
                put("links", list_of({object_of({{"to", text_value(target)}})}));
            }
            break;
        case StationKind::choice: {
            put_text(out.commands, text, say(own_question()));
            put("text", text_value(text));
            std::vector<JsonValue> options;
            for (std::size_t i = 0; i < kFewestAnswers; ++i) {
                const std::string option = std::format("answer_{}", i + 1);
                const std::string name = free_text(std::format("{}.{}", id, option));
                put_text(out.commands, name, say(own_answer(i)));
                options.push_back(object_of({{"id", text_value(option)}, {"text", text_value(name)}}));
                if (!target.empty()) {
                    options.back().members.push_back({"to", text_value(target)});
                }
            }
            put("options", list_of(std::move(options)));
            break;
        }
        case StationKind::ending:
            put_text(out.commands, text, say(own_page(kind, !sad)));
            put("result", text_value(sad ? "defeat" : "victory"));
            put("epilogue", list_of({object_of({{"text", text_value(text)}})}));
            break;
        case StationKind::unknown:
            return not_there();
    }
    put_cells(out.commands, cells);
    out.commands.push_back(insert_value(node_path(nodes->items.size()), std::move(node)));
    for (const WayRef& way : ways) {
        turn(out.commands, way, id);
    }
    return out;
}

ChartResult ChartEdit::add(StationKind kind, const WayRef& way, std::optional<Cell> cell, const Document* map) const {
    const ChartWay* w = find_way(chart_, way);
    if (w == nullptr) {
        return not_there();
    }
    const std::string target = kind == StationKind::ending ? std::string{} : w->to;
    std::vector<Cell> cells;
    std::ranges::transform(chart_.stations, std::back_inserter(cells), &ChartStation::cell);
    const bool free = cell && std::ranges::find(cells, *cell) == cells.end();
    const Cell place = free ? *cell : room_for(way, target, cells);
    return add_at(kind, {way}, target, place, std::move(cells), map);
}

// Why the ways to a station cannot be changed here: an answer that is not shown leads there, too. None = they can.
std::optional<Words> ChartEdit::hidden_way_to(std::string_view station) const {
    for (const ChartStation& other : chart_.stations) {
        if (std::ranges::find(other.more_to, station) != other.more_to.end()) {
            const std::string& name = other.title.empty() ? other.id : other.title;
            return Words{
                std::format("An answer of the choice {} that is not shown here leads to it. Change that in the "
                            "file first.",
                            name),
                std::format("Eine Antwort der Entscheidung {}, die hier nicht gezeigt wird, führt dorthin. "
                            "Ändere das zuerst in der Datei.",
                            name)};
        }
    }
    return std::nullopt;
}

ChartResult ChartEdit::add_before(StationKind kind, std::string_view station, const Document* map) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr) {
        return not_there();
    }
    if (auto hidden = hidden_way_to(station)) {
        return Unexpected{std::move(*hidden)};
    }
    if (kind == StationKind::ending) {
        return refuse("Behind an ending nothing comes any more. Choose the station it belongs to.",
                      "Hinter einem Ende kommt nichts mehr. Wähle die Station, zu der es gehört.");
    }
    // It stands where the ending stood, and the ending moves on.
    std::vector<Cell> cells;
    for (const ChartStation& other : chart_.stations) {
        cells.push_back(other.cell);
    }
    push(s->id, cells);
    return add_at(kind, ways_to(chart_, station), s->id, s->cell, std::move(cells), map);
}

ChartResult ChartEdit::remove(std::string_view station) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr) {
        return not_there();
    }
    if (chart_.stations.size() == 1) {
        return refuse("The last station has to stay.", "Die letzte Station muss bleiben.");
    }
    if (auto hidden = hidden_way_to(station)) {
        return Unexpected{std::move(*hidden)};
    }
    ChartChange out;
    std::string target;  // what is looked at afterwards
    std::vector<WayRef> before = ways_to(chart_, station);
    // Links that go are taken out from the last one on, so the numbers of the others stay right.
    std::ranges::reverse(before);
    for (const WayRef& way : before) {
        std::string to = without(way, *s);
        target = !to.empty() ? to : target;
        if (to.empty() && way.station.empty()) {
            const auto other = std::ranges::find_if(chart_.stations, [&](const ChartStation& o) { return &o != s; });
            to = other->id;
        }
        if (to.empty() && stays_open(way, *s)) {
            Path open = find_way(chart_, way)->at;
            open.emplace_back(std::string{"to"});
            out.commands.push_back(
                erase_value(std::move(open)));  // it keeps its condition, and the chart asks for more
            continue;
        }
        turn(out.commands, way, to);
    }
    out.chosen = !target.empty()                                     ? target
                 : !before.empty() && !before.back().station.empty() ? before.back().station
                                                                     : std::string{};
    const Path at = node_path(s->node);
    const JsonValue& gone = *document_.find(at);
    erase_texts(out.commands, gone, at);
    out.commands.push_back(erase_value(at));
    return out;
}

// ---- inside a station ----

ChartResult ChartEdit::add_answer(std::string_view station) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::choice) {
        return not_there();
    }
    const Path list = node_path(s->node, {std::string{"options"}});
    const JsonValue* options = document_.find(list);
    if (options == nullptr || !options->is_array() || options->items.size() >= kMostAnswers) {
        return refuse("A choice has at most six answers.", "Eine Entscheidung hat höchstens sechs Antworten.");
    }
    if (!has_words()) {
        return no_words();
    }
    Ids taken;
    for (const JsonValue& o : options->items) {
        taken.insert(text_in(o, "id"));
    }
    const std::size_t count = options->items.size();
    const std::string id = id_from(std::format("answer {}", count + 1), taken);
    const std::string name = free_text(std::format("{}.{}", s->id, id));
    ChartChange out{.chosen = s->id};
    const Words words = own_answer(count);
    put_text(out.commands, name, german() ? words.de : words.en);
    JsonValue option = object_of({{"id", text_value(id)}, {"text", text_value(name)}});
    // It leads where the last one leads, until somebody chooses.
    if (!s->ways.empty() && !s->ways.back().to.empty()) {
        option.members.push_back({"to", text_value(s->ways.back().to)});
    }
    Path at = list;
    at.emplace_back(count);
    out.commands.push_back(insert_value(std::move(at), std::move(option)));
    return out;
}

ChartResult ChartEdit::remove_answer(std::string_view station, std::size_t number) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::choice || number >= s->ways.size()) {
        return not_there();
    }
    if (s->ways.size() <= kFewestAnswers) {
        return refuse("A choice needs two answers at least.", "Eine Entscheidung braucht mindestens zwei Antworten.");
    }
    ChartChange out{.chosen = s->id};
    const Path& at = s->ways[number].at;
    erase_texts(out.commands, *document_.find(at), at);
    out.commands.push_back(erase_value(at));
    return out;
}

ChartResult ChartEdit::add_page(std::string_view station) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || (s->kind != StationKind::scene && s->kind != StationKind::ending)) {
        return not_there();
    }
    const bool scene = s->kind == StationKind::scene;
    if (s->pages >= (scene ? campaign::kMaxSteps : campaign::kMaxEpilogue)) {
        return refuse("There is no room for another page.", "Für eine weitere Seite ist kein Platz.");
    }
    if (!has_words()) {
        return no_words();
    }
    const std::string name = free_text(std::format("{}.text", s->id));
    ChartChange out{.chosen = s->id};
    const Words words = own_page(s->kind, s->victory);
    put_text(out.commands, name, german() ? words.de : words.en);
    JsonValue page = scene ? object_of({{"show", text_value("text")}, {"text", text_value(name)}})
                           : object_of({{"text", text_value(name)}});
    Path at = node_path(s->node, {std::string{scene ? "steps" : "epilogue"}});
    const JsonValue* pages = document_.find(at);
    if (pages != nullptr && !pages->is_array()) {
        return refuse("The pages of this station were made by hand, and there is a mistake in them.",
                      "Die Seiten dieser Station wurden von Hand gemacht, und darin steckt ein Fehler.");
    }
    if (pages == nullptr) {
        out.commands.push_back(set_value(std::move(at), list_of({std::move(page)})));
    } else {
        at.emplace_back(s->pages);
        out.commands.push_back(insert_value(std::move(at), std::move(page)));
    }
    return out;
}

ChartResult ChartEdit::remove_page(std::string_view station, std::size_t number) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || number >= s->pages) {
        return not_there();
    }
    if (s->pages == 1) {
        return refuse("One page has to stay.", "Eine Seite muss bleiben.");
    }
    ChartChange out{.chosen = s->id};
    const Path at = node_path(s->node, {std::string{s->kind == StationKind::scene ? "steps" : "epilogue"}, number});
    erase_texts(out.commands, *document_.find(at), at);
    out.commands.push_back(erase_value(at));
    return out;
}

ChartResult ChartEdit::set_victory(std::string_view station, bool victory) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::ending) {
        return not_there();
    }
    ChartChange out{.chosen = s->id};
    if (s->victory != victory) {
        out.commands.push_back(
            set_value(node_path(s->node, {std::string{"result"}}), text_value(victory ? "victory" : "defeat")));
        // The program's own words follow on every page, as long as nobody has written others: the general ones, and
        // those the guide has made of the goals of a map (#2791).
        const auto say = [this](const Words& words) { return german() ? words.de : words.en; };
        const std::string general = say(own_page(s->kind, s->victory));
        Ids fresh;
        for (std::size_t n = 0; n < s->pages; ++n) {
            const ChartText page = page_of(document_, *s, n);
            if (page.at.empty() || (page.words != general && !is_own_end(page.words, german()))) {
                continue;
            }
            // Another part that shares the text keeps it: this page gets one of its own then.
            OwnText text = own_text(document_, page.named, {}, &fresh);
            if (text.before.empty()) {
                out.words.emplace(std::get<std::string>(text.at.front()), std::get<std::string>(text.at.back()));
            }
            std::ranges::move(text.before, std::back_inserter(out.commands));
            out.commands.push_back(set_value(std::move(text.at), text_value(say(own_page(s->kind, victory)))));
        }
    }
    return out;
}

ChartResult ChartEdit::set_play_on(std::string_view station, bool allowed) const {
    const ChartStation* s = station.empty() ? nullptr : chart_.find(station);
    if (!station.empty() && (s == nullptr || s->kind != StationKind::map)) {
        return not_there();
    }
    ChartChange out{.chosen = std::string{station}};
    const bool usual = s != nullptr ? chart_.play_on : true;
    Path at =
        s != nullptr ? node_path(s->node, {std::string{"play_on"}}) : Path{std::string{kMain}, std::string{"play_on"}};
    const bool there = document_.find(at) != nullptr;
    if (allowed == usual) {
        if (there) {
            out.commands.push_back(erase_value(std::move(at)));
        }
    } else if (there) {
        out.commands.push_back(set_value(std::move(at), truth_value(allowed)));
    } else {
        constexpr std::size_t kBehindStart = 4, kBehindTitle = 3;
        out.commands.push_back(
            insert_value(std::move(at), truth_value(allowed), s != nullptr ? kBehindTitle : kBehindStart));
    }
    return out;
}

ChartResult ChartEdit::toggle_leader(std::string_view station, int leader) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::map || leader < 0 || leader > kMostLeader) {
        return not_there();
    }
    ChartChange out{.chosen = s->id};
    Path at = node_path(s->node, {std::string{"reserved_leaders"}});
    const JsonValue* list = document_.find(at);
    if (list == nullptr) {
        out.commands.push_back(insert_value(std::move(at), list_of({number_value(leader)})));
    } else if (!list->is_array()) {
        return refuse("The reserved leaders must be a list.", "Die gesperrten Anführer müssen in einer Liste stehen.");
    } else {
        const auto found = std::ranges::find_if(
            list->items, [leader](const JsonValue& n) { return n.is_integer() && n.integer == leader; });
        if (found == list->items.end()) {
            at.emplace_back(list->items.size());
            out.commands.push_back(insert_value(std::move(at), number_value(leader)));
        } else {
            if (list->items.size() > 1) {
                at.emplace_back(static_cast<std::size_t>(found - list->items.begin()));
            }
            out.commands.push_back(erase_value(std::move(at)));
        }
    }
    return out;
}

ChartResult ChartEdit::set_bring(std::string_view station, bool all, const JsonValue* limits) const {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::map) {
        return not_there();
    }
    ChartChange out{.chosen = s->id};
    Path at = node_path(s->node, {std::string{"bring"}});
    const auto* old = document_.find(at);
    if (all == s->brings) {
        return out;
    }
    JsonValue what = old && old->is_object() ? *old : object_of({});
    if (all) {
        for (const std::string_view name : kComesAlong) {
            const JsonValue* had = limits != nullptr ? limits->find(name) : nullptr;
            if (had != nullptr || limits == nullptr) {  // a part the author had left out stays out
                what.members.push_back({std::string{name}, had != nullptr ? *had : object_of({})});
            }
        }
    } else {
        std::erase_if(what.members, [](const auto& m) { return m.key != "ships" && m.key != "designs"; });
    }
    if (old) {
        out.commands.push_back(what.members.empty() ? erase_value(at) : set_value(at, std::move(what)));
    } else {
        constexpr std::size_t kBehindTitle = 3;
        out.commands.push_back(insert_value(std::move(at), std::move(what), kBehindTitle));
    }
    return out;
}

const JsonValue* ChartEdit::ships_of(std::string_view station) const {
    const ChartStation* s = chart_.find(station);
    const JsonValue* bring = s != nullptr ? document_.find(node_path(s->node, {std::string{"bring"}})) : nullptr;
    return bring != nullptr && bring->is_object() ? bring->find("ships") : nullptr;
}

ChartResult ChartEdit::toggle_fleet(std::string_view station, bool designs, const JsonValue* ships) const {
    const ChartStation* s = chart_.find(station);
    if (!s || s->kind != StationKind::map) {
        return not_there();
    }
    ChartChange out{.chosen = s->id};
    Path at = node_path(s->node, {std::string{"bring"}});
    const auto* old = document_.find(at);
    if (old && !old->is_object()) {
        return refuse("Check bring in the file.", "Prüfe bring in der Datei.");
    }
    const std::string key = designs ? "designs" : "ships";
    JsonValue value = designs ? truth_value(true) : ships != nullptr ? *ships : object_of({});
    if (!old) {
        out.commands.push_back(insert_value(at, object_of({{key, value}})));
    } else if (designs ? s->brings_designs : s->brings_ships) {
        if (old->members.size() > 1) {
            at.emplace_back(key);
        }
        out.commands.push_back(erase_value(at));
    } else {
        at.emplace_back(key);
        out.commands.push_back(old->find(key) ? set_value(at, value) : insert_value(at, value));
    }
    return out;
}

ChartEdit::OwnTitle ChartEdit::own_title(std::string_view station) const {
    const ChartStation* s = chart_.find(station);
    const JsonValue* file = document_.find({std::string{kMain}});
    if (s == nullptr || file == nullptr || words_file().empty()) {
        return {};
    }
    OwnText own = own_text(document_, node_path(s->node, {std::string{"title"}}), s->id + ".title");
    return {.commands = std::move(own.before), .at = std::move(own.at)};
}

}  // namespace openmoo2::editor
