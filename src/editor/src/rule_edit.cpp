// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/rule_edit.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <set>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/ids.hpp"
#include "own_text.hpp"
#include "rule_parts.hpp"

namespace openmoo2::editor {

using namespace parts;
using namespace rule_parts;

namespace {

using campaign::kMaxConditions, campaign::kMaxEffects, campaign::kMaxParts, campaign::kMaxPlaces, campaign::kMaxDesigns;

RuleResult refuse(std::string en, std::string de) {
    return Unexpected<Words>{Words{std::move(en), std::move(de)}};
}
RuleResult not_there() {
    return refuse("This part is not there any more.", "Diesen Teil gibt es nicht mehr.");
}

// Sets a member; a new one comes to the end.
void put(JsonValue& v, std::string_view name, JsonValue value) {
    for (auto& [called, old] : v.members) {
        if (called == name) {
            old = std::move(value);
            return;
        }
    }
    v.members.push_back({std::string{name}, std::move(value)});
}
void take(JsonValue& v, std::string_view name) {
    std::erase_if(v.members, [&](const JsonMember& member) {
        const auto& [called, value] = member;
        return called == name;
    });
}
JsonValue* member_of(JsonValue& v, std::string_view name) {
    for (auto& [called, value] : v.members) {
        if (called == name) {
            return &value;
        }
    }
    return nullptr;
}

// Calls `use(name, value)` for every member below a value that is a string.
template <class F>
void each_string(const JsonValue& v, F&& use) {
    for (const JsonValue& item : v.items) {
        each_string(item, use);
    }
    for (const auto& [called, value] : v.members) {
        if (value.is_string()) {
            use(std::string_view{called}, value.string);
        }
        each_string(value, use);
    }
}
std::set<std::string> named_by(const JsonValue& v, std::initializer_list<std::string_view> members) {
    std::set<std::string> out;
    each_string(v, [&](std::string_view name, const std::string& value) {
        if (std::ranges::find(members, name) != members.end()) {
            out.insert(value);
        }
    });
    return out;
}

std::size_t conditions_in(const JsonValue& v) {
    std::size_t out = v.is_object() && v.find("is") != nullptr ? std::size_t{1} : std::size_t{0};
    for (const std::string_view name : {"all", "any", "some"}) {
        for (const JsonValue& part : list_in(v, name)) {
            out += conditions_in(part);
        }
        out += list_in(v, name).empty() ? std::size_t{0} : std::size_t{1};
    }
    const JsonValue* no = v.find("not");
    return no != nullptr ? out + 1 + conditions_in(*no) : out;
}
// So many levels of conditions, as the game's reader counts them.
int levels_in(const JsonValue& v) {
    int deepest = 0;
    for (const std::string_view name : {"all", "any", "some"}) {
        for (const JsonValue& part : list_in(v, name)) {
            deepest = std::max(deepest, levels_in(part));
        }
    }
    const JsonValue* no = v.find("not");
    return 1 + (no != nullptr ? std::max(deepest, levels_in(*no)) : deepest);
}

Path parent_of(const Path& path, std::size_t steps) {
    return path.size() < steps ? Path{} : Path{path.begin(), path.end() - static_cast<std::ptrdiff_t>(steps)};
}
// The number at the end of a path, and the list it counts in.
std::optional<std::size_t> number_at_end(const Path& path) {
    const auto* at = path.empty() ? nullptr : std::get_if<std::size_t>(&path.back());
    return at != nullptr ? std::optional{*at} : std::nullopt;
}
bool is_named(const Step& step, std::string_view name) {
    const auto* text = std::get_if<std::string>(&step);
    return text != nullptr && *text == name;
}

// How many of these: never more than there are.
void fit_count(JsonValue& group) {
    const auto most = static_cast<std::int64_t>(list_in(group, "some").size());
    if (JsonValue* count = member_of(group, "count")) {
        if (count->is_integer()) {
            count->integer = std::clamp<std::int64_t>(count->integer, 1, std::max<std::int64_t>(most, 1));
        }
        for (auto& [called, value] : count->members) {
            if (value.is_integer()) {
                value.integer = std::clamp<std::int64_t>(value.integer, 1, std::max<std::int64_t>(most, 1));
            }
        }
    }
}

}  // namespace

// ---- what differs ----

void changes_between(const JsonValue& from, const JsonValue& to, const Path& at, std::vector<Command>& out) {
    if (same_json(from, to)) {
        return;
    }
    if (from.is_object() && to.is_object()) {
        // Members that stay keep their order; one that goes is taken out, a new one comes to the end.
        std::vector<std::string_view> before, after;
        for (const auto& [called, value] : from.members) {
            if (to.find(called) != nullptr) {
                before.push_back(called);
            }
        }
        for (const auto& [called, value] : to.members) {
            if (from.find(called) != nullptr) {
                after.push_back(called);
            }
        }
        const bool at_end =
            std::equal(before.begin(), before.end(), to.members.begin(), to.members.begin() + std::ssize(after),
                       [](std::string_view name, const JsonMember& member) {
                           const auto& [called, value] = member;
                           return called == name;
                       });
        if (before == after && at_end && !before.empty()) {
            for (const auto& [called, value] : from.members) {
                if (to.find(called) == nullptr) {
                    out.push_back(erase_value(longer(at, {std::string{called}})));
                }
            }
            for (const auto& [called, value] : to.members) {
                const JsonValue* old = from.find(called);
                const Path here = longer(at, {std::string{called}});
                if (old != nullptr) {
                    changes_between(*old, value, here, out);
                } else {
                    out.push_back(set_value(here, value));
                }
            }
            return;
        }
    }
    if (from.is_array() && to.is_array()) {
        const std::size_t was = from.items.size(), is = to.items.size();
        if (was == is) {
            for (std::size_t i = 0; i < is; ++i) {
                changes_between(from.items[i], to.items[i], longer(at, {i}), out);
            }
            return;
        }
        // One more or one less at one place.
        std::size_t same = 0;
        while (same < std::min(was, is) && same_json(from.items[same], to.items[same])) {
            ++same;
        }
        const auto rest_is_same = [&](std::size_t skip_from, std::size_t skip_to) {
            return std::equal(from.items.begin() + static_cast<std::ptrdiff_t>(skip_from), from.items.end(),
                              to.items.begin() + static_cast<std::ptrdiff_t>(skip_to), to.items.end(), same_json);
        };
        if (is == was + 1 && rest_is_same(same, same + 1)) {
            out.push_back(insert_value(longer(at, {same}), to.items[same]));
            return;
        }
        if (was == is + 1 && rest_is_same(same + 1, same)) {
            out.push_back(erase_value(longer(at, {same})));
            return;
        }
    }
    out.push_back(set_value(at, to));
}

// ---- one step ----

// A copy of the map and of what the campaign remembers, on which a step works.
class RuleEdit::Draft {
public:
    explicit Draft(const RuleEdit& edit) : edit_(edit), document_(edit.document_) {
        const auto [node, found] = map_of(document_, edit.station_);
        node_ = node;
        if (found != nullptr) {
            map = *found;
            there_ = true;
        }
        if (const JsonValue* list = document_.find({std::string{kMain}, std::string{"variables"}})) {
            variables_ = *list;
        }
        words_file_ = words_file_of(document_);
        const JsonValue* package = document_.find({std::string{kMain}, std::string{"package"}});
        german = package != nullptr && text_in(*package, "default_language") == "de";
        script_ = has_script(document_);
    }
    [[nodiscard]] bool there() const noexcept { return there_; }
    [[nodiscard]] bool has_words() const { return !words_file_.empty() && document_.find({words_file_}) != nullptr; }

    // The list of a kind, made when the map has none; null = something else stands there, by hand.
    JsonValue* list(std::string_view name) {
        if (map.find(name) == nullptr) {
            map.members.push_back({std::string{name}, list_of()});
        }
        JsonValue* out = member_of(map, name);
        return out->is_array() ? out : nullptr;
    }

    // ---- values a new part begins with ----
    [[nodiscard]] std::string human() const {
        for (const JsonValue& e : list_in(map, "empires")) {
            if (text_in(e, "control") == "human") {
                return text_in(e, "id");
            }
        }
        return {};
    }
    [[nodiscard]] std::string rival() const {
        for (const JsonValue& e : list_in(map, "empires")) {
            if (text_in(e, "control") != "human") {
                return text_in(e, "id");
            }
        }
        return {};
    }
    // The place at a star, a new one when it has none; "" = there is no room for one.
    std::string place_at(int star, std::string name = {}) {
        JsonValue* places = list("places");
        if (places == nullptr || star < 0) {
            return {};
        }
        std::vector<std::string> ids;
        for (const JsonValue& p : places->items) {
            if (whole_in(p, "star") == star) {
                return text_in(p, "id");
            }
            ids.push_back(text_in(p, "id"));
        }
        if (places->items.size() >= kMaxPlaces) {
            return {};
        }
        std::string id = free_id("place", ids);
        std::vector<Member> made{{"id", text_value(id)}, {"star", number_value(star)}};
        if (!name.empty() && has_words()) {
            made.emplace_back("name", text_value(new_text(std::format("place.{}", id), name)));
        }
        places->items.push_back(object_of(std::move(made)));
        return id;
    }
    // A star nobody has a place at yet and that can be settled.
    [[nodiscard]] int free_star() const {
        std::vector<int> taken;
        for (const JsonValue& p : list_in(map, "places")) {
            taken.push_back(static_cast<int>(whole_in(p, "star").value_or(-1)));
        }
        return edit_.galaxy_ != nullptr ? fitting_star(*edit_.galaxy_, taken) : -1;
    }
    std::string any_place(bool own_name) {
        const std::vector<JsonValue>& places = list_in(map, "places");
        if (!own_name && !places.empty()) {
            return text_in(places.front(), "id");
        }
        const int star = free_star();
        if (star < 0) {
            return places.empty() ? std::string{} : text_in(places.front(), "id");
        }
        std::set<std::string> names;
        const JsonValue* words = document_.find({words_file_});
        for (const JsonValue& p : places) {
            names.insert(words != nullptr ? text_in(*words, text_in(p, "name")) : std::string{});
        }
        return place_at(star, own_name ? own_place_name(german, names) : std::string{});
    }
    // A new flag or counter; its name can be typed then.
    std::string new_variable(bool counter) {
        Ids taken;
        for (const JsonValue& v : variables_.items) {
            taken.insert(text_in(v, "id"));
        }
        if (variables_.type != JsonValue::Type::array && variables_.type != JsonValue::Type::null) {
            return {};
        }
        if (variables_.items.size() >= campaign::kMaxVariables) {
            return {};
        }
        variables_.type = JsonValue::Type::array;
        const std::string id = id_from(counter ? (german ? "Zahl" : "count") : german ? "Merkposten" : "secret", taken);
        variables_.items.push_back(
            object_of({{"id", text_value(id)}, {"type", text_value(counter ? "counter" : "flag")}}));
        return id;
    }
    // Where a field of this part stands: in the part, or in the count it names; null = there is none.
    [[nodiscard]] JsonValue* place_of(JsonValue& part, const Slot& slot) {
        if (!slot.of_count) {
            return &part;
        }
        const std::size_t at = index_of(variables_.items, text_in(part, "variable"));
        return at == kNoIndex || text_in(variables_.items[at], "type") != "counter" ? nullptr : &variables_.items[at];
    }
    // The most a count is asked for, by any condition of the campaign: on every map, between them and in the talks.
    [[nodiscard]] std::int64_t asked_of(const std::string& count) const {
        const Slot& least = *condition_form("counter")->slot("at_least");
        std::int64_t out = 0;
        const auto look = [&](const auto& self, const JsonValue& v) -> void {
            if (text_in(v, "is") == "counter" && text_in(v, "variable") == count) {
                out = std::max(out, std::ranges::max(number_in(v, least).values));
            }
            for (const JsonValue& item : v.items) {
                self(self, item);
            }
            for (const JsonMember& m : v.members) {
                self(self, m.value);
            }
        };
        look(look, *document_.find({std::string{kMain}}));
        look(look, map);
        return out;
    }
    // A bar is full at a largest number above 0, and only a count with a name is shown.
    void settle_count(JsonValue& count, std::string_view member) const {
        const std::int64_t kUsualMost = std::max<std::int64_t>(10, asked_of(text_in(count, "id")));
        const auto least =
            std::max({whole_in(count, "start").value_or(0), whole_in(count, "min").value_or(0), std::int64_t{1}});
        const JsonValue* bar = count.find("bar");
        if (bar != nullptr && bar->is_bool() && bar->boolean && whole_in(count, "max").value_or(0) < 1) {
            member == "max" ? take(count, "bar") : put(count, "max", number_value(std::max(kUsualMost, least)));
        }
        if (count.find("show") == nullptr) {
            take(count, "bar");
        }
        if (const auto most = whole_in(count, "max"); member == "max" && most && *most < least) {
            put(count, "max", number_value(least));
        }
    }
    [[nodiscard]] std::string any_variable(bool counter) {
        for (const JsonValue& v : variables_.items) {
            if ((text_in(v, "type") == "counter") == counter && !text_in(v, "id").empty()) {
                return text_in(v, "id");
            }
        }
        return new_variable(counter);
    }
    // A result of the map with a way on, which begins where a victory leads.
    std::string new_result() {
        Ids taken{"won", "lost"};
        for (const JsonValue& l : list_in(map, "links")) {
            taken.insert(text_in(l, "on"));
        }
        const std::string id = id_from(german ? "anderes Ende" : "another end", taken);
        lead_result(id);
        return id;
    }
    void lead_result(const std::string& id) {
        JsonValue* links = list("links");
        if (id == "won" || id == "lost" || links == nullptr || links->items.size() >= campaign::kMaxLinks) {
            return;
        }
        std::string to;
        for (const JsonValue& l : links->items) {
            const std::string on = text_in(l, "on");
            if (on == id || (on.empty() && l.find("when") == nullptr)) {
                return;  // there is a way for it
            }
            to = to.empty() && on != "lost" ? text_in(l, "to") : to;
        }
        if (!to.empty()) {
            links->items.push_back(object_of({{"on", text_value(id)}, {"to", text_value(to)}}));
        }
    }
    std::string ready_ship(std::size_t number) {
        JsonValue* designs = list("designs");
        if (designs == nullptr) {
            return {};
        }
        const ReadyShip& ship = ready_ships()[std::min(number, ready_ships().size() - 1)];
        std::vector<std::string> ids;
        for (const JsonValue& d : designs->items) {
            if (same_json(d, design_of(ship, text_in(d, "id")))) {
                return text_in(d, "id");
            }
            ids.push_back(text_in(d, "id"));
        }
        if (designs->items.size() >= kMaxDesigns) {
            return {};
        }
        const std::string id = free_id(ship.id, ids);
        designs->items.push_back(design_of(ship, id));
        return id;
    }
    // The ships of a part that `who` cannot have become the first ready ones that fit (#2928).
    bool fitting_ship(const Path& part) {
        const JsonValue* v = inside(map, part);
        const std::string who = text_in(*v, "who");
        const std::vector<JsonValue>& designs = list_in(map, "designs");
        const std::size_t at = index_of(designs, text_in(*v, "design"));
        if (at == kNoIndex || ship_fits(map, text_in(designs[at], "kind"), who)) {
            return true;
        }
        std::size_t ready = 0;
        while (ready + 1 < ready_ships().size() && !ship_fits(map, ready_ships()[ready].kind, who)) {
            ++ready;
        }
        const std::string id = ready_ship(ready);
        if (!id.empty()) {
            put(*inside(map, part), "design", text_value(id));
        }
        return !id.empty();
    }
    std::string new_group() {
        const std::set<std::string> now = groups_of(map);
        return now.size() >= campaign::kMaxGroups ? std::string{}
                                                  : id_from(german ? "Schiffe" : "ships", Ids{now.begin(), now.end()});
    }
    // The name of a text that nothing in the campaign has.
    std::string new_text(const std::string& base, std::string_view said) {
        std::string name = base;
        for (int n = 2; has_text(document_, name) || texts_.contains(name) || uses_of_text(document_, name) != 0; ++n) {
            name = std::format("{}.{}", base, n);
        }
        texts_.insert(name);
        words_.push_back(set_value({words_file_, name}, text_value(said)));
        return name;
    }

    // Whether this event or goal waits for the one a new condition goes into, itself or through others.
    [[nodiscard]] bool waits_back(std::string_view member, const std::string& id) const {
        using Part = std::pair<std::string, std::string>;
        const JsonValue* own = within.size() > 1 ? inside(map, {within[0], within[1]}) : nullptr;
        if (own == nullptr || is_named(within[0], "failures")) {  // nothing waits for a defeat
            return false;
        }
        const Part here{is_named(within[0], "goals") ? "goal" : "event", text_in(*own, "id")};
        std::set<Part> seen;
        std::vector<Part> todo{{std::string{member}, id}};
        while (!todo.empty() && !seen.contains(here)) {
            const auto [kind, name] = todo.back();
            todo.pop_back();
            const std::vector<JsonValue>& all = list_in(map, kind == "goal" ? "goals" : "triggers");
            const std::size_t at = index_of(all, name);
            const JsonValue* when = at != kNoIndex ? all[at].find("when") : nullptr;
            if (when == nullptr) {
                continue;
            }
            for (const std::string_view next : {"event", "goal"}) {
                for (const std::string& other : named_by(*when, {next})) {
                    if (seen.insert({std::string{next}, other}).second) {
                        todo.emplace_back(std::string{next}, other);
                    }
                }
            }
        }
        return seen.contains(here);
    }
    // Whether the map is won with this goal, so that what waits for it would come too late (#2436).
    [[nodiscard]] bool wins_alone(std::string_view goal) const {
        const std::vector<JsonValue>& goals = list_in(map, "goals");
        const auto must = [](const JsonValue& g) { return text_in(g, "need") != "optional"; };
        const std::size_t at = index_of(goals, goal);
        return !new_required && at != kNoIndex && must(goals[at]) && std::ranges::count_if(goals, must) == 1;
    }
    // What a new "after" waits for: the first event, goal or scene of this map that does not wait for it in turn, and
    // not the goal that wins the map.
    [[nodiscard]] std::pair<std::string_view, std::string> any_past() const {
        for (const auto& [member, list] : {std::pair{std::string_view{"event"}, std::string_view{"triggers"}},
                                           std::pair{std::string_view{"goal"}, std::string_view{"goals"}}}) {
            const std::vector<JsonValue>& all = list_in(map, list);
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (std::string id = text_in(all[i], "id"); !id.empty() && !waits_in(within, list, i) &&
                                                            !waits_back(member, id) &&
                                                            (member != "goal" || !wins_alone(id))) {
                    return {member, std::move(id)};
                }
            }
        }
        const JsonValue& file = *document_.find({std::string{kMain}});
        const std::set<std::string> shown = scenes_shown(map, list_in(file, "scenes"));
        for (const JsonValue& s : list_in(file, "scenes")) {
            if (std::string id = text_in(s, "id"); !id.empty() && (script_ || shown.contains(id))) {
                return {"scene", std::move(id)};
            }
        }
        return {};
    }
    // Whether nothing but the goal that wins the map could come before this.
    [[nodiscard]] bool only_the_victory() const {
        const std::vector<JsonValue>& goals = list_in(map, "goals");
        for (std::size_t i = 0; i < goals.size(); ++i) {
            const std::string id = text_in(goals[i], "id");
            if (!id.empty() && !waits_in(within, "goals", i) && !waits_back("goal", id) && wins_alone(id)) {
                return true;
            }
        }
        return false;
    }
    // A name for a new event or goal: not that of one that is gone while something still speaks of it (#2321).
    [[nodiscard]] std::string new_id(std::string_view wanted, const JsonValue& list, std::string_view member) const {
        std::vector<std::string> taken;
        std::ranges::transform(list.items, std::back_inserter(taken),
                               [](const JsonValue& v) { return text_in(v, "id"); });
        std::ranges::copy(named_by(map, {member}), std::back_inserter(taken));
        std::ranges::copy(talked_of({member}), std::back_inserter(taken));
        return free_id(wanted, taken);
    }

    // A new part with everything its form needs. The fault: what is missing on this map.
    Expected<JsonValue, Words> fresh(const Form& form, std::string_view name) {
        JsonValue out = object_of({{name, text_value(form.name)}});
        const std::string player = human(), other = rival();
        const bool rival_first = form.about == About::rival;
        for (const Slot& slot : form.slots) {
            if (slot.optional) {
                continue;
            }
            if (slot.kind == SlotKind::past) {
                const auto& [member, id] = any_past();
                if (id.empty() && only_the_victory()) {
                    return Unexpected<Words>{
                        Words{"Add another event first, then you can choose the goal here, too.",
                              "Füge erst ein weiteres Ereignis hinzu, dann kannst du hier auch das Ziel wählen."}};
                }
                if (id.empty()) {
                    return Unexpected<Words>{Words{"Nothing on this map can come before this yet.",
                                                   "Auf dieser Karte kann noch nichts davor kommen."}};
                }
                put(out, member, text_value(id));
                continue;
            }
            auto value = first_value(form, slot, rival_first ? other : player, rival_first ? player : other);
            if (!value) {
                return Unexpected<Words>{value.error()};
            }
            put(out, slot.member, std::move(*value));
        }
        return out;
    }
    Expected<JsonValue, Words> first_value(const Form& form, const Slot& slot, const std::string& who,
                                           const std::string& whom) {
        const auto id = [](std::string found, std::string en, std::string de) -> Expected<JsonValue, Words> {
            if (found.empty()) {
                return Unexpected<Words>{Words{std::move(en), std::move(de)}};
            }
            return text_value(found);
        };
        switch (slot.kind) {
            case SlotKind::empire:
                return id(slot.member == "who" || slot.member == "from" ? who : whom, "This map has no such empire.",
                          "Diese Karte hat kein solches Reich.");
            case SlotKind::place:
                return id(any_place(form.name == "owns_star"), "This map has no star for it.",
                          "Diese Karte hat keinen Stern dafür.");
            case SlotKind::amount:
            case SlotKind::whole:
            case SlotKind::technology:
            case SlotKind::building:
            case SlotKind::leader:
                return number_value(slot.usual);
            case SlotKind::word:
            case SlotKind::truth:
                return value_of(slot, slot.words.front().value);
            case SlotKind::flag:
            case SlotKind::counter:
                return id(any_variable(slot.kind == SlotKind::counter), "The story remembers too much already.",
                          "Die Geschichte merkt sich schon zu viel.");
            case SlotKind::goal: {
                const std::vector<JsonValue>& goals = list_in(map, "goals");
                const auto hidden = std::ranges::find_if(goals, [](const JsonValue& g) {
                    const JsonValue* v = g.find("hidden");
                    return v != nullptr && v->is_bool() && v->boolean;
                });
                const bool wants_hidden = form.name == "show_goal" && hidden != goals.end();
                return id(goals.empty() ? std::string{} : text_in(wants_hidden ? *hidden : goals.front(), "id"),
                          "This map has no goal yet.", "Diese Karte hat noch kein Ziel.");
            }
            case SlotKind::group: {
                const std::set<std::string> groups = groups_of(map);
                return id(groups.empty() ? std::string{} : *groups.begin(),
                          "No ships have a name yet. First let ships appear, and give them one.",
                          "Noch haben keine Schiffe einen Namen. Lass erst Schiffe erscheinen und gib ihnen einen.");
            }
            case SlotKind::design:
                return id(ready_ship(0), "This map has too many kinds of ships.",
                          "Diese Karte hat zu viele Arten von Schiffen.");
            case SlotKind::scene: {
                const std::vector<JsonValue>& scenes = list_in(*document_.find({std::string{kMain}}), "scenes");
                return id(scenes.empty() ? std::string{} : text_in(scenes.front(), "id"),
                          "This campaign has no scene yet.", "Diese Kampagne hat noch keine Szene.");
            }
            case SlotKind::past:  // it has a member of its own for each kind: fresh()
                break;
            case SlotKind::result:
                return text_value("won");
            case SlotKind::text:
                if (!has_words()) {
                    return Unexpected<Words>{
                        Words{"The texts of this campaign are missing.", "Die Texte dieser Kampagne fehlen."}};
                }
                return text_value(new_text(std::format("{}.message", edit_.station_),
                                           german ? "Eine Nachricht ist eingetroffen." : "A message has come in."));
            case SlotKind::note:
                return text_value(german ? "Notiz" : "Note");
        }
        return number_value(0);
    }

    // What the scenes that hold this map's parts name: an answer of a talk keeps what it speaks of, too.
    [[nodiscard]] std::set<std::string> talked_of(std::initializer_list<std::string_view> members) const {
        std::set<std::string> out;
        for (const JsonValue* s : scenes_holding(*document_.find({std::string{kMain}}), node_, map)) {
            out.merge(named_by(*s, members));
        }
        return out;
    }

    // The results the answers can give in the scenes a map shows: a way of the map waits for no other one.
    [[nodiscard]] std::set<std::string> results_heard(const JsonValue& of) const {
        const std::vector<JsonValue>& scenes = list_in(*document_.find({std::string{kMain}}), "scenes");
        const std::set<std::string> shown = scenes_shown(of, scenes);
        std::set<std::string> out;
        for (const JsonValue& s : scenes) {
            if (shown.contains(text_in(s, "id"))) {
                for (const JsonValue& answer : list_in(s, "answers")) {
                    out.merge(named_by(answer, {"outcome"}));
                }
            }
        }
        return out;
    }

    // The step as commands. What nobody names any more goes, too.
    RuleResult done(Path chosen, std::string member = {}) {
        const JsonValue* before = document_.find({std::string{kMain}, std::string{kStations}, node_});
        if (levels_too_deep()) {
            return refuse("Conditions can stand inside each other four times at most.",
                          "Bedingungen können höchstens viermal ineinander stehen.");
        }
        clean_up(*before);
        RuleChange out{.chosen = std::move(chosen), .member = std::move(member)};
        // First the words and what is remembered, then who names them; what goes away comes last.
        out.commands = std::move(words_);
        const Path at{std::string{kMain}, std::string{"variables"}};
        if (const JsonValue* old = document_.find(at)) {
            changes_between(*old, variables_, at, out.commands);
        } else if (!variables_.items.empty()) {
            out.commands.push_back(set_value(at, variables_));
        }
        changes_between(*before, map, {std::string{kMain}, std::string{kStations}, node_}, out.commands);
        std::ranges::move(gone_, std::back_inserter(out.commands));
        return out;
    }

    JsonValue map{};
    bool german = false;
    Path within{};              // where a new condition goes; empty = into a new goal, defeat or event
    bool new_required = false;  // it goes into a new goal that the map needs, too

private:
    [[nodiscard]] bool levels_too_deep() const {
        for (const std::string_view list : {"goals", "failures", "triggers"}) {
            for (const JsonValue& v : list_in(map, list)) {
                const JsonValue* when = v.find("when");
                const Path at{std::string{kMain}, std::string{kStations}, node_};
                if (when != nullptr && levels_in(*when) > sim::kMissionLevels && !was_so_deep(list)) {
                    return true;
                }
            }
        }
        return false;
    }
    // Written by hand like that: every other step goes on.
    [[nodiscard]] bool was_so_deep(std::string_view list) const {
        const JsonValue* before =
            document_.find({std::string{kMain}, std::string{kStations}, node_, std::string{list}});
        return before != nullptr && std::ranges::any_of(before->items, [](const JsonValue& v) {
                   const JsonValue* when = v.find("when");
                   return when != nullptr && levels_in(*when) > sim::kMissionLevels;
               });
    }

    // Whether something outside of this map, or a text, speaks of a part of it.
    [[nodiscard]] bool named_elsewhere(std::string_view placeholder, const std::string& id) const {
        if (script_) {
            return true;
        }
        const std::string afar = std::format("{}/{}", edit_.station_, id);
        const std::array words{std::format("{{{}:{}}}", placeholder, id), std::format("{{{}:{}}}", placeholder, afar)};
        bool found = false;
        for (const std::string& file : document_.file_names()) {
            const JsonValue* tree = document_.find({file});
            if (tree == nullptr || found) {
                continue;
            }
            each_string(*tree, [&](std::string_view, const std::string& value) {
                found = found || value == afar || value.find(words[0]) != std::string::npos ||
                        value.find(words[1]) != std::string::npos;
            });
        }
        return found;
    }

    void clean_up(const JsonValue& before) {
        const auto gone_from = [&](std::initializer_list<std::string_view> members) {
            std::set<std::string> was = named_by(before, members);
            for (const std::string& id : named_by(map, members)) {
                was.erase(id);
            }
            for (const std::string& id : talked_of(members)) {
                was.erase(id);
            }
            return was;
        };
        // The ways follow the results the map can give, itself or by an answer of a scene it shows: a result that
        // comes gets its way, one that goes takes it along.
        const std::set<std::string> heard = results_heard(before), hears = results_heard(map);
        std::set<std::string> had = named_by(before, {"outcome"}), has = named_by(map, {"outcome"});
        had.insert(heard.begin(), heard.end());
        has.insert(hears.begin(), hears.end());
        for (const std::string& id : has) {
            if (!had.contains(id) && !list_in(map, "links").empty()) {
                lead_result(id);
            }
        }
        for (const std::string& id : had) {
            if (JsonValue* links = member_of(map, "links");
                links != nullptr && !has.contains(id) && id != "won" && id != "lost" && !script_) {
                std::erase_if(links->items,
                              [&](const JsonValue& l) { return text_in(l, "on") == id && only(l, {"on", "to"}); });
            }
        }
        std::set<std::string> places_gone = gone_from({"place", "look_at"});
        const std::set<std::string> spoken = named_by(map, {"place", "look_at"});
        for (const JsonValue& p : list_in(map, "places")) {  // one this step has made and does not need after all
            const std::string id = text_in(p, "id");
            if (index_of(list_in(before, "places"), id) == kNoIndex && !spoken.contains(id)) {
                places_gone.insert(id);
            }
        }
        for (const std::string& id : places_gone) {
            if (JsonValue* places = member_of(map, "places"); places != nullptr && !named_elsewhere("place", id)) {
                std::erase_if(places->items, [&](const JsonValue& p) { return text_in(p, "id") == id; });
            }
        }
        for (const std::string& id : gone_from({"design", "reserve"})) {
            if (JsonValue* designs = member_of(map, "designs")) {
                std::erase_if(designs->items, [&](const JsonValue& d) {
                    return text_in(d, "id") == id && std::ranges::any_of(ready_ships(), [&](const ReadyShip& ship) {
                               return same_json(d, design_of(ship, id));
                           });
                });
            }
        }
        for (const std::string& id : gone_from({"variable"})) {
            forget(id);
        }
        forget_names();
        const std::vector<std::string> shown = all_texts(map);
        for (const std::string& name : gone_from({"text", "name"})) {
            if (std::ranges::find(shown, name) != shown.end()) {
                continue;  // its title has it, too (#2761)
            }
            // Others that show it: those of the whole file without this map.
            const auto here = static_cast<std::size_t>(std::ranges::count(all_texts(before), name));
            if (!name.empty() && uses_of_text(document_, name) == here) {
                erase_text(document_, name, gone_);
            }
        }
    }
    static std::vector<std::string> all_texts(const JsonValue& v) {
        std::vector<std::string> out;
        each_string(v, [&](std::string_view name, const std::string& value) {
            if (names_text(name)) {
                out.push_back(value);
            }
        });
        return out;
    }
    // Something to remember that nobody asks for or sets any more, when it is as this program writes it.
    void forget(const std::string& id) {
        const JsonValue& file = *document_.find({std::string{kMain}});
        std::size_t uses = 0;
        const std::vector<JsonValue>& stations = list_in(file, kStations);
        for (std::size_t i = 0; i < stations.size(); ++i) {
            uses += i != node_ ? named_by(stations[i], {"variable"}).count(id) : std::size_t{0};
        }
        for (const std::string_view part : {"scenes", "start"}) {
            if (const JsonValue* v = file.find(part)) {
                uses += named_by(*v, {"variable"}).count(id);
            }
        }
        if (uses == 0 && !named_elsewhere("counter", id)) {
            std::erase_if(variables_.items, [&](const JsonValue& v) {
                return text_in(v, "id") == id && only(v, {"id", "type", "max", "show", "bar"});
            });
        }
    }
    // The names of counts that nobody is shown any more.
    void forget_names() {
        const JsonValue* before = document_.find({std::string{kMain}, std::string{"variables"}});
        for (std::size_t i = 0; before != nullptr && i < before->items.size(); ++i) {
            const std::string name = text_in(before->items[i], "show");
            const bool stays =
                std::ranges::any_of(variables_.items, [&](const JsonValue& v) { return text_in(v, "show") == name; });
            if (!name.empty() && !stays && uses_of_text(document_, name) == 1) {
                erase_text(document_, name, gone_);
            }
        }
    }

    const RuleEdit& edit_;
    const Document& document_;
    std::size_t node_ = 0;
    bool there_ = false, script_ = false;
    JsonValue variables_{};
    std::string words_file_{};
    std::set<std::string> texts_{};
    std::vector<Command> words_{}, gone_{};
};

RuleEdit::RuleEdit(const Document& document, std::string_view station, const GalaxyFacts* galaxy)
    : document_(document), station_(station), galaxy_(galaxy != nullptr && !galaxy->stars.empty() ? galaxy : nullptr) {}

Words RuleEdit::why_not(const Form& form) const {
    Draft step(*this);
    if (!step.there()) {
        return not_there().error();
    }
    const auto made = step.fresh(form, "is");
    return made ? Words{} : made.error();
}

// ---- whole ones ----

namespace {

std::vector<std::string> ids_in(const JsonValue& list) {
    std::vector<std::string> out;
    std::ranges::transform(list.items, std::back_inserter(out), [](const JsonValue& v) { return text_in(v, "id"); });
    return out;
}
RuleResult too_many(std::size_t most) {
    return refuse(std::format("A map has room for {} of these.", most),
                  std::format("Eine Karte hat Platz für {} davon.", most));
}
RuleResult no_list() {
    return refuse("This list was changed by hand and cannot be read. Put it right in the file.",
                  "Diese Liste wurde von Hand geändert und ist nicht lesbar. Bring sie in der Datei in Ordnung.");
}

}  // namespace

RuleResult RuleEdit::add_goal(const Form& condition) const {
    Draft step(*this);
    JsonValue* goals = step.there() ? step.list("goals") : nullptr;
    if (goals == nullptr) {
        return no_list();
    }
    if (goals->items.size() >= kMostRuleGoals) {
        return too_many(kMostRuleGoals);
    }
    step.new_required = true;
    auto when = step.fresh(condition, "is");
    if (!when) {
        return Unexpected<Words>{when.error()};
    }
    goals = step.list("goals");  // the lists of the map may have moved
    std::vector<Member> goal{{"id", text_value(step.new_id(condition.name, *goals, "goal"))},
                             {"need", text_value("required")},
                             {"when", std::move(*when)}};
    if (condition.name == "owns_systems") {
        goal.emplace_back("hold_turns", number_value(5));
    }
    goals->items.push_back(object_of(std::move(goal)));
    return step.done({std::string{"goals"}, goals->items.size() - 1});
}

RuleResult RuleEdit::add_defeat(const Form& condition) const {
    Draft step(*this);
    JsonValue* list = step.there() ? step.list("failures") : nullptr;
    if (list == nullptr) {
        return no_list();
    }
    if (list->items.size() >= kMostRuleDefeats) {
        return too_many(kMostRuleDefeats);
    }
    auto when = step.fresh(condition, "is");
    if (!when) {
        return Unexpected<Words>{when.error()};
    }
    list = step.list("failures");
    list->items.push_back(
        object_of({{"id", text_value(free_id(condition.name, ids_in(*list)))}, {"when", std::move(*when)}}));
    return step.done({std::string{"failures"}, list->items.size() - 1});
}

namespace {

constexpr int kUsualTurn = 20;
JsonValue at_turn(int turn) {
    return object_of({{"is", text_value("turn_reached")}, {"turn", number_value(turn)}});
}

// When the time of a map is over: in turn 80, or ten turns behind the last goal that waits for a turn or has a last
// one. An event counts before the goals of its turn, so in the same turn nobody could win (#2887).
int end_of_time(const JsonValue* goals) {
    constexpr int kLate = 80, kBehind = 10;
    std::int64_t last = kLate - kBehind;
    for (const JsonValue& goal : goals != nullptr ? goals->items : std::vector<JsonValue>{}) {
        const JsonValue* when = goal.find("when");
        const auto most = [](const JsonValue& part, const Slot& slot) -> std::int64_t {
            const RuleNumber n = number_in(part, slot);
            return n.there ? std::ranges::max(n.values) : 0;
        };
        std::int64_t turn = 0;
        if (when != nullptr && text_in(*when, "is") == "turn_reached") {
            turn = most(*when, *condition_form("turn_reached")->slot("turn"));
        }
        // It must stay true for so many turns, the first one counted.
        turn += std::max<std::int64_t>(most(goal, *goal_form().slot("hold_turns")), 1) - 1;
        last = std::max({last, turn, most(goal, *goal_form().slot("until_turn"))});
    }
    return static_cast<int>(std::min(last + kBehind, campaign::kMaxNumber));
}

}  // namespace

RuleResult RuleEdit::add_event(const Form& effect) const {
    Draft step(*this);
    JsonValue* list = step.there() ? step.list("triggers") : nullptr;
    if (list == nullptr) {
        return no_list();
    }
    if (list->items.size() >= kMostRuleEvents) {
        return too_many(kMostRuleEvents);
    }
    auto what = step.fresh(effect, "do");
    if (!what) {
        return Unexpected<Words>{what.error()};
    }
    list = step.list("triggers");
    list->items.push_back(object_of({{"id", text_value(step.new_id("event", *list, "event"))},
                                     {"when", at_turn(kUsualTurn)},
                                     {"then", list_of({std::move(*what)})}}));
    return step.done({std::string{"triggers"}, list->items.size() - 1});
}

RuleResult RuleEdit::add_event(EventCard card) const {
    Draft step(*this);
    JsonValue* list = step.there() ? step.list("triggers") : nullptr;
    if (list == nullptr) {
        return no_list();
    }
    if (list->items.size() >= kMostRuleEvents) {
        return too_many(kMostRuleEvents);
    }
    const bool german = step.german;
    std::vector<JsonValue> then;
    Words fault;
    const auto add = [&](std::string_view name) -> JsonValue& {
        auto made = step.fresh(*effect_form(name), "do");
        if (!made) {
            fault = made.error();
            return then.emplace_back();
        }
        return then.emplace_back(std::move(*made));
    };
    const auto say = [&](std::string_view en, std::string_view de) {
        if (step.has_words()) {
            then.push_back(object_of(
                {{"do", text_value("message")},
                 {"text", text_value(step.new_text(std::format("{}.message", station_), german ? de : en))}}));
        }
    };
    const int home = galaxy_ != nullptr ? home_of(*galaxy_, 0) : -1;
    const auto at_home = [&](JsonValue& ships) {
        if (std::string place = step.place_at(home); !place.empty()) {
            put(ships, "place", text_value(place));
        } else {
            take(ships, "place");  // the home is not known here: the author says where, not the first place of the list
        }
    };
    switch (card) {
        case EventCard::message:
            (void)add("message");
            break;
        case EventCard::help: {
            JsonValue& ships = add("create_ships");
            put(ships, "count", number_value(2));
            at_home(ships);
            say("Our friends have sent ships. They wait for your orders.",
                "Unsere Freunde haben Schiffe geschickt. Sie warten auf deine Befehle.");
            break;
        }
        case EventCard::attack: {
            JsonValue& ships = add("create_ships");
            put(ships, "who", text_value(step.rival()));
            put(ships, "count", number_value(2));
            at_home(ships);
            (void)add("declare_war");
            std::swap(then[0], then[1]);  // the war first: nobody fights in peace
            say("Enemy ships are above our home!", "Feindliche Schiffe stehen über unserer Heimat!");
            break;
        }
        case EventCard::new_goal: {
            JsonValue* goals = step.list("goals");
            if (goals == nullptr) {
                return no_list();
            }
            if (goals->items.size() >= kMostRuleGoals) {
                return too_many(kMostRuleGoals);
            }
            auto when = step.fresh(*condition_form("owns_star"), "is");
            if (!when) {
                return Unexpected<Words>{when.error()};
            }
            goals = step.list("goals");
            const std::string id = step.new_id("new_goal", *goals, "goal");
            goals->items.push_back(object_of({{"id", text_value(id)},
                                              {"need", text_value("optional")},
                                              {"hidden", truth_value(true)},
                                              {"when", std::move(*when)}}));
            then.push_back(object_of({{"do", text_value("show_goal")}, {"goal", text_value(id)}}));
            say("There is something new to do.", "Es gibt etwas Neues zu tun.");
            break;
        }
        case EventCard::money:
            (void)add("give_money");
            say("Old debts have been paid.", "Alte Schulden wurden bezahlt.");
            break;
        case EventCard::knowledge:
            (void)add("give_technology");
            say("Our scientists have found something.", "Unsere Forscher haben etwas gefunden.");
            break;
        case EventCard::war:
            (void)add("declare_war");
            say("The peace is over.", "Der Frieden ist vorbei.");
            break;
        case EventCard::end:
            put(add("end_map"), "outcome", text_value("lost"));
            break;
    }
    if (!fault.en.empty()) {
        return Unexpected<Words>{std::move(fault)};
    }
    list = step.list("triggers");
    const int turn = card == EventCard::end ? end_of_time(step.list("goals")) : kUsualTurn;
    list = step.list("triggers");  // a missing list of goals was made before it
    list->items.push_back(object_of({{"id", text_value(step.new_id("event", *list, "event"))},
                                     {"when", at_turn(turn)},
                                     {"then", list_of(std::move(then))}}));
    return step.done({std::string{"triggers"}, list->items.size() - 1});
}

RuleResult RuleEdit::add_at_start(const Form& effect) const {
    Draft step(*this);
    JsonValue* list = step.there() ? step.list("at_start") : nullptr;
    if (list == nullptr) {
        return no_list();
    }
    if (list->items.size() >= kMaxEffects) {
        return too_many(kMaxEffects);
    }
    auto what = step.fresh(effect, "do");
    if (!what) {
        return Unexpected<Words>{what.error()};
    }
    list = step.list("at_start");
    list->items.push_back(std::move(*what));
    return step.done({std::string{"at_start"}, list->items.size() - 1});
}

// ---- lines ----

RuleResult RuleEdit::add_condition(const Path& beside, const Form& form) const {
    Draft step(*this);
    if (!step.there() || inside(step.map, beside) == nullptr || beside.size() < 3) {
        return not_there();
    }
    std::size_t count = 0;
    for (const std::string_view list : {"goals", "failures", "triggers"}) {
        for (const JsonValue& v : list_in(step.map, list)) {
            const JsonValue* when = v.find("when");
            count += when != nullptr ? conditions_in(*when) : std::size_t{0};
        }
    }
    if (count + 2 > kMaxConditions) {
        return too_many(kMaxConditions);
    }
    step.within = beside;
    auto made = step.fresh(form, "is");
    if (!made) {
        return Unexpected<Words>{made.error()};
    }
    // Inside of a group: behind the one it stands beside.
    if (const auto at = number_at_end(beside)) {
        const Path list = parent_of(beside, 1);
        JsonValue* group = inside(step.map, list);
        if (group->items.size() >= kMaxParts) {
            return refuse(std::format("A group has room for {} conditions.", kMaxParts),
                          std::format("Eine Gruppe hat Platz für {} Bedingungen.", kMaxParts));
        }
        group->items.insert(group->items.begin() + static_cast<std::ptrdiff_t>(*at + 1), std::move(*made));
        return step.done(longer(list, {*at + 1}));
    }
    // The whole "when": a group of its own gets one more, everything else becomes one.
    JsonValue& when = *inside(step.map, beside);
    if (const std::string_view name = group_name(when); name == "all" || name == "any") {
        JsonValue& group = *member_of(when, name);
        if (group.items.size() >= kMaxParts) {
            return refuse(std::format("A group has room for {} conditions.", kMaxParts),
                          std::format("Eine Gruppe hat Platz für {} Bedingungen.", kMaxParts));
        }
        group.items.push_back(std::move(*made));
        return step.done(longer(beside, {std::string{name}, group.items.size() - 1}));
    }
    JsonValue old = std::move(when);
    when = object_of({{"all", list_of({std::move(old), std::move(*made)})}});
    return step.done(longer(beside, {std::string{"all"}, std::size_t{1}}));
}

RuleResult RuleEdit::add_effect(const Path& beside, const Form& form) const {
    Draft step(*this);
    if (!step.there() || inside(step.map, beside) == nullptr || beside.empty()) {
        return not_there();
    }
    Path list;
    std::size_t at = kNoIndex;
    if (is_named(beside.front(), "at_start")) {
        list = {std::string{"at_start"}};
        at = beside.size() > 1 ? std::get<std::size_t>(beside[1]) : kNoIndex;
    } else if (is_named(beside.front(), "failures") || beside.size() < 2) {
        return refuse("A defeat ends the map: nothing can happen after it.",
                      "Eine Niederlage beendet die Karte: Danach kann nichts mehr geschehen.");
    } else {
        const Path rule{beside.begin(), beside.begin() + 2};
        JsonValue* whole = inside(step.map, rule);
        if (whole->find("then") == nullptr) {
            put(*whole, "then", list_of());
        }
        list = longer(rule, {std::string{"then"}});
        if (beside.size() > 3 && is_named(beside[2], "then")) {
            at = std::get<std::size_t>(beside[3]);
        }
    }
    JsonValue* effects = inside(step.map, list);
    if (effects == nullptr || !effects->is_array()) {
        return no_list();
    }
    if (effects->items.size() >= kMaxEffects) {
        return too_many(kMaxEffects);
    }
    auto made = step.fresh(form, "do");
    if (!made) {
        return Unexpected<Words>{made.error()};
    }
    effects = inside(step.map, list);
    at = at == kNoIndex ? effects->items.size() : std::min(at + 1, effects->items.size());
    effects->items.insert(effects->items.begin() + static_cast<std::ptrdiff_t>(at), std::move(*made));
    return step.done(longer(list, {at}));
}

RuleResult RuleEdit::remove(const Path& outer) const {
    Draft step(*this);
    if (!step.there() || outer.empty() || inside(step.map, outer) == nullptr) {
        return not_there();
    }
    const auto at = number_at_end(outer);
    if (!at) {  // the only condition: the whole goes with it
        // So does what a "not" turns round: it cannot stand without it.
        return outer.size() == 3 || is_named(outer.back(), "not") ? remove(parent_of(outer, 1)) : not_there();
    }
    const Path list = parent_of(outer, 1);
    JsonValue& items = *inside(step.map, list);
    items.items.erase(items.items.begin() + static_cast<std::ptrdiff_t>(*at));
    if (list.size() == 1) {  // a rule, or an effect at the start
        const std::size_t next = std::min(*at, items.items.size() - std::min<std::size_t>(items.items.size(), 1));
        return step.done(items.items.empty() ? Path{} : longer(list, {next}));
    }
    if (is_named(list.back(), "then")) {
        const Path rule = parent_of(list, 1);
        if (items.items.empty()) {
            if (is_named(list.front(), "triggers")) {
                return remove(rule);
            }
            take(*inside(step.map, rule), "then");
            return step.done(rule);
        }
        return step.done(longer(list, {std::min(*at, items.items.size() - 1)}));
    }
    // One of a group: the last one that is left needs no group.
    const Path group = parent_of(list, 1);
    JsonValue& around = *inside(step.map, group);
    if (items.items.empty()) {
        return remove(group);
    }
    if (items.items.size() == 1) {
        JsonValue left = std::move(items.items.front());
        around = std::move(left);
        return step.done(group);
    }
    fit_count(around);
    return step.done(longer(list, {std::min(*at, list_in(around, std::get<std::string>(list.back())).size() - 1)}));
}

RuleResult RuleEdit::clear_start() const {
    Draft step(*this);
    if (JsonValue* list = step.there() ? step.list("at_start") : nullptr; list != nullptr) {
        list->items.clear();
        return step.done({});
    }
    return not_there();
}

RuleResult RuleEdit::move(const Path& outer, int by) const {
    Draft step(*this);
    const auto at = number_at_end(outer);
    if (!step.there() || !at || inside(step.map, outer) == nullptr) {
        return not_there();
    }
    const Path list = parent_of(outer, 1);
    std::vector<JsonValue>& items = inside(step.map, list)->items;
    const std::size_t to = by < 0 ? *at - std::min<std::size_t>(*at, 1) : std::min(*at + 1, items.size() - 1);
    std::swap(items[*at], items[to]);
    return step.done(longer(list, {to}));
}

RuleResult RuleEdit::turn_round(const Path& outer) const {
    Draft step(*this);
    JsonValue* v = step.there() && outer.size() >= 3 ? inside(step.map, outer) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    if (JsonValue* no = member_of(*v, "not"); no != nullptr && v->members.size() == 1) {
        JsonValue plain = std::move(*no);
        *v = std::move(plain);
    } else {
        JsonValue plain = std::move(*v);
        *v = object_of({{"not", std::move(plain)}});
    }
    return step.done(outer);
}

RuleResult RuleEdit::group(const Path& outer) const {
    Draft step(*this);
    JsonValue* v = step.there() && outer.size() >= 3 ? inside(step.map, outer) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    // A second condition makes it a group that means something; the author changes it then.
    auto made = step.fresh(*condition_form("turn_reached"), "is");
    if (!made) {
        return Unexpected<Words>{made.error()};
    }
    v = inside(step.map, outer);
    JsonValue plain = std::move(*v);
    *v = object_of({{"any", list_of({std::move(plain), std::move(*made)})}});
    if (outer.size() == 3) {  // the only condition of the whole: its "or" stands between the two
        return step.done(longer(outer, {std::string{"any"}, std::size_t{1}}));
    }
    return step.done(outer, std::string{group_slot().member});
}

// ---- fields ----

RuleResult RuleEdit::add_field(const Path& part, const Slot& slot, std::string_view words) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    v = v != nullptr && v->is_object() ? step.place_of(*v, slot) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    if (v->find(slot.member) != nullptr) {
        return step.done(part, std::string{slot.member});
    }
    JsonValue value;
    if (slot.kind == SlotKind::text) {
        if (!step.has_words()) {
            return refuse("The texts of this campaign are missing.", "Die Texte dieser Kampagne fehlen.");
        }
        const std::string id = text_in(*v, "id");
        const std::string base = std::format("{}.{}", slot.of_count ? "count" : station_, id.empty() ? "text" : id);
        const std::string own = shown_id(id);
        words = words.empty() && slot.of_count ? std::string_view{own} : words;
        value = text_value(
            step.new_text(base, words.empty() ? (step.german ? "Das ist zu tun." : "This is to be done.") : words));
    } else if (slot.kind == SlotKind::group) {
        const std::string id = step.new_group();
        if (id.empty()) {
            return too_many(campaign::kMaxGroups);
        }
        value = text_value(id);
    } else {
        const JsonValue who = v->find("who") != nullptr ? *v->find("who") : JsonValue{};
        const std::string other = who.is_string() && who.string == step.human() ? step.rival() : step.human();
        auto first = step.first_value(Form{}, slot, step.rival(), other);
        if (!first) {
            return Unexpected<Words>{first.error()};
        }
        value = std::move(*first);
    }
    v = step.place_of(*inside(step.map, part), slot);
    if ((slot.member == "max" || slot.member == "bar") && slot.of_count && v->find("max") == nullptr) {
        constexpr std::int64_t kUsualMost = 10;  // a count that is asked for 50 somewhere can get as far
        put(*v, "max", number_value(std::max(kUsualMost, step.asked_of(text_in(*v, "id")))));
    }
    if (slot.member != "max" || !slot.of_count) {
        put(*v, slot.member, std::move(value));
    }
    if (slot.of_count) {
        step.settle_count(*v, slot.member);
    }
    if (slot.member == "hold") {  // the order that frees them names them, and only a computer player's can stay
        if (text_in(*v, "group").empty()) {
            put(*v, "group", text_value(step.new_group()));
        }
        if (text_in(*v, "who") == step.human()) {
            put(*v, "who", text_value(step.rival()));
        }
    }
    return step.done(part, std::string{slot.member});
}

RuleResult RuleEdit::remove_field(const Path& part, const Slot& slot) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    v = v != nullptr ? step.place_of(*v, slot) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    take(*v, slot.member);
    if (slot.of_count) {
        step.settle_count(*v, slot.member);
        return step.done(part);
    }
    if (slot.member == "group" && v->find("do") != nullptr) {
        take(*v, "hold");  // without a name nobody could free them
    }
    return step.done(part);
}

RuleResult RuleEdit::set_number(const Path& part, const Slot& slot, std::optional<std::size_t> level,
                                std::int64_t value) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    v = v != nullptr ? step.place_of(*v, slot) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    const RuleNumber now = number_in(*v, slot);
    std::int64_t least = slot.least, most = slot.most;
    if (now.share) {
        constexpr std::int64_t kMostPercent = 1000;
        least = 1;
        most = kMostPercent;
    } else if (v->find("some") != nullptr) {
        most = static_cast<std::int64_t>(list_in(*v, "some").size());
    }
    value = std::clamp(value, least, std::max(least, most));
    const std::string_view member = now.share ? std::string_view{"of_start"} : slot.member;
    if (now.levels && level && *level < now.values.size()) {
        constexpr std::array<std::string_view, 3> kNames{"easy", "normal", "hard"};
        put(*member_of(*v, member), kNames[*level], number_value(value));
    } else {
        put(*v, member, number_value(value));
    }
    if (slot.of_count) {
        step.settle_count(*v, slot.member);
    }
    return step.done(part, std::string{slot.member});
}

RuleResult RuleEdit::set_levels(const Path& part, const Slot& slot, bool each) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    if (v == nullptr || slot.kind != SlotKind::amount) {
        return not_there();
    }
    const RuleNumber now = number_in(*v, slot);
    const std::string_view member = now.share ? std::string_view{"of_start"} : slot.member;
    if (each && !now.levels) {
        put(*v, member,
            object_of({{"easy", number_value(now.values[0])},
                       {"normal", number_value(now.values[1])},
                       {"hard", number_value(now.values[2])}}));
    } else if (!each && now.levels) {
        put(*v, member, number_value(now.values[1]));
    }
    return step.done(part, std::string{slot.member});
}

RuleResult RuleEdit::set_share(const Path& part, const Slot& slot, bool share) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    if (v == nullptr || !slot.share) {
        return not_there();
    }
    const RuleNumber now = number_in(*v, slot);
    if (now.share != share) {
        constexpr std::int64_t kMoreThanBefore = 150;
        take(*v, share ? slot.member : std::string_view{"of_start"});
        put(*v, share ? std::string_view{"of_start"} : slot.member, number_value(share ? kMoreThanBefore : slot.usual));
    }
    return step.done(part, std::string{slot.member});
}

RuleResult RuleEdit::choose(const Path& part, const Slot& slot, const RuleChoice& choice) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    v = v != nullptr ? step.place_of(*v, slot) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    const auto chosen = [&] { return step.done(part, std::string{slot.member}); };
    if (slot.of_count) {
        put(*v, slot.member, choice.value);
        step.settle_count(*v, slot.member);
        return chosen();
    }
    // How the conditions of a group are joined: the name of its list.
    if (slot.member.starts_with('+')) {
        const std::string_view name = group_name(*v), to = choice.value.string;
        if (name.empty() || name == to) {
            return name.empty() ? not_there() : chosen();
        }
        JsonValue list = std::move(*member_of(*v, name));
        const bool some = to == "some";
        *v = object_of({{to, std::move(list)}});
        if (some) {
            put(*v, "count", number_value(std::min<std::int64_t>(2, std::ssize(list_in(*v, "some")))));
        }
        return chosen();
    }
    JsonValue value = choice.value;
    if (choice.fresh >= 0) {
        std::string id;
        switch (slot.kind) {
            case SlotKind::flag:
            case SlotKind::counter:
                id = step.new_variable(slot.kind == SlotKind::counter);
                break;
            case SlotKind::group:
                id = step.new_group();
                break;
            case SlotKind::result:
                id = step.new_result();
                break;
            case SlotKind::design:
                id = step.ready_ship(static_cast<std::size_t>(choice.fresh));
                break;
            default:
                break;
        }
        if (id.empty()) {
            return refuse("There are too many of these already.", "Davon gibt es schon zu viele.");
        }
        value = text_value(id);
    }
    v = inside(step.map, part);
    if (slot.kind == SlotKind::past) {  // the member says what it is: another kind takes the place of this one
        const std::string_view now = member_in(*v, slot), to = choice.member.empty() ? now : choice.member;
        const auto at = std::ranges::find(v->members, now, &JsonMember::key);
        if (at != v->members.end()) {
            *at = {std::string{to}, std::move(value)};
        } else {
            put(*v, to, std::move(value));
        }
        return chosen();
    }
    const std::string before = text_in(*v, slot.member);
    put(*v, slot.member, value);
    if (slot.kind == SlotKind::result) {
        step.lead_result(value.string);
    }
    if (slot.kind == SlotKind::empire) {
        // Nobody has a treaty with himself: the other side becomes the one that was here before.
        const std::string_view other = slot.member == "who" ? "whom" : slot.member == "whom" ? "who" : "";
        if (!other.empty() && !before.empty() && before != value.string && text_in(*v, other) == value.string) {
            put(*v, other, text_value(before));
        }
        if (slot.raiders && !step.fitting_ship(part)) {
            return refuse("There are too many of these already.", "Davon gibt es schon zu viele.");
        }
        v = inside(step.map, part);
        // Only the ships of a computer player can be told to stay.
        if (slot.member == "who" && value.string == step.human()) {
            take(*v, "hold");
        }
    }
    if (slot.member == "hold" && value.boolean && text_in(*v, "who") == step.human()) {
        put(*v, "who", text_value(step.rival()));
    }
    return chosen();
}

RuleResult RuleEdit::set_star(const Path& part, const Slot& slot, int star) const {
    Draft step(*this);
    JsonValue* v = step.there() ? inside(step.map, part) : nullptr;
    if (v == nullptr) {
        return not_there();
    }
    const std::string old = text_in(*v, slot.member);
    const std::vector<JsonValue>& places = list_in(step.map, "places");
    const bool taken = std::ranges::any_of(places, [&](const JsonValue& p) { return whole_in(p, "star") == star; });
    std::size_t uses = 0;
    each_string(step.map, [&](std::string_view name, const std::string& value) {
        uses += (name == "place" || name == "look_at") && value == old ? std::size_t{1} : std::size_t{0};
    });
    uses += step.talked_of({"place", "look_at"}).count(old);
    // A place with a name of the author's that nothing else speaks of moves there and keeps it.
    if (const std::size_t at = index_of(places, old);
        !taken && at != kNoIndex && uses == 1 && !text_in(places[at], "name").empty()) {
        put(step.list("places")->items[at], "star", number_value(star));
        return step.done(part, std::string{slot.member});
    }
    const std::string id = step.place_at(star);
    if (id.empty()) {
        return refuse("This map has too many places already.", "Diese Karte hat schon zu viele Orte.");
    }
    put(*inside(step.map, part), slot.member, text_value(id));
    return step.done(part, std::string{slot.member});
}

}  // namespace openmoo2::editor
