// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/rules.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/ids.hpp"
#include "own_text.hpp"
#include "rule_parts.hpp"

namespace openmoo2::editor {

using namespace parts;
using namespace rule_parts;

namespace {

constexpr std::int64_t kMostTurn = 1'000'000'000;  // the game's reader takes no larger one (#2202)

std::string pick(bool german, Said said) {
    return std::string{german ? said.de : said.en};
}

// The first words of a text, on one line.
std::string beginning_of(std::string text) {
    std::ranges::replace(text, '\n', ' ');
    constexpr std::size_t kMost = 48;
    if (text.size() > kMost) {
        std::size_t end = kMost;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        text = text.substr(0, end) + "...";
    }
    return text;
}

std::string without_blanks(std::string_view text) {
    const std::size_t from = text.find_first_not_of(' ');
    return from == std::string_view::npos ? std::string{}
                                          : std::string{text.substr(from, text.find_last_not_of(' ') - from + 1)};
}

// The words of the lines in one row.
std::string sentence(const std::vector<RuleLine>& lines) {
    std::string out;
    for (const RuleLine& line : lines) {
        for (const RulePiece& p : line.pieces) {
            const bool close = !p.text.empty() && (p.text.front() == ',' || p.text.front() == ':');
            out += (out.empty() || close ? "" : " ") + p.text;
        }
    }
    return out;
}

// Makes the lines of the rules of one map.
class Reader {
public:
    Reader(const Document& document, const JsonValue& map, std::string_view station, const RuleNames& names,
           bool german)
        : document_(document),
          map_(map),
          station_(station),
          names_(names),
          german_(german),
          words_(document.find({words_file_of(document)})) {
        if (const JsonValue* file = document.find({std::string{kMain}})) {
            for (const JsonValue& v : list_in(*file, "variables")) {
                (text_in(v, "type") == "counter" ? counters_ : flags_).insert(text_in(v, "id"));
            }
            for (const JsonValue& v : list_in(*file, "scenes")) {
                scenes_.insert(text_in(v, "id"));
            }
        }
        groups_ = groups_of(map);
        for (const JsonValue& link : list_in(map, "links")) {
            results_.insert(text_in(link, "on"));
        }
    }

    std::vector<Rule> all() const {
        std::vector<Rule> out;
        constexpr std::array kLists{RuleKind::goal, RuleKind::defeat, RuleKind::event};
        for (const RuleKind kind : kLists) {
            const std::vector<JsonValue>& list = list_in(map_, list_name(kind));
            for (std::size_t i = 0; i < list.size(); ++i) {
                out.push_back(rule({kind, i}, list[i]));
            }
        }
        const JsonValue* start = map_.find(list_name(RuleKind::start));
        if (start != nullptr && start->is_array() && !start->items.empty()) {
            Rule r{.ref = {RuleKind::start, 0}, .at = {std::string{list_name(RuleKind::start)}}};
            head(r, {"When the map begins:", "Wenn die Karte beginnt:"});
            effects(r, *start, r.at);
            r.short_words = in_short(r);
            out.push_back(std::move(r));
        }
        return out;
    }

    // What a field shows; `missing` = nothing fits.
    [[nodiscard]] std::string field_text(const JsonValue& in, const Slot& slot, bool& missing) const {
        missing = true;
        const JsonValue* const where = part_of(document_, in, slot);
        if (where == nullptr) {
            return "?";
        }
        const JsonValue& part = *where;
        const std::string_view member = member_in(part, slot);
        const JsonValue* v = part.find(member);
        missing = true;
        switch (slot.kind) {
            case SlotKind::amount:
            case SlotKind::whole:
                return number_text(part, slot, missing);
            case SlotKind::word:
            case SlotKind::truth:
                return word_text(v, slot, missing);
            case SlotKind::technology:
            case SlotKind::building:
            case SlotKind::leader:
                if (v == nullptr || !v->is_integer() || v->integer < slot.least || v->integer > slot.most) {
                    return "?";
                }
                missing = false;
                return data(slot.kind, static_cast<int>(v->integer));
            default:
                break;
        }
        if (v == nullptr || !v->is_string()) {
            return "?";
        }
        const std::string& id = v->string;
        if (slot.kind == SlotKind::past) {
            return past(member, id, missing);
        }
        missing = !there(slot.kind, id) && !(slot.raiders && sends_raid(map_, id));
        switch (slot.kind) {
            case SlotKind::empire:
                return empire(id);
            case SlotKind::place:
                return place_words(document_, station_, id, names_);
            case SlotKind::text:
                return std::format("\"{}\"", beginning_of(words_ != nullptr ? text_in(*words_, id) : std::string{}));
            case SlotKind::note:
                return std::format("\"{}\"", beginning_of(id));
            case SlotKind::goal:
                return goal(id);
            case SlotKind::design:
                return design(id);
            case SlotKind::result:
                return result(id);
            default:
                return shown_id(id);
        }
    }

    [[nodiscard]] std::string ready_words(const ReadyShip& ship) const {
        const std::string name = ship.hull >= 0 && names_.hull ? names_.hull(ship.hull) : std::string{};
        return name.empty() ? pick(german_, ship.said) : name;
    }

private:
    // ---- names ----
    [[nodiscard]] std::string empire(const std::string& id) const {
        const std::vector<JsonValue>& all = list_in(map_, "empires");
        const std::size_t at = index_of(all, id);
        if (sends_raid(map_, id)) {
            return id == campaign::kInvaders ? pick(german_, {"invaders", "Invasoren"})
                                             : pick(german_, {"monsters", "Monster"});
        }
        if (at != kNoIndex && text_in(all[at], "control") == "human") {
            return german_ ? "der Spieler" : "the player";
        }
        const std::string name = names_.empire && at != kNoIndex ? names_.empire(id) : std::string{};
        return name.empty() ? shown_id(id) : name;
    }
    [[nodiscard]] std::string data(SlotKind kind, int number) const {
        const std::string name = names_.data ? names_.data(kind, number) : std::string{};
        return name.empty() ? std::format("{}", number) : name;
    }
    [[nodiscard]] std::string design(const std::string& id) const {
        const std::vector<JsonValue>& all = list_in(map_, "designs");
        const std::size_t at = index_of(all, id);
        if (at == kNoIndex) {
            return shown_id(id);
        }
        for (const ReadyShip& ship : ready_ships()) {
            if (same_json(all[at], design_of(ship, id))) {
                return ready_words(ship);
            }
        }
        const std::string name = words_ != nullptr ? text_in(*words_, text_in(all[at], "name")) : std::string{};
        return name.empty() ? shown_id(id) : name;
    }
    [[nodiscard]] std::string result(const std::string& id) const {
        return id == "won"    ? pick(german_, {"a victory", "einem Sieg"})
               : id == "lost" ? pick(german_, {"a defeat", "einer Niederlage"})
                              : std::format("\"{}\"", shown_id(id));
    }
    // A goal by its own words, else by its condition.
    [[nodiscard]] std::string goal(const std::string& id) const {
        const std::vector<JsonValue>& all = list_in(map_, "goals");
        const std::size_t at = index_of(all, id);
        if (at == kNoIndex) {
            return shown_id(id);
        }
        const std::string own = words_ != nullptr ? text_in(*words_, text_in(all[at], "text")) : std::string{};
        if (!own.empty()) {
            return std::format("\"{}\"", beginning_of(own));
        }
        // A goal that asks for another goal is told by its id inside of it: two could ask for each other.
        Rule r;
        if (const JsonValue* when = all[at].find("when"); when != nullptr && !in_goal_) {
            in_goal_ = true;
            conditions(r, *when, {}, 0);
            in_goal_ = false;
        }
        const std::string said = sentence(r.lines);
        return said.empty() ? shown_id(id) : std::format("\"{}\"", beginning_of(said));
    }

    // An event by the author's note, else by when it comes and what it does.
    [[nodiscard]] std::string event(const std::string& id) const {
        const std::vector<JsonValue>& all = list_in(map_, "triggers");
        const std::size_t at = index_of(all, id);
        if (at == kNoIndex) {
            return shown_id(id);
        }
        if (const std::string note = text_in(all[at], "note"); !note.empty()) {
            return std::format("\"{}\"", beginning_of(note));
        }
        if (in_event_) {  // two events can wait for each other: the inner one is told by its id
            return shown_id(id);
        }
        in_event_ = true;
        const std::string said = rule({RuleKind::event, at}, all[at]).short_words;
        in_event_ = false;
        return std::format("\"{}\"", beginning_of(said));
    }
    // Something that came before; `member` says what it is.
    [[nodiscard]] std::string past(std::string_view member, const std::string& id, bool& missing) const {
        if (member == "goal") {
            missing = !there(SlotKind::goal, id);
            return pick(german_, {"the goal was reached: ", "Ziel erreicht: "}) + goal(id);
        }
        if (member == "scene") {
            missing = !there(SlotKind::scene, id);
            return pick(german_, {"the scene ", "Szene "}) + shown_id(id);
        }
        missing = index_of(list_in(map_, "triggers"), id) == kNoIndex;
        return pick(german_, {"the event ", "Ereignis "}) + event(id);
    }

    [[nodiscard]] bool there(SlotKind kind, const std::string& id) const {
        const auto in = [&](std::string_view list) { return index_of(list_in(map_, list), id) != kNoIndex; };
        switch (kind) {
            case SlotKind::empire:
                return in("empires");
            case SlotKind::place:
                return in("places");
            case SlotKind::goal:
                return in("goals");
            case SlotKind::design:
                return in("designs");
            case SlotKind::flag:
                return flags_.contains(id);
            case SlotKind::counter:
                return counters_.contains(id);
            case SlotKind::scene:
                return scenes_.contains(id);
            case SlotKind::group:
                return groups_.contains(id);
            case SlotKind::result:
                return id == "won" || id == "lost" || results_.contains(id);
            case SlotKind::text:
                return words_ != nullptr && words_->find(id) != nullptr;
            default:
                return true;
        }
    }

    // ---- the lines ----
    void head(Rule& r, Said said) const {
        r.lines.push_back({.kind = LineKind::head, .part = r.at, .outer = r.at, .pieces = {{pick(german_, said)}}});
    }
    void by_hand(Rule& r, Said said) const {
        r.lines.push_back({.kind = LineKind::by_hand, .part = r.at, .outer = r.at, .pieces = {{pick(german_, said)}}});
        r.by_hand = true;
        r.simple = false;
    }

    [[nodiscard]] Rule rule(const RuleRef& ref, const JsonValue& v) const {
        Rule r{.ref = ref, .id = text_in(v, "id"), .at = {std::string{list_name(ref.kind)}, ref.number}};
        if (!v.is_object()) {
            by_hand(r, {"This part was made by hand and cannot be read.",
                        "Dieser Teil ist von Hand gemacht und nicht lesbar."});
            r.short_words = r.lines.front().pieces.front().text;
            return r;
        }
        const Form& form = ref.kind == RuleKind::goal     ? goal_form()
                           : ref.kind == RuleKind::defeat ? defeat_form()
                                                          : event_form();
        if (ref.kind == RuleKind::goal) {
            goal_head(r, v, form);
        } else if (ref.kind == RuleKind::defeat) {
            head(r, {"The map is lost as soon as:", "Die Karte ist verloren, sobald:"});
        } else {
            head(r, {"As soon as this is so:", "Sobald das so ist:"});
            r.repeats = v.find("repeat_every") != nullptr;
        }
        if (const JsonValue* when = v.find("when")) {
            const Path at = longer(r.at, {std::string{"when"}});
            conditions(r, *when, at, 0);
            find_turn(r, *when, at);
        } else {
            by_hand(r, {"It does not say when. Take it out, or put it right in the file.",
                        "Es fehlt, wann. Nimm es heraus oder ergänze es in der Datei."});
        }
        if (v.find("only_if") != nullptr) {
            by_hand(r, {"Only for some ways to begin the campaign. That was made by hand.",
                        "Nur bei manchen Anfängen der Kampagne. Das ist von Hand gemacht."});
        }
        if (ref.kind != RuleKind::event) {
            extras(r, v, form);
        }
        if (const JsonValue* then = v.find("then"); then != nullptr && ref.kind != RuleKind::defeat) {
            if (ref.kind == RuleKind::event) {
                head(r, {"this happens:", "geschieht das:"});
            } else if (!then->items.empty()) {
                head(r, {"When it is reached:", "Ist es erreicht:"});
                r.simple = false;
            }
            effects(r, *then, longer(r.at, {std::string{"then"}}));
        }
        if (ref.kind == RuleKind::event) {
            extras(r, v, form);
        }
        if (!known_members(v, form, ref.kind)) {
            by_hand(r, {"Something here was made by hand. It stays as it is.",
                        "Hier wurde etwas von Hand gemacht. Es bleibt, wie es ist."});
        }
        r.short_words = in_short(r);
        return r;
    }

    void goal_head(Rule& r, const JsonValue& v, const Form& form) const {
        bool missing = false;
        const Slot& need = *form.slot("need");
        std::string words = field_text(v, need, missing);
        RuleLine line{.kind = LineKind::head, .part = r.at, .outer = r.at};
        line.pieces.push_back({pick(german_, {"The player", "Der Spieler"})});
        line.pieces.push_back({std::move(words), &need, missing});
        line.pieces.push_back({pick(german_, {"see to this:", "das schaffen:"})});
        r.lines.push_back(std::move(line));
        r.must = text_in(v, "need") != "optional";
        const JsonValue* hidden = v.find("hidden");
        r.hidden = hidden != nullptr && hidden->is_bool() && hidden->boolean;
        if (v.find("until_turn") != nullptr) {
            const std::int64_t until = number_in(v, *form.slot("until_turn")).values[1];
            r.until = static_cast<int>(std::clamp<std::int64_t>(until, 0, kMostTurn));
        }
    }

    // A member no form knows: of a newer version, or a slip.
    static bool known_members(const JsonValue& v, const Form& form, RuleKind kind) {
        std::set<std::string_view> known{"id", "only_if", "when"};
        std::ranges::transform(form.slots, std::inserter(known, known.end()), &Slot::member);
        if (kind != RuleKind::defeat) {
            known.insert("then");
        }
        return std::ranges::all_of(v.members, [&](const JsonMember& member) {
            const auto& [called, value] = member;
            return known.contains(called);
        });
    }

    // The turn an event waits for: of its only condition, or of one that must come true with others.
    static void find_turn(Rule& r, const JsonValue& when, const Path& at) {
        const auto look = [&](const JsonValue& v, const Path& where) {
            if (text_in(v, "is") != "turn_reached" || r.turn != 0) {
                return;
            }
            const RuleNumber n = number_in(v, *condition_form("turn_reached")->slot("turn"));
            r.turn = n.there ? static_cast<int>(std::clamp<std::int64_t>(n.values[1], 0, kMostTurn)) : 0;
            if (!n.levels && r.turn > 0) {
                r.turn_at = where;
            }
        };
        look(when, at);
        const std::vector<JsonValue>& all = list_in(when, "all");
        for (std::size_t i = 0; i < all.size(); ++i) {
            look(all[i], longer(at, {std::string{"all"}, i}));
        }
    }

    // A condition and what stands inside of it. `join` = the group whose word stands in front of it.
    void conditions(Rule& r, const JsonValue& v, const Path& at, int depth, const Path* join = nullptr,
                    std::string_view join_word = {}) const {
        RuleLine line{.kind = LineKind::condition, .part = at, .outer = at, .depth = depth};
        if (join != nullptr) {
            line.part = *join;  // for the field alone
            line.pieces.push_back({std::string{join_word}, &join_slot()});
            line.part = at;
        } else if (!join_word.empty()) {
            line.pieces.push_back({std::string{join_word}});
        }
        const JsonValue* inner = &v;
        if (const JsonValue* no = v.find("not"); no != nullptr && v.members.size() == 1) {
            line.negated = true;
            line.part.emplace_back(std::string{"not"});
            line.pieces.push_back({pick(german_, {"not:", "nicht:"})});
            inner = no;
            r.simple = false;
        }
        constexpr int kDeepest = 8;  // the game's reader allows four; no file can make this a long way down
        if (const std::string_view name = group_name(*inner); !name.empty() && depth < kDeepest) {
            group(r, *inner, name, std::move(line), depth);
            return;
        }
        const Form* form = inner->is_object() ? condition_form(text_in(*inner, "is")) : nullptr;
        if (form == nullptr || !fits(*inner, *form, "is")) {
            line.kind = LineKind::by_hand;
            const std::string is = text_in(*inner, "is");
            const bool begun = is == "chosen" || is == "race_pick";
            line.pieces.push_back({pick(german_, begun ? Said{"the player began with it (made by hand)",
                                                              "der Spieler hat so begonnen (von Hand gemacht)"}
                                                       : Said{"a condition that was made by hand",
                                                              "eine Bedingung, die von Hand gemacht ist"})});
            r.by_hand = true;
            r.simple = false;
        } else {
            fill(r, line, *inner, *form);
        }
        r.lines.push_back(std::move(line));
    }
    // The outermost "and" or "or" has no line of its own: its word stands between the conditions.
    void group(Rule& r, const JsonValue& v, std::string_view name, RuleLine line, int depth) const {
        const bool some = name == "some";
        const bool outermost = depth == 0 && line.outer.size() <= 3 && !line.negated && !some;
        const Path part = line.part;
        if (!outermost) {
            line.kind = LineKind::group;
            line.pieces.push_back(
                {pick(german_, name == "all"   ? Said{"all of these:", "alles davon:"}
                               : name == "any" ? Said{"one of these:", "eines davon:"}
                                               : Said{"so many of these, at least:", "so viele davon, mindestens:"}),
                 &group_slot()});
            if (some) {
                bool missing = false;
                std::string text = field_text(v, some_slot(), missing);
                line.pieces.push_back({std::move(text), &some_slot(), missing});
            }
            r.simple = false;
            r.lines.push_back(std::move(line));
        }
        const std::string word = some            ? std::string{"-"}
                                 : name == "all" ? pick(german_, {"and", "und"})
                                                 : pick(german_, {"or", "oder"});
        const std::vector<JsonValue>& list = list_in(v, name);
        for (std::size_t i = 0; i < list.size(); ++i) {
            conditions(r, list[i], longer(part, {std::string{name}, i}), outermost ? depth : depth + 1,
                       i > 0 && !some ? &part : nullptr,
                       some    ? std::string_view{word}
                       : i > 0 ? word
                               : "");
        }
    }

    void effects(Rule& r, const JsonValue& list, const Path& at) const {
        for (std::size_t i = 0; i < list.items.size(); ++i) {
            const JsonValue& v = list.items[i];
            const Path here = longer(at, {i});
            RuleLine line{.kind = LineKind::effect, .part = here, .outer = here};
            line.pieces.push_back({"-"});
            const Form* form = v.is_object() ? effect_form(text_in(v, "do")) : nullptr;
            if (form == nullptr || !fits(v, *form, "do")) {
                line.kind = LineKind::by_hand;
                line.pieces.push_back(
                    {pick(german_, {"something that was made by hand", "etwas, das von Hand gemacht ist"})});
                r.by_hand = true;
                r.simple = false;
            } else {
                fill(r, line, v, *form);
            }
            r.lines.push_back(std::move(line));
        }
    }

    void extras(Rule& r, const JsonValue& v, const Form& form) const {
        RuleLine line{.kind = LineKind::extras, .part = r.at, .outer = r.at};
        fill(r, line, v, form);
        // The comma behind the last one ends nothing.
        if (!line.pieces.empty() && line.pieces.back().slot == nullptr) {
            std::string& last = line.pieces.back().text;
            while (!last.empty() && (last.back() == ' ' || last.back() == ',')) {
                last.pop_back();
            }
            if (last.empty()) {
                line.pieces.pop_back();
            }
        }
        if (!line.pieces.empty()) {
            r.lines.push_back(std::move(line));
        }
    }

    // The sentence of a form with the values of the part.
    void fill(Rule& r, RuleLine& line, const JsonValue& v, const Form& form) const {
        const std::size_t first = line.pieces.size();
        const auto say = [&](std::string_view words) {
            if (words.empty()) {
                return;
            }
            if (line.pieces.size() > first && line.pieces.back().slot == nullptr) {
                line.pieces.back().text += words;
            } else {
                line.pieces.push_back({std::string{words}});
            }
        };
        const auto run = [&](const auto& self, std::string_view part) -> void {
            while (!part.empty()) {
                const std::size_t next = part.find_first_of("{[");
                say(part.substr(0, next));
                if (next == std::string_view::npos) {
                    return;
                }
                const bool field = part[next] == '{';
                const std::size_t end = part.find(field ? '}' : ']', next);
                const std::string_view within = part.substr(next + 1, end - next - 1);
                if (field) {
                    // "{whom:d}" asks for the German dative, "{whom:a}" for the accusative.
                    const std::size_t mark = within.find(':');
                    const char as = mark == std::string_view::npos ? '\0' : within[mark + 1];
                    add_field(r, line, v, *form.slot(within.substr(0, mark)), as);
                } else {
                    const std::size_t from = within.find('{') + 1;
                    const std::string_view member = within.substr(from, within.find_first_of(":}", from) - from);
                    const Slot* const slot = form.slot(member);
                    const JsonValue* const where = slot != nullptr ? part_of(document_, v, *slot) : &v;
                    if (where != nullptr && where->find(member) != nullptr) {
                        self(self, within);
                    }
                }
                part.remove_prefix(end + 1);
            }
        };
        const Said& said = !form.raid.en.empty() && sends_raid(map_, text_in(v, "who")) ? form.raid : form.sentence;
        run(run, german_ ? said.de : said.en);
        for (std::size_t i = first; i < line.pieces.size(); ++i) {
            if (line.pieces[i].slot == nullptr) {
                line.pieces[i].text = without_blanks(line.pieces[i].text);
            }
        }
        std::erase_if(line.pieces, [](const RulePiece& p) { return p.text.empty(); });
        r.simple = r.simple && (form.simple || line.kind == LineKind::extras);
    }
    void add_field(Rule& r, RuleLine& line, const JsonValue& v, const Slot& slot, char as) const {
        bool missing = false;
        std::string text = field_text(v, slot, missing);
        // Only the player's word has an article, which follows the case of the sentence.
        if (german_ && as != '\0' && slot.kind == SlotKind::empire && text == "der Spieler") {
            text = as == 'd' ? "dem Spieler" : "den Spieler";
        }
        if (german_ && as == 'd' && slot.raiders && text == "Monster") {
            text = "Monstern";
        }
        line.pieces.push_back({std::move(text), &slot, missing});
        if (slot.kind == SlotKind::place) {
            const std::string id = text_in(v, slot.member);
            if (!id.empty() && std::ranges::find(r.places, id) == r.places.end()) {
                r.places.push_back(id);
            }
        }
        const RuleNumber n = slot.kind == SlotKind::amount ? number_in(v, slot) : RuleNumber{};
        r.simple = r.simple && (!slot.optional || slot.simple || slot.of_count || v.find(slot.member) == nullptr) &&
                   !n.levels && !n.share;
    }

    [[nodiscard]] std::string number_text(const JsonValue& part, const Slot& slot, bool& missing) const {
        const RuleNumber n = number_in(part, slot);
        if (!n.there && (!slot.optional || part.find(slot.member) != nullptr)) {
            return "?";
        }
        missing = false;
        const std::string unit = pick(german_, !n.levels && n.values[0] == 1 ? slot.one : slot.many);
        const std::string out = n.levels ? std::format("{} / {} / {}", n.values[0], n.values[1], n.values[2])
                                         : std::format("{}", n.values[0]);
        if (n.share) {
            return std::format("{} % {}", out, pick(german_, {"of the start", "des Anfangs"}));
        }
        return unit.empty() ? out : std::format("{} {}", out, unit == "BC" ? names_.money : unit);
    }
    [[nodiscard]] std::string word_text(const JsonValue* v, const Slot& slot, bool& missing) const {
        if (v == nullptr && slot.optional) {
            missing = false;
            return pick(german_, slot.words.front().said);
        }
        for (const SlotWord& w : slot.words) {
            if (v == nullptr || !same_json(value_of(slot, w.value), *v)) {
                continue;
            }
            missing = false;
            const std::string name =
                slot.member == "hull" && names_.hull ? names_.hull(static_cast<int>(v->integer)) : std::string{};
            const std::string larger = w.value == "5" ? std::string{} : pick(german_, {" or larger", " oder größer"});
            return name.empty() ? pick(german_, w.said) : name + larger;
        }
        return "?";
    }

    // One row of a list: when, and what.
    [[nodiscard]] std::string in_short(const Rule& r) const {
        const auto asks = [&](const RuleLine& l) {
            return l.kind != LineKind::head && l.kind != LineKind::extras && l.outer.size() > r.at.size() &&
                   l.outer[r.at.size()] == Step{std::string{"when"}};
        };
        const auto does = [&](const RuleLine& l) {
            return l.kind == LineKind::effect || (l.kind == LineKind::by_hand && !asks(l));
        };
        const auto of = [&](const auto& wanted, std::size_t most) {
            std::string out;
            std::size_t count = 0;
            for (const RuleLine& line : r.lines) {
                if (!wanted(line)) {
                    continue;
                }
                if (++count > most) {
                    return out + " ...";
                }
                std::string one = sentence({line});
                one = one.starts_with("- ") ? one.substr(2) : one;
                const bool joined = !line.pieces.empty() && line.pieces.front().slot == &join_slot();
                out += (out.empty() ? "" : joined ? " " : ", ") + one;
            }
            return out;
        };
        constexpr std::size_t kMost = 2;
        if (r.ref.kind == RuleKind::goal) {
            std::string out = of(asks, kMost);
            for (const RuleLine& line : r.lines) {
                out += line.kind == LineKind::extras ? ", " + sentence({line}) : std::string{};
            }
            return out;
        }
        if (r.ref.kind == RuleKind::defeat) {
            return of(asks, kMost);
        }
        if (r.ref.kind == RuleKind::start) {
            return of(does, kMost + 1);
        }
        const bool turn_alone = r.turn > 0 && r.turn_at.size() == r.at.size() + 1;
        const std::string when =
            turn_alone ? std::format("{} {}", pick(german_, {"Turn", "Spielzug"}), r.turn) : of(asks, kMost);
        return std::format("{}: {}", when, of(does, kMost));
    }

    const Document& document_;
    const JsonValue& map_;
    std::string station_;
    const RuleNames& names_;
    bool german_;
    const JsonValue* words_;
    std::set<std::string> flags_{}, counters_{}, scenes_{}, results_{}, groups_{};
    mutable bool in_goal_ = false, in_event_ = false;
};

}  // namespace

const Slot& join_slot() {
    static const Slot slot{.member = "+join",
                           .kind = SlotKind::word,
                           .ask = {"Must both be so, or is one enough?", "Muss beides gelten, oder genügt eines?"},
                           .words = {{"all", {"and", "und"}}, {"any", {"or", "oder"}}}};
    return slot;
}
const Slot& group_slot() {
    static const Slot slot{.member = "+group",
                           .kind = SlotKind::word,
                           .ask = {"How many of these must be so?", "Wie viele davon müssen gelten?"},
                           .words = {{"all", {"all of these:", "alles davon:"}},
                                     {"any", {"one of these:", "eines davon:"}},
                                     {"some", {"so many of these, at least:", "so viele davon, mindestens:"}}}};
    return slot;
}
const Slot& some_slot() {
    static const Slot slot{.member = "count",
                           .kind = SlotKind::amount,
                           .ask = {"How many of these, at least?", "Wie viele davon mindestens?"},
                           .most = 16};
    return slot;
}

std::vector<Rule> read_rules(const Document& document, std::string_view station, const RuleNames& names, bool german) {
    const auto [at, map] = map_of(document, station);
    return map != nullptr ? Reader{document, *map, station, names, german}.all() : std::vector<Rule>{};
}

bool rule_at(const std::vector<Rule>& rules, const Path& in_map, RuleRef& rule, std::size_t& line) {
    const auto begins = [&](const Path& part) {
        return part.size() <= in_map.size() && std::equal(part.begin(), part.end(), in_map.begin());
    };
    for (const Rule& r : rules) {
        if (!begins(r.at)) {
            continue;
        }
        rule = r.ref;
        line = 0;
        std::size_t longest = 0;
        for (std::size_t i = 0; i < r.lines.size(); ++i) {
            if (const Path& part = r.lines[i].outer; begins(part) && part.size() > longest) {
                longest = part.size();
                line = i;
            }
        }
        return true;
    }
    return false;
}

RulePlace place_in_rules(const std::vector<Rule>& rules, const Path& in_map) {
    RuleRef ref;
    std::size_t number = 0;
    if (!rule_at(rules, in_map, ref, number)) {
        return {};
    }
    const Rule& rule = *std::ranges::find(rules, ref, &Rule::ref);
    const RuleLine& line = rule.lines[number];
    if (line.kind == LineKind::by_hand) {
        return {.by_hand = true};
    }
    const bool inside =
        in_map.size() > line.part.size() && std::equal(line.part.begin(), line.part.end(), in_map.begin());
    const auto* member = inside ? std::get_if<std::string>(&in_map[line.part.size()]) : nullptr;
    if (member == nullptr) {
        return {};
    }
    // The fields of a goal stand on two lines, its head and what else belongs to it.
    for (const RuleLine& l : rule.lines) {
        for (const RulePiece& p : l.part == line.part ? l.pieces : std::vector<RulePiece>{}) {
            // Per cent of what there was at the start stand in the field of the number (#2764).
            if (p.slot != nullptr && (p.slot->member == *member || (p.slot->share && *member == "of_start"))) {
                return {.member = std::string{p.slot->member}};
            }
        }
    }
    // A member of the whole that no sentence has; those of a condition or an effect all have a field, or it is by hand.
    return {.by_hand = rule.by_hand && line.part == rule.at && *member != "when" && *member != "then"};
}

std::string place_words(const Document& document, std::string_view station, std::string_view place,
                        const RuleNames& names) {
    const auto [node, map] = map_of(document, station);
    const std::size_t at = map != nullptr ? index_of(list_in(*map, "places"), place) : kNoIndex;
    if (at == kNoIndex) {
        return shown_id(place);
    }
    const JsonValue& found = list_in(*map, "places")[at];
    const JsonValue* words = document.find({words_file_of(document)});
    if (std::string name = words != nullptr ? text_in(*words, text_in(found, "name")) : std::string{}; !name.empty()) {
        return name;
    }
    const auto star = whole_in(found, "star");
    constexpr std::int64_t kFar = 999;
    const std::string own =
        star && names.star ? names.star(static_cast<int>(std::clamp<std::int64_t>(*star, -1, kFar))) : std::string{};
    return own.empty() ? shown_id(place) : own;
}

std::string_view member_in(const JsonValue& part, const Slot& slot) noexcept {
    if (slot.kind == SlotKind::past) {
        for (const std::string_view other : {"goal", "scene"}) {
            if (part.find(other) != nullptr) {
                return other;
            }
        }
    }
    return slot.member;
}

Path count_path(const Document& document, const JsonValue& part) {
    const Path list{std::string{kMain}, std::string{"variables"}};
    const JsonValue* all = document.find(list);
    const std::size_t at = all != nullptr ? index_of(all->items, text_in(part, "variable")) : kNoIndex;
    return at == kNoIndex || text_in(all->items[at], "type") != "counter" ? Path{} : longer(list, {at});
}

const JsonValue* part_of(const Document& document, const JsonValue& part, const Slot& slot) {
    if (!slot.of_count) {
        return &part;
    }
    const Path at = count_path(document, part);
    return at.empty() ? nullptr : document.find(at);
}

RuleNumber number_in(const JsonValue& part, const Slot& slot) {
    RuleNumber out;
    // What counts when the file says nothing: once, one turn; else what a new field begins with.
    const bool one = slot.member == "hold_turns" || slot.member == "count";
    out.values.fill(one ? 1 : slot.usual);
    const JsonValue* v = part.find(slot.member);
    if (v == nullptr && slot.share) {
        v = part.find("of_start");
        out.share = v != nullptr;
    }
    if (v != nullptr && v->is_integer()) {
        out.values.fill(v->integer);
        out.there = true;
    } else if (v != nullptr && slot.kind == SlotKind::amount && only(*v, {"easy", "normal", "hard"})) {
        const auto easy = whole_in(*v, "easy"), normal = whole_in(*v, "normal"), hard = whole_in(*v, "hard");
        if (easy && normal && hard) {
            out.values = {*easy, *normal, *hard};
            out.levels = out.there = true;
        }
    }
    return out;
}

std::vector<RuleChoice> choices_for(const Document& document, std::string_view station, const Path& part,
                                    const Slot& slot, const RuleNames& names, bool german) {
    std::vector<RuleChoice> out;
    const auto [node, map] = map_of(document, station);
    const JsonValue* here = map != nullptr ? inside(*map, part) : nullptr;
    here = here != nullptr ? part_of(document, *here, slot) : nullptr;
    const JsonValue* file = document.find({std::string{kMain}});
    if (here == nullptr || file == nullptr) {
        return out;
    }
    const Reader read{document, *map, station, names, german};
    const JsonValue* now = here->find(slot.member);
    // A value with the words its field has.
    const auto add = [&](const JsonValue& value) {
        bool missing = false;
        Slot plain = slot;  // the value alone, without the count it belongs to
        plain.of_count = false;
        std::string words = read.field_text(object_of({{slot.member, value}}), plain, missing);
        out.push_back({value, std::move(words), now != nullptr && same_json(*now, value)});
    };
    const auto ids_in = [&](const JsonValue& where, std::string_view list, std::string_view type = {}) {
        for (const JsonValue& v : list_in(where, list)) {
            if (const std::string id = text_in(v, "id"); !id.empty() && (type.empty() || text_in(v, "type") == type)) {
                add(text_value(id));
            }
        }
    };
    const auto fresh = [&](Said words) { out.push_back({{}, pick(german, words), false, 0}); };
    switch (slot.kind) {
        case SlotKind::word:
        case SlotKind::truth:
            for (const SlotWord& w : slot.words) {
                if (slot.member.starts_with('+')) {  // how conditions are joined: a name of the group itself
                    out.push_back({text_value(w.value), pick(german, w.said), here->find(w.value) != nullptr});
                } else {
                    add(value_of(slot, w.value));
                }
            }
            if (now == nullptr && slot.optional) {
                out.front().on = true;
            }
            break;
        case SlotKind::empire:
            for (const JsonValue& e : list_in(*map, "empires")) {
                const About side = text_in(e, "control") == "human" ? About::player : About::rival;
                if (const std::string id = text_in(e, "id"); !id.empty() && slot.only.value_or(side) == side) {
                    add(text_value(id));
                }
            }
            for (const std::string_view who : {campaign::kInvaders, campaign::kMonsters}) {
                if (slot.raiders && sends_raid(*map, who)) {
                    add(text_value(who));
                }
            }
            break;
        case SlotKind::past: {
            // Everything of this map but the part that waits; of the scenes those it shows, with a script all of them.
            const std::set<std::string> here_shown = scenes_shown(*map, list_in(*file, "scenes"));
            const bool script = file->find("script") != nullptr;
            for (const auto& [member, where, list] :
                 {std::tuple{std::string_view{"event"}, map, std::string_view{"triggers"}},
                  std::tuple{std::string_view{"goal"}, map, std::string_view{"goals"}},
                  std::tuple{std::string_view{"scene"}, file, std::string_view{"scenes"}}}) {
                const std::vector<JsonValue>& all = list_in(*where, list);
                for (std::size_t i = 0; i < all.size(); ++i) {
                    const JsonValue value = text_value(text_in(all[i], "id"));
                    const JsonValue* own = here->find(member);
                    const bool on = own != nullptr && same_json(*own, value);
                    const bool elsewhere = member == "scene" && !script && !here_shown.contains(value.string);
                    if (value.string.empty() || (!on && (elsewhere || waits_in(part, list, i)))) {
                        continue;
                    }
                    bool missing = false;
                    out.push_back({.value = value,
                                   .words = read.field_text(object_of({{member, value}}), slot, missing),
                                   .on = on,
                                   .member = member});
                }
            }
            break;
        }
        case SlotKind::place:
            ids_in(*map, "places");
            break;
        case SlotKind::goal:
            ids_in(*map, "goals");
            break;
        case SlotKind::technology:
        case SlotKind::building:
        case SlotKind::leader:
            for (std::int64_t n = slot.least; n <= slot.most; ++n) {
                const bool named = !names.data || !names.data(slot.kind, static_cast<int>(n)).empty();
                if (named || (now != nullptr && now->is_integer() && now->integer == n)) {
                    add(number_value(n));
                }
            }
            break;
        case SlotKind::flag:
            ids_in(*file, "variables", "flag");
            fresh({"something new ...", "etwas Neues ..."});
            break;
        case SlotKind::counter:
            ids_in(*file, "variables", "counter");
            fresh({"a new count ...", "eine neue Zahl ..."});
            break;
        case SlotKind::scene:
            ids_in(*file, "scenes");
            break;
        case SlotKind::group:
            for (const std::string& id : groups_of(*map)) {
                add(text_value(id));
            }
            if (text_in(*here, "do") == "create_ships") {
                fresh({"a new name ...", "ein neuer Name ..."});
            }
            break;
        case SlotKind::result: {
            std::set<std::string> ids{"won", "lost"};
            for (const JsonValue& link : list_in(*map, "links")) {
                ids.insert(text_in(link, "on"));
            }
            if (now != nullptr && now->is_string()) {
                ids.insert(now->string);
            }
            ids.erase("");
            for (const std::string& id : ids) {
                add(text_value(id));
            }
            std::ranges::stable_partition(
                out, [](const RuleChoice& c) { return c.value.string == "won" || c.value.string == "lost"; });
            fresh({"another end ...", "ein anderes Ende ..."});
            break;
        }
        case SlotKind::design: {
            // Those of this map that fit to who gets them, then the ready ones that are not among them.
            const std::string who = text_in(*here, "who");
            for (const JsonValue& d : list_in(*map, "designs")) {
                if (const std::string id = text_in(d, "id"); !id.empty() && ship_fits(*map, text_in(d, "kind"), who)) {
                    add(text_value(id));
                }
            }
            std::set<std::string> taken;
            std::ranges::transform(out, std::inserter(taken, taken.end()), &RuleChoice::words);
            for (std::size_t i = 0; i < ready_ships().size(); ++i) {
                if (std::string words = read.ready_words(ready_ships()[i]);
                    !taken.contains(words) && ship_fits(*map, ready_ships()[i].kind, who)) {
                    out.push_back({{}, std::move(words), false, static_cast<int>(i)});
                }
            }
            break;
        }
        case SlotKind::amount:
        case SlotKind::whole:
        case SlotKind::text:
        case SlotKind::note:
            break;
    }
    return out;
}

}  // namespace openmoo2::editor
