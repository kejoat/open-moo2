// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/plan.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/json_write.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

constexpr std::string_view kSettlers = "settlers";  // the design of the second colony ship of a strong opponent
constexpr std::int64_t kStrongMoney = 300;          // what it has more, in BC

// Where the parts of a map stand that the guide shows.
struct Parts {
    const JsonValue* file = nullptr;
    const JsonValue* package = nullptr;
    const JsonValue* map = nullptr;
    const JsonValue* ending = nullptr;  // whose words belong to the map: a victory leads there
    const JsonValue* paged = nullptr;   // the same when it has other pages than the one the guide shows
    std::size_t map_at = 0;
    std::string words_file{};  // "text/en.json"
    const JsonValue* words = nullptr;
};
std::string page_text(const std::vector<JsonValue>& pages);

// The ending a victory on the map leads to, without another station between them; null = none of that kind.
const JsonValue* ending_after(const JsonValue& map, const std::vector<JsonValue>& nodes) {
    for (const JsonValue& link : list_in(map, "links")) {
        const std::string on = text_in(link, "on");
        if ((on == "won" || on.empty()) && link.find("when") == nullptr) {
            const std::size_t at = index_of(nodes, text_in(link, "to"));
            return at != kNoIndex && text_in(nodes[at], "kind") == "ending" ? &nodes[at] : nullptr;
        }
    }
    return nullptr;
}

// The parts of the map with this id; "" = of the only one.
Parts parts_of(const Document& document, std::string_view station) {
    Parts out;
    out.file = document.find({std::string{kMain}});
    if (out.file == nullptr) {
        return out;
    }
    const std::vector<JsonValue>& nodes = list_in(*out.file, kStations);
    std::size_t maps = 0;
    const JsonValue* first_ending = nullptr;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const std::string kind = text_in(nodes[i], "kind");
        if (kind == "map") {
            ++maps;
            if (out.map == nullptr && (station.empty() || text_in(nodes[i], "id") == station)) {
                out.map = &nodes[i];
                out.map_at = i;
            }
        } else if (kind == "ending" && first_ending == nullptr) {
            first_ending = &nodes[i];
        }
    }
    if (station.empty() && maps != 1) {
        out.map = nullptr;
    }
    if (out.map != nullptr) {
        out.ending = ending_after(*out.map, nodes);
        // Round a single map somebody has written more (#1778): the first ending belongs to it.
        out.ending = out.ending == nullptr && maps == 1 ? first_ending : out.ending;
        if (out.ending != nullptr && text_in(*out.ending, "result") != "victory") {
            out.ending = nullptr;
        } else if (out.ending != nullptr && page_text(list_in(*out.ending, "epilogue")).empty()) {
            out.paged = std::exchange(out.ending, nullptr);
        }
    }
    out.package = out.file->find("package");
    if (out.package != nullptr) {
        out.words_file = campaign::text_file_name(text_in(*out.package, "default_language"));
        out.words = out.words_file.empty() ? nullptr : document.find({out.words_file});
    }
    return out;
}
std::string word_of(const Parts& p, const std::string& name) {
    return p.words != nullptr && !name.empty() ? text_in(*p.words, name) : std::string{};
}
// The name of the text of a list with one page, "" = it is not exactly one with a text alone.
std::string page_text(const std::vector<JsonValue>& pages) {
    return pages.size() == 1 && only(pages.front(), {"text"}) ? text_in(pages.front(), "text") : std::string{};
}
const std::vector<JsonValue>& briefing_of(const JsonValue& map) {
    static const std::vector<JsonValue> kNothing;
    const JsonValue* briefing = map.find("briefing");
    return briefing != nullptr ? list_in(*briefing, "pages") : kNothing;
}

std::string home_place(const Rival& r) {
    return r.place.empty() ? std::format("home_of_{}", r.id) : r.place;
}

// How often a member below a value names this id.
std::size_t uses_of(const JsonValue& v, std::initializer_list<std::string_view> members, std::string_view id) {
    std::size_t out = 0;
    for (const JsonValue& item : v.items) {
        out += uses_of(item, members, id);
    }
    for (const auto& [name, value] : v.members) {
        const bool named = value.is_string() && value.string == id &&
                           std::ranges::find(members, std::string_view{name}) != members.end();
        out += uses_of(value, members, id) + (named ? std::size_t{1} : std::size_t{0});
    }
    return out;
}

// ---- the goals ----
struct TreatyName {
    sim::TreatyKind kind;
    std::string_view name;
};
constexpr std::array<TreatyName, 4> kTreaties{{{sim::TreatyKind::alliance, "alliance"},
                                               {sim::TreatyKind::non_aggression, "non_aggression"},
                                               {sim::TreatyKind::trade, "trade"},
                                               {sim::TreatyKind::research, "research"}}};
std::string_view treaty_name(sim::TreatyKind kind) {
    const auto found = std::ranges::find(kTreaties, kind, &TreatyName::kind);
    return found != kTreaties.end() ? found->name : kTreaties.front().name;
}

// The condition of a task; a goal written by hand has none here.
JsonValue condition_of(const Task& t, std::string_view player) {
    switch (t.card) {
        case Card::hold:
            return object_of(
                {{"is", text_value("owns_systems")}, {"who", text_value(player)}, {"count", number_value(t.count)}});
        case Card::settle:
            return object_of(
                {{"is", text_value("owns_star")}, {"who", text_value(player)}, {"place", text_value(t.place)}});
        case Card::destroy:
            return object_of({{"is", text_value("eliminated")}, {"who", text_value(t.rival)}});
        case Card::ally:
            return object_of({{"is", text_value("treaty")},
                              {"who", text_value(player)},
                              {"whom", text_value(t.rival)},
                              {"treaty", text_value(treaty_name(t.treaty))}});
        case Card::survive:
            return object_of({{"is", text_value("turn_reached")}, {"turn", number_value(t.count)}});
        case Card::money:
            return object_of(
                {{"is", text_value("treasury")}, {"who", text_value(player)}, {"at_least", number_value(t.count)}});
        case Card::by_hand:
            break;
    }
    return {};
}

// A number the page can show and change.
bool in_range(std::int64_t value, int most) {
    return value >= 1 && value <= most;
}

Task task_of(const JsonValue& goal, const Parts& parts, std::string_view player, const std::vector<Rival>& rivals) {
    Task t;
    t.id = text_in(goal, "id");
    t.card = Card::by_hand;
    t.must = text_in(goal, "need") != "optional";
    const JsonValue* when = goal.find("when");
    if (when == nullptr || !only(goal, {"id", "need", "when", "hold_turns", "until_turn", "points"})) {
        return t;
    }
    Task known = t;
    // False when there is a number the page cannot show, one for each level for example.
    const auto turns = [&](std::string_view name, int& to) {
        if (goal.find(name) == nullptr) {
            return true;
        }
        const auto value = whole_in(goal, name);
        to = value && in_range(*value, kMostTurns) ? static_cast<int>(*value) : to;
        return value && in_range(*value, kMostTurns);
    };
    if (!turns("hold_turns", known.hold) || !turns("until_turn", known.until)) {
        return t;
    }
    const auto amount = [&](std::string_view name, int most) {
        const auto value = whole_in(*when, name);
        known.count = value && in_range(*value, most) ? static_cast<int>(*value) : 0;
        return known.count > 0;
    };
    const auto opponent = [&](std::string_view name) {
        known.rival = text_in(*when, name);
        return std::ranges::find(rivals, known.rival, &Rival::id) != rivals.end();
    };
    const std::string is = text_in(*when, "is");
    bool ours = false;
    if (is == "owns_systems") {
        known.card = Card::hold;
        ours = amount("count", kMostMoney);  // more than any galaxy has is read, too: the advice says so (#2821)
    } else if (is == "owns_star") {
        known.card = Card::settle;
        known.place = text_in(*when, "place");
        const std::vector<JsonValue>& places = list_in(*parts.map, "places");
        if (const std::size_t at = index_of(places, known.place);
            at != kNoIndex && !text_in(places[at], "name").empty()) {
            known.star = static_cast<int>(whole_in(places[at], "star").value_or(-1));
            known.name = word_of(parts, text_in(places[at], "name"));
            ours = true;
        }
    } else if (is == "eliminated") {
        known.card = Card::destroy;
        ours = opponent("who");
    } else if (is == "treaty") {
        known.card = Card::ally;
        const auto treaty = std::ranges::find(kTreaties, text_in(*when, "treaty"), &TreatyName::name);
        ours = opponent("whom") && treaty != kTreaties.end();
        known.treaty = treaty != kTreaties.end() ? treaty->kind : known.treaty;
    } else if (is == "turn_reached") {
        known.card = Card::survive;
        ours = amount("turn", kMostTurns);
    } else if (is == "treasury") {
        known.card = Card::money;
        ours = amount("at_least", kMostMoney);
    }
    // Only a condition the guide would write in the same way: anything more would be lost.
    return ours && same_json(condition_of(known, player), *when) ? known : t;
}

// ---- the opponents ----
// What a strength does at the start of the map.
std::vector<JsonValue> effects_of(const Rival& r) {
    std::vector<JsonValue> out;
    if (r.strength == Strength::weak) {
        out.push_back(object_of({{"do", text_value("remove_ships")}, {"who", text_value(r.id)}}));
    } else if (r.strength == Strength::strong) {
        out.push_back(object_of(
            {{"do", text_value("give_money")}, {"who", text_value(r.id)}, {"amount", number_value(kStrongMoney)}}));
        out.push_back(object_of({{"do", text_value("create_ships")},
                                 {"who", text_value(r.id)},
                                 {"place", text_value(home_place(r))},
                                 {"design", text_value(kSettlers)}}));
    }
    return out;
}

// The effects at the start of the map that make this opponent as strong as it is, by their number in the list; empty
// when not all of them are there.
std::vector<std::size_t> strength_in(const std::vector<JsonValue>& effects, const Rival& r) {
    std::vector<std::size_t> out;
    for (const JsonValue& wanted : effects_of(r)) {
        for (std::size_t i = 0; i < effects.size(); ++i) {
            if (same_json(effects[i], wanted) && std::ranges::find(out, i) == out.end()) {
                out.push_back(i);
                break;
            }
        }
    }
    return out.size() == effects_of(r).size() ? out : std::vector<std::size_t>{};
}
// The place at which the ships of a strong opponent begin, as the file has it.
std::string settlers_place(const std::vector<JsonValue>& effects, const std::string& rival) {
    for (const JsonValue& e : effects) {
        if (text_in(e, "do") == "create_ships" && text_in(e, "who") == rival && text_in(e, "design") == kSettlers) {
            return text_in(e, "place");
        }
    }
    return {};
}

// What a star of the map is needed for.
struct NamedSite {
    std::string id{};
    int star = -1;
    std::optional<std::string> name{};
};
std::vector<NamedSite> sites_of(const Plan& plan) {
    std::vector<NamedSite> out;
    for (const Rival& r : plan.rivals) {
        if (r.strength == Strength::strong && r.place.empty()) {
            out.push_back({.id = home_place(r), .star = r.home});
        }
    }
    for (const Task& t : plan.tasks) {
        // Two goals may be about one place.
        if (t.card == Card::settle && std::ranges::find(out, t.place, &NamedSite::id) == out.end()) {
            out.push_back({.id = t.place, .star = t.star, .name = t.name});
        }
    }
    for (const Site& s : plan.places) {
        if (std::ranges::find(out, s.id, &NamedSite::id) == out.end()) {
            out.push_back({.id = s.id, .star = s.star});
        }
    }
    return out;
}

Words more_than_the_guide() {
    return {"This campaign has more in it than the guide can show. It can be played; it is changed in its files.",
            "In dieser Kampagne steckt mehr, als der Assistent zeigen kann. Spielen geht; geändert wird sie in ihren "
            "Dateien."};
}

// Whether an effect ends the map with something else than a defeat.
bool wins_by_event(const JsonValue& v) {
    if (text_in(v, "do") == "end_map" && !text_in(v, "outcome").empty() && text_in(v, "outcome") != "lost") {
        return true;
    }
    return std::ranges::any_of(v.items, wins_by_event) || std::ranges::any_of(v.members, [](const JsonMember& member) {
               const auto& [name, value] = member;
               return wins_by_event(value);
           });
}

// The file before anything is chosen.
constexpr std::string_view kSkeleton = R"({
  "format": "openmoo2-campaign",
  "format_version": "1.0",
  "package": {
    "id": "%ID%",
    "version": "1.0.0",
    "title": "title",
    "authors": [{ "name": "%AUTHOR%", "role": "author" }],
    "licence": "%LICENCE%",
    "languages": ["%LANGUAGE%"],
    "default_language": "%LANGUAGE%"
  },
  "start": "map",
  "player": { "race": 0 },
  "rules": { "preset": "recommended" },
  "nodes": [
    {
      "id": "map",
      "kind": "map",
      "title": "title",
      "galaxy": { "source": "generated", "seed": 0, "size": 0, "age": 1, "tech_level": 1 },
      "empires": [{ "id": "player", "control": "human" }],
      "places": [],
      "designs": [],
      "at_start": [],
      "briefing": { "pages": [{ "text": "map.briefing" }] },
      "goals": [],
      "links": [{ "on": "won", "to": "end" }]
    },
    {
      "id": "end",
      "kind": "ending",
      "title": "end.title",
      "result": "victory",
      "epilogue": [{ "text": "end.text" }]
    }
  ]
})";

std::string replaced(std::string text, std::string_view what, std::string_view with) {
    for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size())) {
        text.replace(at, what.size(), with);
    }
    return text;
}

// Collects the commands that lead from one plan to another. Each is looked at after those before it.
class Changes {
public:
    Changes(const Document& document, const Parts& parts, const Plan& from, const Plan& to)
        : document_(document),
          parts_(parts),
          from_(from),
          to_(to),
          player_(text_in(list_in(*parts.map, "empires").front(), "id")),
          map_{std::string{kMain}, std::string{kStations}, parts.map_at} {}

    std::vector<Command> all() {
        if (from_.title != to_.title) {
            put(title_text(document_, &names_), to_.title);
        }
        if (from_.begin != to_.begin) {
            put_own(begin_named(document_, to_.map), to_.begin);
        }
        if (from_.end != to_.end && parts_.ending != nullptr) {
            put_own(end_named(document_, to_.map), to_.end);
        }
        if (from_.race != to_.race) {
            out_.push_back(
                set_value({std::string{kMain}, std::string{"player"}, std::string{"race"}}, number_value(to_.race)));
        }
        galaxy();
        tasks();
        empires();
        strengths();
        sites();
        return std::move(out_);
    }

private:
    [[nodiscard]] Path in_map(std::initializer_list<Step> more) const {
        Path out = map_;
        out.insert(out.end(), more.begin(), more.end());
        return out;
    }
    // The name of the text for a new place: another map may have a place with the same id.
    [[nodiscard]] std::string free_name(const std::string& place) const {
        std::string name = std::format("place.{}", place);
        const std::string base = std::format("{}.{}", to_.map, name);
        for (int n = 1; has_text(document_, name); ++n) {
            name = n == 1 ? base : std::format("{}.{}", base, n);
        }
        return name;
    }
    void put_word(const std::string& name, const std::string& text) {
        out_.push_back(set_value({parts_.words_file, name}, text_value(text)));
    }
    // A text that another part may share.
    void put_own(const Path& named, const std::string& text) { put(own_text(document_, named, {}, &names_), text); }
    void put(OwnText own, const std::string& text) {
        std::ranges::move(own.before, std::back_inserter(out_));
        if (!own.at.empty()) {
            out_.push_back(set_value(std::move(own.at), text_value(text)));
        }
    }
    // A list that a file written by hand may lack.
    void need_list(const std::string& name) {
        if (parts_.map->find(name) == nullptr && std::ranges::find(made_, name) == made_.end()) {
            out_.push_back(set_value(in_map({name}), list_of()));
            made_.push_back(name);
        }
    }

    void galaxy() {
        const auto set = [&](const std::string& name, JsonValue value) {
            out_.push_back(set_value(in_map({std::string{"galaxy"}, name}), std::move(value)));
        };
        if (from_.seed != to_.seed) {
            set("seed", number_value(to_.seed));
        }
        if (from_.size != to_.size) {
            set("size", number_value(to_.size));
        }
        if (from_.fingerprint == to_.fingerprint) {
            return;
        }
        if (to_.fingerprint.empty()) {
            out_.push_back(erase_value(in_map({std::string{"galaxy"}, std::string{"fingerprint"}})));
        } else {
            set("fingerprint", text_value(to_.fingerprint));
        }
    }

    void tasks() {
        need_list("goals");
        std::size_t left = from_.tasks.size();
        for (std::size_t i = from_.tasks.size(); i-- > 0;) {
            if (std::ranges::find(to_.tasks, from_.tasks[i].id, &Task::id) == to_.tasks.end()) {
                out_.push_back(erase_value(in_map({std::string{"goals"}, i})));
                --left;
            }
        }
        // Those that stay keep their order, so the number among them is the place in the file.
        std::size_t at = 0;
        for (const Task& before : from_.tasks) {
            const auto now = std::ranges::find(to_.tasks, before.id, &Task::id);
            if (now != to_.tasks.end()) {
                change_task(at++, before, *now);
            }
        }
        for (const Task& t : to_.tasks) {
            if (std::ranges::find(from_.tasks, t.id, &Task::id) != from_.tasks.end()) {
                continue;
            }
            std::vector<Member> goal{{"id", text_value(t.id)},
                                     {"need", text_value(t.must ? "required" : "optional")},
                                     {"when", condition_of(t, player_)}};
            if (t.hold > 1) {
                goal.emplace_back("hold_turns", number_value(t.hold));
            }
            if (t.until > 0) {
                goal.emplace_back("until_turn", number_value(t.until));
            }
            out_.push_back(insert_value(in_map({std::string{"goals"}, left++}), object_of(std::move(goal))));
        }
    }
    void change_task(std::size_t at, const Task& before, const Task& now) {
        const auto place = [&](const std::string& name) { return in_map({std::string{"goals"}, at, name}); };
        if (before.must != now.must) {
            out_.push_back(set_value(place("need"), text_value(now.must ? "required" : "optional")));
        }
        if (now.card == Card::by_hand) {
            return;
        }
        if (JsonValue when = condition_of(now, player_); !same_json(when, condition_of(before, player_))) {
            out_.push_back(set_value(place("when"), std::move(when)));
        }
        const std::vector<JsonValue>& goals = list_in(*parts_.map, "goals");
        const JsonValue& goal = goals[index_of(goals, before.id)];
        // A number that says nothing (one turn, no limit) is left out.
        const auto number = [&](const std::string& name, int was, int is, int nothing) {
            if (was == is) {
                return;
            }
            if (is > nothing) {
                out_.push_back(set_value(place(name), number_value(is)));
            } else if (goal.find(name) != nullptr) {
                out_.push_back(erase_value(place(name)));
            }
        };
        number("hold_turns", before.hold, now.hold, 1);
        number("until_turn", before.until, now.until, 0);
    }

    void empires() {
        std::size_t left = from_.rivals.size() + 1;  // the first one is the player
        for (std::size_t i = from_.rivals.size(); i-- > 0;) {
            if (std::ranges::find(to_.rivals, from_.rivals[i].id, &Rival::id) == to_.rivals.end()) {
                out_.push_back(erase_value(in_map({std::string{"empires"}, i + 1})));
                --left;
            }
        }
        std::size_t at = 1;
        for (const Rival& before : from_.rivals) {
            const auto now = std::ranges::find(to_.rivals, before.id, &Rival::id);
            if (now == to_.rivals.end()) {
                continue;
            }
            if (now->race != before.race) {
                out_.push_back(
                    set_value(in_map({std::string{"empires"}, at, std::string{"race"}}), number_value(now->race)));
            }
            ++at;
        }
        for (const Rival& r : to_.rivals) {
            if (std::ranges::find(from_.rivals, r.id, &Rival::id) == from_.rivals.end()) {
                out_.push_back(insert_value(in_map({std::string{"empires"}, left++}),
                                            object_of({{"id", text_value(r.id)},
                                                       {"control", text_value("computer")},
                                                       {"race", number_value(r.race)}})));
            }
        }
    }

    // What the opponents have at the start: the effects of one whose strength changes go, and the new ones come.
    void strengths() {
        const auto same = [](const std::vector<Rival>& list, const Rival& r) {
            const auto found = std::ranges::find(list, r.id, &Rival::id);
            return found != list.end() && found->strength == r.strength && found->place == r.place;
        };
        const std::vector<JsonValue>& effects = list_in(*parts_.map, "at_start");
        std::size_t left = effects.size();
        std::vector<std::size_t> gone;
        for (const Rival& r : from_.rivals) {
            if (!same(to_.rivals, r)) {
                std::ranges::copy(strength_in(effects, r), std::back_inserter(gone));
            }
        }
        std::ranges::sort(gone, std::greater{});
        for (const std::size_t i : gone) {  // whatever else an author gives this opponent stays
            out_.push_back(erase_value(in_map({std::string{"at_start"}, i})));
            --left;
        }
        const auto strong = [](const Plan& p) {
            return std::ranges::find(p.rivals, Strength::strong, &Rival::strength) != p.rivals.end();
        };
        const std::vector<JsonValue>& designs = list_in(*parts_.map, "designs");
        const std::size_t design = index_of(designs, kSettlers);
        if (strong(to_) && design == kNoIndex) {
            need_list("designs");
            out_.push_back(
                insert_value(in_map({std::string{"designs"}, designs.size()}),
                             object_of({{"id", text_value(kSettlers)}, {"kind", text_value("colony_ship")}})));
        } else if (!strong(to_) && strong(from_) && design != kNoIndex && talked_of({"design"}, kSettlers) == 0 &&
                   uses_of(*parts_.map, {"design", "reserve"}, kSettlers) ==
                       static_cast<std::size_t>(std::ranges::count(from_.rivals, Strength::strong, &Rival::strength))) {
            out_.push_back(erase_value(in_map({std::string{"designs"}, design})));
        }
        for (const Rival& r : to_.rivals) {
            if (same(from_.rivals, r)) {
                continue;
            }
            for (JsonValue& effect : effects_of(r)) {
                need_list("at_start");
                out_.push_back(insert_value(in_map({std::string{"at_start"}, left++}), std::move(effect)));
            }
        }
    }

    // The stars the goals and the opponents need, with their names.
    void sites() {
        const std::vector<NamedSite> before = sites_of(from_), now = sites_of(to_);
        const std::vector<JsonValue>& places = list_in(*parts_.map, "places");
        std::vector<std::string> order;  // the ids as they stand after the commands so far
        for (const JsonValue& p : places) {
            order.push_back(text_in(p, "id"));
        }
        for (std::size_t i = places.size(); i-- > 0;) {
            if (std::ranges::find(before, order[i], &NamedSite::id) == before.end() ||
                std::ranges::find(now, order[i], &NamedSite::id) != now.end() || spoken_of(order[i])) {
                continue;
            }
            out_.push_back(erase_value(in_map({std::string{"places"}, i})));
            order.erase(order.begin() + static_cast<std::ptrdiff_t>(i));
            if (const std::string name = text_in(places[i], "name");
                !name.empty() && uses_of_text(document_, name) == 1) {
                erase_text(document_, name, out_);
            }
        }
        for (const NamedSite& s : now) {
            const auto at = static_cast<std::size_t>(std::ranges::find(order, s.id) - order.begin());
            if (at == order.size()) {
                need_list("places");
                std::vector<Member> place{{"id", text_value(s.id)}, {"star", number_value(std::max(s.star, 0))}};
                if (s.name) {
                    const std::string name = free_name(s.id);
                    place.emplace_back("name", text_value(name));
                    put_word(name, *s.name);
                }
                out_.push_back(insert_value(in_map({std::string{"places"}, at}), object_of(std::move(place))));
                order.push_back(s.id);
                continue;
            }
            const auto was = std::ranges::find(before, s.id, &NamedSite::id);
            if (was == before.end() || was->star != s.star) {
                out_.push_back(set_value(in_map({std::string{"places"}, at, std::string{"star"}}),
                                         number_value(std::max(s.star, 0))));
            }
            if (was != before.end() && s.name && was->name != s.name) {
                // The place may have moved in its list by the commands so far.
                OwnText own = own_text(document_, name_named(document_, s.id, to_.map), {}, &names_);
                if (!own.before.empty()) {
                    own.before.front().at = in_map({std::string{"places"}, at, std::string{"name"}});
                }
                std::ranges::move(own.before, std::back_inserter(out_));
                if (!own.at.empty()) {
                    out_.push_back(set_value(std::move(own.at), text_value(*s.name)));
                }
            }
        }
    }

    // Whether an event, or anything else but the goals and opponents of the guide, speaks of a place.
    [[nodiscard]] bool spoken_of(const std::string& place) const {
        std::size_t known = 0;
        for (const Task& t : from_.tasks) {
            known += t.card == Card::settle && t.place == place ? std::size_t{1} : std::size_t{0};
        }
        for (const Rival& r : from_.rivals) {
            known += r.strength == Strength::strong && home_place(r) == place ? std::size_t{1} : std::size_t{0};
        }
        return uses_of(*parts_.map, {"place", "look_at"}, place) > known || talked_of({"place", "look_at"}, place) > 0;
    }

    // How often the scenes of the campaign name an id: an answer of a talk keeps what it speaks of, too.
    [[nodiscard]] std::size_t talked_of(std::initializer_list<std::string_view> members, std::string_view id) const {
        std::size_t out = 0;
        for (const JsonValue* s : scenes_holding(*parts_.file, parts_.map_at, *parts_.map)) {
            out += uses_of(*s, members, id);
        }
        return out;
    }

    const Document& document_;
    const Parts& parts_;
    const Plan& from_;
    const Plan& to_;
    std::string player_;
    Path map_;
    std::vector<Command> out_{};
    std::vector<std::string> made_{};
    Ids names_{};  // of texts that are made by these commands
};

}  // namespace

std::string free_id(std::string_view base, const std::vector<std::string>& taken) {
    std::string id{base};
    for (int n = 2; std::ranges::find(taken, id) != taken.end(); ++n) {
        id = std::format("{}_{}", base, n);
    }
    return id;
}

Expected<Document, Words> new_document(const Plan& plan, std::string_view id) {
    const bool german = plan.language == "de";
    std::string file = replaced(std::string{kSkeleton}, "%LANGUAGE%", plan.language);
    file = replaced(std::move(file), "%ID%", id);
    file = replaced(std::move(file), "%AUTHOR%", german ? "Autor" : "Author");
    file = replaced(std::move(file), "%LICENCE%", german ? "noch nicht gewählt" : "not chosen yet");
    campaign::PackageFiles files;
    files.files.emplace_back(std::string{kMain}, std::move(file));
    files.files.emplace_back(campaign::text_file_name(plan.language),
                             std::format(R"({{"title": "", "map.briefing": "", "end.title": {}, "end.text": ""}})",
                                         json_string(german ? "Das Ende" : "The end")));
    auto document = Document::open(files);
    if (!document) {
        return Unexpected<Words>{
            {campaign::sentences_of(document.error()), campaign::sentences_of(document.error(), true)}};
    }
    Plan first = plan;
    first.map = "map";  // the only one here, whatever it is called where the plan comes from (#2820)
    if (const auto changed = change_plan(*document, "new", first); !changed) {
        return Unexpected<Words>{changed.error()};
    }
    auto fresh = Document::open(document->files());  // without the step
    if (!fresh) {
        return Unexpected<Words>{{campaign::sentences_of(fresh.error()), campaign::sentences_of(fresh.error(), true)}};
    }
    return std::move(*fresh);
}

Plan galaxy_plan(Plan plan) {
    plan.title = plan.begin = plan.end = "-";
    plan.fingerprint.clear();
    plan.places.clear();
    plan.tasks = {{.id = "goal", .card = Card::survive, .count = 1}};
    int number = 0;
    for (Rival& r : plan.rivals) {
        r = {.id = std::format("rival_{}", ++number), .race = r.race};
    }
    return plan;
}

Expected<Plan, Words> read_plan(const Document& document, std::string_view station) {
    const Parts p = parts_of(document, station);
    const auto refuse = [] { return Unexpected<Words>{more_than_the_guide()}; };
    if (p.file == nullptr || p.package == nullptr || p.map == nullptr || p.words == nullptr) {
        return refuse();
    }
    const JsonValue* galaxy = p.map->find("galaxy");
    const JsonValue* player = p.file->find("player");
    const std::vector<JsonValue>& empires = list_in(*p.map, "empires");
    if (galaxy == nullptr || player == nullptr || !whole_in(*player, "race") || empires.empty() ||
        empires.size() > kMostRivals + 1 || text_in(empires.front(), "control") != "human") {
        return refuse();
    }
    // Technologies given or taken by hand are meant for that people: another one from the guide would get them (#2742).
    if (std::ranges::any_of(
            empires, [](const JsonValue& e) { return e.find("knows") != nullptr || e.find("lacks") != nullptr; })) {
        return refuse();
    }
    if (!only(*p.map, {"id",
                       "kind",
                       "title",
                       "at",
                       "galaxy",
                       "empires",
                       "places",
                       "designs",
                       "at_start",
                       "briefing",
                       "goals",
                       "links",
                       "failures",
                       "triggers",
                       "usual_victory",
                       "play_on",
                       "medals",
                       "bring",
                       "reserved_leaders",
                       "result_lines"}) ||
        !only(*galaxy, {"source", "seed", "size", "age", "tech_level", "fingerprint"}) ||
        text_in(*galaxy, "source") != "generated" || whole_in(*galaxy, "age") != 1 ||
        whole_in(*galaxy, "tech_level") != 1 || page_text(briefing_of(*p.map)).empty()) {
        return refuse();
    }
    // What should be a list and is none (a slip by hand) stays as it is: nothing can be put into it.
    const auto list = [&](std::string_view name, bool needed) {
        const JsonValue* v = p.map->find(name);
        return v != nullptr ? v->is_array() : !needed;
    };
    if (!list("goals", true) || !list("places", false) || !list("at_start", false) || !list("links", false)) {
        return refuse();
    }
    // The game takes no more of them, and each may get a repair with a whole plan in it.
    if (list_in(*p.map, "goals").size() > campaign::kMaxGoals) {
        return refuse();
    }
    const auto seed = whole_in(*galaxy, "seed"), size = whole_in(*galaxy, "size");
    if (!seed || *seed < 0 || *seed > std::int64_t{0xFFFFFFFF} || !size || *size < 0 || *size > 3) {
        return refuse();
    }
    Plan out;
    out.map = text_in(*p.map, "id");
    out.ends = p.ending != nullptr;
    out.language = text_in(*p.package, "default_language");
    out.title = word_of(p, text_in(*p.package, "title"));
    out.begin = word_of(p, page_text(briefing_of(*p.map)));
    out.end = out.ends ? word_of(p, page_text(list_in(*p.ending, "epilogue"))) : std::string{};
    out.race = static_cast<int>(*whole_in(*player, "race"));
    out.size = static_cast<int>(*size);
    out.seed = static_cast<std::uint32_t>(*seed);
    out.fingerprint = text_in(*galaxy, "fingerprint");
    // The opponents, and what they have at the start: only what one of the three strengths does.
    const std::vector<JsonValue>& effects = list_in(*p.map, "at_start");
    const std::vector<JsonValue>& places = list_in(*p.map, "places");
    for (std::size_t i = 1; i < empires.size(); ++i) {
        Rival r{.id = text_in(empires[i], "id"), .race = static_cast<int>(whole_in(empires[i], "race").value_or(-1))};
        // One of the three strengths; what an author gives it beside that belongs to the events.
        const std::string begins = settlers_place(effects, r.id);
        r.place = begins == home_place(r) ? std::string{} : begins;
        r.strength = Strength::strong;
        if (strength_in(effects, r).empty()) {
            r.strength = Strength::weak;
            r.strength = strength_in(effects, r).empty() ? Strength::equal : Strength::weak;
        }
        if (r.strength != Strength::strong) {
            r.place.clear();
        } else if (const std::size_t at = index_of(places, home_place(r)); at != kNoIndex) {
            r.home = static_cast<int>(whole_in(places[at], "star").value_or(-1));
        }
        out.rivals.push_back(std::move(r));
    }
    for (const JsonValue& goal : list_in(*p.map, "goals")) {
        out.tasks.push_back(task_of(goal, p, text_in(empires.front(), "id"), out.rivals));
    }
    for (const JsonValue& place : places) {
        const std::string id = text_in(place, "id");
        const auto star = whole_in(place, "star");
        const bool of_goal =
            std::ranges::any_of(out.tasks, [&](const Task& t) { return t.card == Card::settle && t.place == id; });
        const bool of_rival = std::ranges::any_of(out.rivals, [&](const Rival& r) {
            return r.strength == Strength::strong && r.place.empty() && home_place(r) == id;
        });
        constexpr std::int64_t kFarthest = 999;
        if (!id.empty() && star && *star >= 0 && *star <= kFarthest && !of_goal && !of_rival) {
            out.places.push_back({id, static_cast<int>(*star)});
        }
    }
    out.other_victory =
        text_in(*p.map, "usual_victory") == "wins_map" || p.file->find("script") != nullptr || wins_by_event(*p.map);
    return out;
}

Expected<std::vector<Command>, Words> plan_changes(const Document& document, const Plan& to) {
    const auto from = read_plan(document, to.map);
    if (!from) {
        return Unexpected<Words>{from.error()};
    }
    const Parts parts = parts_of(document, to.map);
    return Changes{document, parts, *from, to}.all();
}

ChangeResult change_plan(Document& document, std::string step, const Plan& to) {
    auto commands = plan_changes(document, to);
    if (!commands) {
        return Unexpected<Words>{commands.error()};
    }
    return commands->empty() ? ChangeResult{std::monostate{}} : document.change(std::move(step), std::move(*commands));
}

Path title_path(const Document& document) {
    const Parts p = parts_of(document, {});
    const std::string name = p.package != nullptr ? text_in(*p.package, "title") : std::string{};
    return p.words_file.empty() || name.empty() ? Path{} : Path{p.words_file, name};
}
Path begin_named(const Document& document, std::string_view map) {
    const Parts p = parts_of(document, map);
    return p.map != nullptr && !page_text(briefing_of(*p.map)).empty()
               ? Path{std::string{kMain},   std::string{kStations}, p.map_at,           std::string{"briefing"},
                      std::string{"pages"}, std::size_t{0},         std::string{"text"}}
               : Path{};
}
Path end_named(const Document& document, std::string_view map) {
    const Parts p = parts_of(document, map);
    if (p.ending == nullptr) {
        return {};
    }
    const auto at = static_cast<std::size_t>(p.ending - list_in(*p.file, kStations).data());
    return {std::string{kMain},      std::string{kStations}, at,
            std::string{"epilogue"}, std::size_t{0},         std::string{"text"}};
}
std::vector<Path> end_pages_named(const Document& document, std::string_view map) {
    const Parts p = parts_of(document, map);
    std::vector<Path> out;
    if (p.paged == nullptr) {
        return out;
    }
    const auto at = static_cast<std::size_t>(p.paged - list_in(*p.file, kStations).data());
    const std::vector<JsonValue>& pages = list_in(*p.paged, "epilogue");
    for (std::size_t n = 0; n < pages.size(); ++n) {
        if (!text_in(pages[n], "text").empty()) {
            out.push_back(
                {std::string{kMain}, std::string{kStations}, at, std::string{"epilogue"}, n, std::string{"text"}});
        }
    }
    return out;
}
Path name_named(const Document& document, std::string_view place, std::string_view map) {
    const Parts p = parts_of(document, map);
    const std::size_t at = p.map != nullptr ? index_of(list_in(*p.map, "places"), place) : kNoIndex;
    return at != kNoIndex ? Path{std::string{kMain}, std::string{kStations}, p.map_at, std::string{"places"}, at,
                                 std::string{"name"}}
                          : Path{};
}

}  // namespace openmoo2::editor
