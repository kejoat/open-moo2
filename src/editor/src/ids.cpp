// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Making and renaming ids (ids.hpp). Which member of a part names which kind of id stands in kUses, once for all.
#include "openmoo2/editor/ids.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "text_rule.hpp"

namespace openmoo2::editor {
namespace {

constexpr std::string_view kMain = "campaign.json", kStations = "nodes", kScenes = "scenes";

// Where a kind of id stands: in the "id" of the parts of `list`, and in the members `uses` of any part of its map.
struct Use {
    IdKind kind;
    std::string_view list;
    std::array<std::string_view, 3> uses;
    std::string_view placeholder;  // {empire:rival} in a text
    [[nodiscard]] bool names(std::string_view member) const noexcept {
        return !member.empty() && std::ranges::find(uses, member) != uses.end();
    }
};
constexpr std::array<Use, 11> kUses{{
    {IdKind::station, kStations, {"to", "map_of", ""}, ""},
    {IdKind::variable, "variables", {"variable", "", ""}, "counter"},
    {IdKind::empire, "empires", {"who", "whom", "from"}, "empire"},
    {IdKind::place, "places", {"place", "look_at", ""}, "place"},
    {IdKind::goal, "goals", {"goal", "", ""}, ""},
    {IdKind::design, "designs", {"design", "", ""}, ""},
    {IdKind::group, "", {"group", "", ""}, ""},
    {IdKind::failure, "failures", {"", "", ""}, ""},
    {IdKind::trigger, "triggers", {"event", "", ""}, ""},
    {IdKind::guide_step, "steps", {"", "", ""}, ""},
    {IdKind::result, "", {"outcome", "on", ""}, ""},
}};
const Use& use_of(IdKind kind) noexcept {
    return kUses[static_cast<std::size_t>(kind) % kUses.size()];
}
bool is_global(IdKind kind) noexcept {
    return kind == IdKind::station || kind == IdKind::variable;
}

std::string_view string_in(const JsonValue& v, std::string_view key) noexcept {
    const JsonValue* m = v.find(key);
    return m != nullptr && m->is_string() ? std::string_view{m->string} : std::string_view{};
}

std::span<const JsonValue> stations_of(const Document& d) {
    const JsonValue* list = d.find(Path{std::string{kMain}, std::string{kStations}});
    return list == nullptr ? std::span<const JsonValue>{} : std::span<const JsonValue>{list->items};
}

std::span<const JsonValue> scenes_of(const Document& d) {
    const JsonValue* list = d.find(Path{std::string{kMain}, std::string{kScenes}});
    return list == nullptr ? std::span<const JsonValue>{} : std::span<const JsonValue>{list->items};
}

// The way to the list that holds the parts of a kind, for a group of ships to its map; empty = there is no such map.
Path list_path(const Document& d, IdKind kind, std::string_view station) {
    Path path{std::string{kMain}};
    if (!is_global(kind)) {
        const auto stations = stations_of(d);
        const auto found = std::ranges::find_if(stations, [&](const auto& s) { return string_in(s, "id") == station; });
        if (found == stations.end()) {
            return {};
        }
        path.emplace_back(std::string{kStations});
        path.emplace_back(static_cast<std::size_t>(found - stations.begin()));
        if (kind == IdKind::guide_step) {
            path.emplace_back(std::string{"guide"});
        }
    }
    if (kind != IdKind::group && kind != IdKind::result) {
        path.emplace_back(std::string{use_of(kind).list});
    }
    return path;
}

// Calls `use(member, path)` for every member below a value that is a string.
template <class F>
void each_string(const JsonValue& v, Path& path, F&& use) {
    for (std::size_t i = 0; i < v.items.size(); ++i) {
        path.emplace_back(i);
        each_string(v.items[i], path, use);
        path.pop_back();
    }
    for (const JsonMember& m : v.members) {
        path.emplace_back(m.key);
        if (m.value.is_string()) {
            use(m, path);
        }
        each_string(m.value, path, use);
        path.pop_back();
    }
}

// A part of a text and what stands there instead.
struct Swap {
    std::string from, to;
};
std::string swapped(std::string text, const std::optional<Swap>& swap) {
    for (std::size_t at = 0; swap && (at = text.find(swap->from, at)) != std::string::npos; at += swap->to.size()) {
        text.replace(at, swap->from.size(), swap->to);
    }
    return text;
}

// The scenes that these stations show, and those that an answer in them leads to.
std::set<std::string_view> scenes_shown_by(const Document& d, const std::set<std::string_view>& stations) {
    std::set<std::string_view> out;
    for (const JsonValue& s : stations_of(d)) {
        if (stations.contains(string_in(s, "id"))) {
            Path at;
            each_string(s, at, [&](const JsonMember& m, const Path&) {
                if (m.key == "scene") {
                    out.insert(m.value.string);
                }
            });
        }
    }
    for (std::size_t before = 0; before != out.size();) {
        before = out.size();
        for (const JsonValue& s : scenes_of(d)) {
            const JsonValue* const answers = out.contains(string_in(s, "id")) ? s.find("answers") : nullptr;
            Path at;
            if (answers != nullptr) {
                each_string(*answers, at, [&](const JsonMember& m, const Path&) {
                    if (m.key == "to" || m.key == "scene") {
                        out.insert(m.value.string);
                    }
                });
            }
        }
    }
    return out;
}

// Why an empire of a map cannot get another name: it speaks in a scene that another map shows, too, with its own empire
// of this name, and the scene names both of them with one word. None = it can.
std::optional<Words> shared_speaker(const Document& d, std::string_view station, std::string_view empire) {
    const std::set<std::string_view> here = scenes_shown_by(d, {station});
    for (const JsonValue& scene : scenes_of(d)) {
        const std::string_view id = string_in(scene, "id");
        bool speaks = false;
        Path at;
        each_string(scene, at, [&](const JsonMember& m, const Path&) {
            speaks = speaks || ((m.key == "by" || use_of(IdKind::empire).names(m.key)) && m.value.string == empire);
        });
        if (!speaks || !here.contains(id)) {
            continue;
        }
        for (const JsonValue& other : stations_of(d)) {
            const std::string_view map = string_in(other, "id");
            if (map != station && scenes_shown_by(d, {map}).contains(id)) {
                return Words{
                    std::format(
                        "{} speaks in the scene {}, which {} shows, too: make a scene of its own for one of them first",
                        empire, id, map),
                    std::format("{} spricht in der Szene {}, die auch {} zeigt: Mach zuerst für eine der Karten eine "
                                "eigene Szene",
                                empire, id, map)};
            }
        }
    }
    return std::nullopt;
}

// The commands that rename an id, collected from the whole document.
class Renaming {
public:
    Renaming(const Document& d, IdKind kind, std::string_view station, std::string_view from, std::string_view to)
        : d_(d), kind_(kind), use_(use_of(kind)), station_(station), from_(from), to_(to) {}

    std::vector<Command> commands() {
        the_part();
        the_uses();
        the_start();
        the_texts();
        return std::move(out_);
    }
    // What stands for the id in the texts, and what then.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> in_texts() const {
        std::vector<std::pair<std::string, std::string>> out;
        for (const std::optional<Swap>& swap : {direct(), afar()}) {
            if (swap) {
                out.emplace_back(swap->from, swap->to);
            }
        }
        return out;
    }

private:
    void set(Path at, std::string_view text) { out_.push_back(set_value(std::move(at), text_value(text))); }

    // A value that names the id: by itself, or as the front or the back of "map/place".
    void rename(const std::string& value, const Path& at) {
        const std::size_t slash = value.find('/');
        if (value == from_) {
            set(at, to_);
        } else if (slash == std::string::npos) {
            return;
        } else if (kind_ == IdKind::place && value.substr(0, slash) == station_ && value.substr(slash + 1) == from_) {
            set(at, value.substr(0, slash + 1) + to_);
        } else if (kind_ == IdKind::station && value.substr(0, slash) == from_) {
            set(at, to_ + value.substr(slash));
        }
    }

    // Its own "id".
    void the_part() {
        if (kind_ == IdKind::group || kind_ == IdKind::result) {
            return;
        }
        const Path list = list_path(d_, kind_, station_);
        const std::span<const JsonValue> parts{d_.find(list)->items};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (string_in(parts[i], "id") == from_) {
                Path at = list;
                at.emplace_back(i);
                at.emplace_back(std::string{"id"});
                set(std::move(at), to_);
            }
        }
    }

    // Who names it: a station and a variable are named everywhere, a part of a map on its map, and a place of another
    // one as "map/place".
    void the_uses() {
        const auto stations = stations_of(d_);
        for (std::size_t i = 0; i < stations.size(); ++i) {
            const bool here = string_in(stations[i], "id") == station_;
            Path at{std::string{kMain}, std::string{kStations}, i};
            each_string(stations[i], at, [&](const JsonMember& m, const Path& where) {
                const bool afar = (kind_ == IdKind::place || kind_ == IdKind::station) && m.key == "place" &&
                                  m.value.string.find('/') != std::string::npos;
                if (((here || is_global(kind_)) && use_.names(m.key)) || afar) {
                    rename(m.value.string, where);
                }
            });
        }
        // The talks: a condition of a line, an empire that speaks on this map, and what an answer asks for and does
        // there.
        const std::set<std::string_view> shown = scenes_shown_by(d_, {station_});
        const auto scenes = scenes_of(d_);
        for (std::size_t i = 0; i < scenes.size(); ++i) {
            const bool here = shown.contains(string_in(scenes[i], "id"));
            Path at{std::string{kMain}, std::string{kScenes}, i};
            each_string(scenes[i], at, [&](const JsonMember& m, const Path& where) {
                // "to" of an answer is a scene, not a station.
                const bool named = kind_ != IdKind::station && use_.names(m.key) && (here || kind_ == IdKind::variable);
                if (named || (kind_ == IdKind::empire && here && m.key == "by")) {
                    rename(m.value.string, where);
                }
            });
        }
    }
    void the_start() {
        Path at{std::string{kMain}, std::string{"start"}};
        const JsonValue* start = d_.find(at);
        if (kind_ != IdKind::station || start == nullptr) {
            return;
        }
        if (start->is_string()) {
            rename(start->string, at);
        }
        each_string(*start, at, [&](const JsonMember& m, const Path& where) {
            if (m.key == "to") {
                rename(m.value.string, where);
            }
        });
    }

    // This station and what is told behind it until the next map begins: sequences, choices, endings.
    std::set<std::string_view> speaks_of_it() const {
        std::set<std::string_view> out{station_};
        for (std::size_t before = 0; before != out.size();) {
            before = out.size();
            for (const JsonValue& s : stations_of(d_)) {
                const std::string_view id = string_in(s, "id");
                if (!out.contains(id) || (id != station_ && string_in(s, "kind") == "map")) {
                    continue;
                }
                Path at;
                each_string(s, at, [&](const JsonMember& m, const Path&) {
                    if (m.key == "to") {
                        out.insert(m.value.string);
                    }
                });
            }
        }
        for (const JsonValue& s : stations_of(d_)) {
            if (const std::string_view id = string_in(s, "id"); id != station_ && string_in(s, "kind") == "map") {
                out.erase(id);
            }
        }
        return out;
    }

    // "{place:gate}", as the texts of its own map name it.
    [[nodiscard]] std::optional<Swap> direct() const {
        return use_.placeholder.empty() ? std::nullopt
                                        : std::optional{Swap{std::format("{{{}:{}}}", use_.placeholder, from_),
                                                             std::format("{{{}:{}}}", use_.placeholder, to_)}};
    }
    // "{place:map/gate}", as those of another one do.
    [[nodiscard]] std::optional<Swap> afar() const {
        if (kind_ == IdKind::place) {
            return Swap{std::format("{{place:{}/{}}}", station_, from_), std::format("{{place:{}/{}}}", station_, to_)};
        }
        return kind_ == IdKind::station
                   ? std::optional{Swap{std::format("{{place:{}/", from_), std::format("{{place:{}/", to_)}}
                   : std::nullopt;
    }

    // The placeholders: of a part of a map in the texts that its map and the stations behind it show, else in all.
    void the_texts() {
        const std::optional<Swap> on_map = direct(), elsewhere = afar();
        std::set<std::string_view> shown;  // the texts of these stations
        const std::set<std::string_view> speaking = speaks_of_it();
        for (const JsonValue& s : stations_of(d_)) {
            if (speaking.contains(string_in(s, "id"))) {
                Path at;
                each_string(s, at, [&](const JsonMember& m, const Path&) { shown.insert(m.value.string); });
            }
        }
        const std::set<std::string_view> talks = scenes_shown_by(d_, speaking);
        for (const JsonValue& s : scenes_of(d_)) {
            if (talks.contains(string_in(s, "id"))) {
                Path at;
                each_string(s, at, [&](const JsonMember& m, const Path&) { shown.insert(m.value.string); });
            }
        }
        for (const std::string& name : d_.file_names()) {
            const JsonValue* texts = d_.find(Path{name});
            if (name == kMain || texts == nullptr) {
                continue;
            }
            for (const JsonMember& m : texts->members) {
                std::string text = swapped(m.value.string, elsewhere);
                if (kind_ == IdKind::variable || shown.contains(m.key)) {
                    text = swapped(std::move(text), on_map);
                }
                if (m.value.is_string() && text != m.value.string) {
                    set(Path{name, m.key}, text);
                }
            }
        }
    }

    const Document& d_;
    IdKind kind_;
    const Use& use_;
    std::string station_, from_, to_;
    std::vector<Command> out_{};
};

}  // namespace

std::string id_from(std::string_view words, const Ids& taken) {
    struct Letter {
        std::string_view sign, instead;
    };
    constexpr std::array<Letter, 7> kUmlauts{{{"\u00E4", "ae"},
                                              {"\u00F6", "oe"},
                                              {"\u00FC", "ue"},
                                              {"\u00DF", "ss"},
                                              {"\u00C4", "ae"},
                                              {"\u00D6", "oe"},
                                              {"\u00DC", "ue"}}};
    std::string id;
    for (std::size_t i = 0; i < words.size() && id.size() <= campaign::kMaxIdLength; ++i) {
        const char c = words[i];
        const auto umlaut =
            std::ranges::find_if(kUmlauts, [&](const Letter& u) { return words.substr(i).starts_with(u.sign); });
        if (umlaut != kUmlauts.end()) {
            id += umlaut->instead;
            i += umlaut->sign.size() - 1;
        } else if (c >= 'A' && c <= 'Z') {
            id += static_cast<char>(c - 'A' + 'a');
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            id += c;
        } else if (c != '\'' && !id.empty() && id.back() != '_') {
            id += '_';
        }
    }
    // It begins with a letter, whatever the words are.
    if (id.empty() || id.front() < 'a' || id.front() > 'z') {
        id.insert(0, id.empty() ? "part" : "n");
    }
    const auto cut = [](std::string text, std::size_t most) {
        text.resize(std::min(text.size(), most));
        while (text.size() > 1 && text.back() == '_') {
            text.pop_back();
        }
        return text;
    };
    std::string out = cut(id, campaign::kMaxIdLength);
    for (std::size_t n = 2; taken.contains(out); ++n) {
        const std::string number = std::format("_{}", n);
        out = cut(id, campaign::kMaxIdLength - number.size()) + number;
    }
    return out;
}

std::string shown_id(std::string_view id) {
    std::string out{id};
    std::ranges::replace(out, '_', ' ');
    return out;
}

Ids ids_of(const Document& document, IdKind kind, std::string_view station) {
    Ids out;
    Path path = list_path(document, kind, station);
    const JsonValue* list = path.empty() ? nullptr : document.find(path);
    if (list == nullptr) {
        return out;
    }
    if (kind == IdKind::result) {  // those of the map's own events; every map has these two
        each_string(*list, path, [&](const JsonMember& m, const Path&) {
            if (m.key == "outcome" && m.value.string != "won" && m.value.string != "lost") {
                out.insert(m.value.string);
            }
        });
        return out;
    }
    if (kind == IdKind::group) {  // a group is there because an effect makes it
        each_string(*list, path, [&](const JsonMember& m, const Path&) {
            if (use_of(kind).names(m.key)) {
                out.insert(m.value.string);
            }
        });
        return out;
    }
    for (const JsonValue& part : list->items) {
        if (const std::string_view id = string_in(part, "id"); !id.empty()) {
            out.emplace(id);
        }
    }
    return out;
}

Expected<std::monostate, Words> rename_id(Document& document, IdKind kind, std::string_view station,
                                          std::string_view from, std::string_view to, std::string step,
                                          KnownProblems* known) {
    const Ids ids = ids_of(document, kind, station);
    if (!ids.contains(from)) {
        return Unexpected<Words>{{std::format("there is no {}", from), std::format("{} gibt es nicht", from)}};
    }
    if (from == to) {
        return std::monostate{};
    }
    if (!campaign::is_id(to) || ids.contains(to)) {
        const bool taken = ids.contains(to);
        return Unexpected<Words>{{std::format("{} {}", to, taken ? "is taken" : "is no id"),
                                  std::format("{} {}", to, taken ? "ist vergeben" : "ist kein Name für die Datei")}};
    }
    if (kind == IdKind::empire) {
        if (std::optional<Words> shared = shared_speaker(document, station, from)) {
            return Unexpected<Words>{std::move(*shared)};
        }
    }
    // Tried on a copy: nothing is left of a renaming that the game does not like.
    Renaming renaming{document, kind, station, from, to};
    const std::vector<Command> commands = renaming.commands();
    Document trial = document.without_steps();
    if (auto done = trial.change({}, commands); !done) {
        return Unexpected<Words>{done.error()};
    }
    // The texts name it in braces: that is all that may be another in them.
    if (const auto lost = lost_text(document, trial, {.renamed = renaming.in_texts()})) {
        return Unexpected<Words>{words_of_loss(*lost)};
    }
    // Everything the game says about both, not only what it shows, sorted into kinds: none may have become larger.
    KnownProblems own;
    KnownProblems& kept = known != nullptr ? *known : own;
    if (!kept) {
        kept = document.problems();
    }
    const std::vector<campaign::Problem>& before = *kept;
    const std::vector<campaign::Problem> after = trial.problems();
    if (after.size() >= campaign::EveryProblem::most) {
        return Unexpected<Words>{{"the campaign has too many mistakes to see what the new name would break",
                                  "die Kampagne hat zu viele Fehler, um zu sehen, was der neue Name stört"}};
    }
    using KindOfProblem = std::tuple<bool, campaign::Fault, std::string, std::string>;
    std::map<KindOfProblem, std::size_t> had;
    for (const campaign::Problem& p : before) {
        const bool renamed = kind == IdKind::station && p.station == from;
        ++had[{p.warning, p.fault, p.file, renamed ? std::string{to} : p.station}];
    }
    for (const campaign::Problem& p : after) {
        if (std::size_t& left = had[{p.warning, p.fault, p.file, p.station}]; left > 0) {
            --left;
            continue;
        }
        // One more of its kind: the one to name is the first that was not told before.
        const auto same = [&](const campaign::Problem& q) {
            return q.warning == p.warning && q.fault == p.fault && q.file == p.file && q.station == p.station;
        };
        std::set<std::string_view> old;
        for (const campaign::Problem& q : before) {
            old.insert(q.text);
        }
        const auto fresh =
            std::ranges::find_if(after, [&](const campaign::Problem& q) { return same(q) && !old.contains(q.text); });
        const campaign::Problem& told_now = fresh == after.end() ? p : *fresh;
        return Unexpected<Words>{{told_now.sentence(false), told_now.sentence(true)}};
    }
    return document.change(
        step.empty() ? std::format("{} is called {}", shown_id(from), shown_id(to)) : std::move(step), commands);
}

}  // namespace openmoo2::editor
