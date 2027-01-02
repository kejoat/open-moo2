// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fills a window of a mod: the answers of window.lua out of plain facts, and its parts as finished texts (window.hpp).
#include "openmoo2/mods/window.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/sim/commands.hpp"
#include "script_names.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Function;
using scripting::PageValue;
using scripting::Value;

constexpr std::string_view kUnknown = "-";
constexpr std::size_t kLongestDetail = 500;

// Letters of a UTF-8 text.
std::size_t letters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

// At most so many letters, the dots of a cut text included.
std::string cut(const std::string& text, std::size_t most) {
    constexpr std::size_t kDots = 5;  // " ... "
    return letters(text) <= most ? text : shortened(text, most - std::min(most, kDots));
}

Value or_nil(const std::optional<std::int64_t>& number) {
    return number ? Value{*number} : Value{};
}

// One of the numbers that stand in the record of the turns, too.
std::optional<std::int64_t> number_of(const sim::TurnNumbers& n, std::string_view what) {
    return what == "income"           ? std::optional<std::int64_t>{n.income}
           : what == "production"     ? std::optional<std::int64_t>{n.production}
           : what == "research"       ? std::optional<std::int64_t>{n.research}
           : what == "food"           ? std::optional<std::int64_t>{n.food}
           : what == "population"     ? std::optional<std::int64_t>{n.population}
           : what == "command_used"   ? std::optional<std::int64_t>{n.command_used}
           : what == "command_points" ? std::optional<std::int64_t>{n.command_points}
                                      : std::nullopt;
}

// The entry of a list that the script counts from 1; null = there is none.
template <class T>
const T* entry(const std::vector<T>& list, const Value& number) {
    const std::int64_t n = std::get<std::int64_t>(number);
    return n >= 1 && static_cast<std::uint64_t>(n) <= list.size() ? &list[static_cast<std::size_t>(n) - 1] : nullptr;
}

bool has(const std::vector<std::int64_t>& rising, std::int64_t number) {
    return std::ranges::binary_search(rising, number);
}

// The place of a word in the list of answers that its parameter has: a job.
std::size_t place_of_word(Function function, std::size_t param, const Value& arg) {
    const auto& words = scripting::info(function).params[param].choices;
    return static_cast<std::size_t>(std::ranges::find(words, std::get<std::string>(arg)) - words.begin());
}

// A checked order of the list as the program takes it on.
WindowOrder window_order(const scripting::Command& c) {
    using Kind = WindowOrder::Kind;
    const auto number = [&c](std::size_t i) { return std::get<std::int64_t>(c.args[i]); };
    const auto place = [&number](std::size_t i) { return static_cast<std::size_t>(number(i)); };
    switch (c.function) {
        case Function::tax:
            return {.kind = Kind::tax, .amount = number(0)};
        case Function::research:
            return {.kind = Kind::research, .thing = place(0)};
        case Function::build:
            return {.kind = Kind::build, .thing = place(0), .amount = number(1)};
        case Function::unbuild:
            return {.kind = Kind::unbuild, .thing = place(0), .amount = number(1)};
        case Function::buy:
            return {.kind = Kind::buy, .thing = place(0)};
        case Function::people:
            return {.kind = Kind::people,
                    .thing = place(0),
                    .from = place_of_word(c.function, 1, c.args[1]),
                    .to = place_of_word(c.function, 2, c.args[2]),
                    .amount = number(3)};
        case Function::send:
            return {.kind = Kind::send, .thing = place(0), .to = place(1)};
        case Function::post:
            return {.kind = Kind::post, .thing = place(0), .to = place(1)};
        case Function::war:
            return {.kind = Kind::war, .thing = place(0)};
        case Function::scrap:
            return {.kind = Kind::scrap, .thing = place(0)};
        case Function::sell:
            return {.kind = Kind::sell, .thing = place(0), .amount = number(1)};
        default:
            return {.kind = Kind::dismiss, .thing = place(0)};
    }
}

// What window.lua may ask, answered from the facts alone.
class WindowAccess final : public scripting::GameAccess {
public:
    WindowAccess(const Mod& mod, std::span<const ShownNumber> shown, const WindowFacts& facts)
        : mod_(mod), shown_(shown), facts_(facts) {}

    // The game can hold more than a script is told: then it hears the limit, as main.lua does.
    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        Expected<Value, std::string> answer = known(question, args);
        const scripting::Param& row = scripting::info(question).result;
        if (answer && row.kind == scripting::Kind::integer) {
            if (auto* number = std::get_if<std::int64_t>(&*answer)) {
                *number = std::clamp(*number, row.min, row.max);
            }
        }
        return answer;
    }
    // Whether a part names something that is not there.
    std::string refusal(const scripting::Command& command) const override {
        if (command.args.empty()) {
            return {};
        }
        if (!scripting::info(command.function).part) {
            return order_fault(command);
        }
        const Value& first = command.args.front();
        const std::string& language = mod_.head.default_language;
        if (const auto* name = std::get_if<std::string>(&first); name != nullptr && !mod_.words.has(*name, language)) {
            return std::format("there is no text {} in text/{}.json", *name, language);
        }
        if (command.function == Function::colony_name && entry(facts_.colonies, first) == nullptr) {
            return std::format("he has {} colonies", facts_.colonies.size());
        }
        if (command.function == Function::empire_name && std::get<std::int64_t>(first) != 0 &&
            entry(facts_.empires, first) == nullptr) {
            return std::format("he knows {} empires", facts_.empires.size());
        }
        return orders() ? name_fault(*orders(), command.function, first)
               : scripting::info(command.function).since >= kSinceOrders && command.function != Function::button
                   ? std::string{kNoOrders}
                   : std::string{};
    }
    // A window has no orders: its parts never come here.
    std::string apply(const scripting::Command& /*command*/) override { return "a window gives no orders"; }

private:
    [[nodiscard]] Expected<Value, std::string> known(Function question, std::span<const Value> args) const {
        switch (question) {
            case Function::turn:
                return Value{facts_.turn};
            case Function::shown:
                return shown(args[0]);
            case Function::own:
                return own(std::get<std::string>(args[0]));
            case Function::own_at:
                return own_at(std::get<std::string>(args[0]), std::get<std::int64_t>(args[1]));
            case Function::colony:
                return colony(entry(facts_.colonies, args[0]), std::get<std::string>(args[1]));
            case Function::met_empires:
                return Value{static_cast<std::int64_t>(facts_.empires.size())};
            case Function::relation:
                return relation(entry(facts_.empires, args[0]));
            case Function::dealings:
                return dealings(entry(facts_.empires, args[0]), std::get<std::string>(args[1]));
            default:
                if (!orders()) {
                    return Unexpected{std::string{kNoOrders}};
                }
                return of_orders(*orders(), question, args);
        }
    }

    // ---- what a mod that asks for orders may know besides ----

    // All panels beside a screen share their facts, so another mod can have asked for these: this one has them only
    // when its own file does.
    [[nodiscard]] OrderFacts* orders() const noexcept {
        return mod_.wants_orders() && facts_.orders ? &*facts_.orders : nullptr;
    }

    static constexpr int kSinceOrders = 3;
    static constexpr std::string_view kNoOrders = "mod.json names no \"orders\"";

    [[nodiscard]] static Value yes_or_no(bool yes) { return Value{std::int64_t{yes ? 1 : 0}}; }
    [[nodiscard]] static Expected<Value, std::string> of_orders(OrderFacts& o, Function question,
                                                                std::span<const Value> args) {
        need_for(o, question, args);
        switch (question) {
            case Function::tax_now:
                return Value{o.tax};
            case Function::choices:
                return Value{static_cast<std::int64_t>(o.choices.size())};
            case Function::fleets:
                return Value{static_cast<std::int64_t>(o.fleets.size())};
            case Function::stars:
                return Value{static_cast<std::int64_t>(o.stars.size())};
            case Function::leaders:
                return Value{static_cast<std::int64_t>(o.leaders.size())};
            case Function::choice:
                return choice(entry(o.choices, args[0]), std::get<std::string>(args[1]));
            case Function::fleet:
                return fleet(entry(o.fleets, args[0]), std::get<std::string>(args[1]));
            case Function::star:
                return star(entry(o.stars, args[0]), std::get<std::string>(args[1]));
            case Function::leader:
                return leader(entry(o.leaders, args[0]), std::get<std::string>(args[1]));
            default:
                return of_building(entry(o.colonies, args[0]), question, args);
        }
    }
    [[nodiscard]] static Expected<Value, std::string> of_building(const OrderFacts::Colony* c, Function question,
                                                                  std::span<const Value> args) {
        switch (question) {
            case Function::item:
                return c == nullptr                         ? Value{}
                       : entry(c->list, args[1]) == nullptr ? Value{}
                                                            : Value{*entry(c->list, args[1])};
            case Function::can_build:
                return Value{c != nullptr && has(c->can_build, std::get<std::int64_t>(args[1]))};
            case Function::has_building:
                return Value{c != nullptr && has(c->buildings, std::get<std::int64_t>(args[1]))};
            case Function::price:
                return c == nullptr ? Value{} : or_nil(c->price);
            case Function::people_at:
                return c == nullptr ? Value{} : Value{c->people.at(place_of_word(question, 1, args[1]))};
            default:
                return Unexpected{std::string{"this is no question for a window"}};
        }
    }
    [[nodiscard]] static Value choice(const OrderFacts::Choice* c, std::string_view what) {
        return c == nullptr           ? Value{}
               : what == "technology" ? Value{c->technology}
               : what == "cost"       ? Value{c->cost}
                                      : yes_or_no(c->chosen);
    }
    [[nodiscard]] static Value fleet(const OrderFacts::Fleet* f, std::string_view what) {
        return f == nullptr         ? Value{}
               : what == "star"     ? Value{f->star}
               : what == "ships"    ? Value{f->ships}
               : what == "armed"    ? Value{f->armed}
               : what == "settlers" ? Value{f->settlers}
                                    : Value{f->transports};
    }
    [[nodiscard]] static Value star(const OrderFacts::Star* s, std::string_view what) {
        return s == nullptr         ? Value{}
               : what == "colonies" ? Value{s->colonies}
               : what == "armed"    ? Value{s->armed}
               : what == "explored" ? yes_or_no(s->explored)
                                    : yes_or_no(s->open);
    }
    [[nodiscard]] static Value leader(const OrderFacts::Leader* l, std::string_view what) {
        return l == nullptr        ? Value{}
               : what == "level"   ? Value{l->level}
               : what == "governs" ? yes_or_no(l->governs)
                                   : Value{l->colony};
    }
    // Fetches what a question, a name or an order is about.
    static void need_for(OrderFacts& o, Function function, std::span<const Value> args) {
        const auto place = [&args](std::size_t i) {
            return static_cast<std::size_t>(std::max<std::int64_t>(std::get<std::int64_t>(args[i]), 0));
        };
        switch (function) {
            case Function::choices:
            case Function::choice:
            case Function::research:
            case Function::choice_name:
                return o.need(OrderPart::choices);
            case Function::item:
            case Function::has_building:
            case Function::people_at:
            case Function::unbuild:
            case Function::buy:
            case Function::people:
            case Function::sell:
                return o.need(OrderPart::colonies);
            case Function::can_build:
            case Function::price:
            case Function::build:
                return o.need(OrderPart::offers, place(0));
            case Function::fleets:
            case Function::fleet:
            case Function::stars:
            case Function::star:
            case Function::send:
            case Function::scrap:
            case Function::star_name:
                return o.need(OrderPart::stars);
            case Function::leaders:
            case Function::leader:
            case Function::dismiss:
            case Function::leader_name:
                return o.need(OrderPart::leaders);
            case Function::post:
                o.need(OrderPart::colonies);
                return o.need(OrderPart::leaders);
            case Function::item_name:
                return o.need(OrderPart::items);
            default:
                return;  // the tax rate, and what the other facts hold
        }
    }
    // Whether a name for a place of a text is not there.
    [[nodiscard]] static std::string name_fault(OrderFacts& o, Function part, const Value& number) {
        need_for(o, part, {&number, 1});
        const bool missing = part == Function::choice_name   ? entry(o.choices, number) == nullptr
                             : part == Function::star_name   ? entry(o.stars, number) == nullptr
                             : part == Function::leader_name ? entry(o.leaders, number) == nullptr
                             : part == Function::item_name   ? !o.items.contains(std::get<std::int64_t>(number))
                                                             : false;
        return missing ? std::string{"it is not in the list"} : std::string{};
    }
    // Why the order cannot be given by what he knows; the game has the last word when it is given.
    [[nodiscard]] std::string order_fault(const scripting::Command& command) const {
        if (!orders()) {
            return std::string{kNoOrders};
        }
        OrderFacts& o = *orders();
        const std::vector<Value>& args = command.args;
        need_for(o, command.function, args);
        const auto number = [&args](std::size_t i) { return std::get<std::int64_t>(args[i]); };
        const auto no = [](bool wrong, std::string_view why) { return wrong ? std::string{why} : std::string{}; };
        const OrderFacts::Colony* const c = entry(o.colonies, args[0]);
        constexpr std::string_view kNoColony = "he has no such colony";
        switch (command.function) {
            case Function::tax:
                return no(number(0) % sim::kTaxRateStep != 0, "the tax rate goes in tens");
            case Function::research:
                return no(entry(o.choices, args[0]) == nullptr, "there is no such research target");
            case Function::build:
                return c == nullptr ? std::string{kNoColony}
                                    : no(!has(c->can_build, number(1)) || c->list.size() >= OrderFacts::kMostItems,
                                         "the colony cannot build it, or its list is full");
            case Function::unbuild:
                return c == nullptr ? std::string{kNoColony}
                                    : no(entry(c->list, args[1]) == nullptr, "nothing stands there in its list");
            case Function::buy:
            case Function::people:
                return no(c == nullptr, kNoColony);
            case Function::send: {
                const auto* to = entry(o.stars, args[1]);
                return entry(o.fleets, args[0]) == nullptr
                           ? std::string{"he has no such fleet"}
                           : no(to == nullptr || !to->open, "a mod may not send a fleet there");
            }
            case Function::post: {
                const auto* who = entry(o.leaders, args[0]);
                return who == nullptr || !who->governs
                           ? std::string{"he has no such colony leader"}
                           : no(number(1) != 0 && entry(o.colonies, args[1]) == nullptr, kNoColony);
            }
            case Function::war:
                return no(entry(facts_.empires, args[0]) == nullptr, "he knows no such empire");
            case Function::scrap:
                return no(entry(o.fleets, args[0]) == nullptr, "he has no such fleet");
            case Function::sell:
                if (c == nullptr || !has(c->buildings, number(1))) {
                    return std::string{c == nullptr ? kNoColony : "the building does not stand there"};
                }
                return number(1) == sim::kCapitalBuilding
                           ? std::string{"the game never sells the capital building"}
                           : no(c->sold, "one of its buildings was sold this turn already");
            case Function::dismiss:
                return no(entry(o.leaders, args[0]) == nullptr, "he has no such leader");
            default:
                return "this is no order for a window";
        }
    }
    [[nodiscard]] Expected<Value, std::string> shown(const Value& arg) const {
        const auto name = shown_name(mod_, arg);
        if (!name) {
            return Unexpected{name.error()};
        }
        const auto his = [&](const ShownNumber& n) { return n.empire == facts_.person && n.name == *name; };
        const auto at = std::ranges::find_if(shown_, his);
        return at == shown_.end() ? Value{} : Value{at->number};
    }
    [[nodiscard]] Value own(std::string_view what) const {
        return what == "treasury"   ? Value{facts_.treasury}
               : what == "colonies" ? Value{static_cast<std::int64_t>(facts_.colonies.size())}
                                    : or_nil(number_of(facts_.now, what));
    }
    // The record counts the turns that are over: what it notes behind turn 7 is how turn 8 begins.
    [[nodiscard]] Value own_at(std::string_view what, std::int64_t turn) const {
        if (turn == facts_.turn) {
            return own(what);
        }
        const auto at = std::ranges::lower_bound(facts_.turns, turn - 1, {},
                                                 [](const sim::TurnNumbers& n) { return std::int64_t{n.turn}; });
        return at == facts_.turns.end() || at->turn != turn - 1 ? Value{} : or_nil(number_of(*at, what));
    }
    [[nodiscard]] static Value colony(const WindowFacts::Colony* c, std::string_view what) {
        return c == nullptr                ? Value{}
               : what == "population"      ? Value{c->population}
               : what == "most_population" ? Value{c->most_population}
               : what == "production"      ? Value{c->production}
               : what == "food"            ? Value{c->food}
               : what == "research"        ? Value{c->research}
               : what == "income"          ? Value{c->income}
                                           : Value{};
    }
    [[nodiscard]] static Value relation(const WindowFacts::Empire* e) {
        const std::span<const std::string_view> words = scripting::info(Function::relation).result.choices;
        return e == nullptr || !e->relation || *e->relation >= words.size() ? Value{}
                                                                            : Value{std::string{words[*e->relation]}};
    }
    [[nodiscard]] static Value dealings(const WindowFacts::Empire* e, std::string_view what) {
        return e == nullptr         ? Value{}
               : what == "trade"    ? or_nil(e->trade)
               : what == "research" ? or_nil(e->research)
               : what == "spies"    ? or_nil(e->spies)
                                    : Value{};
    }

    const Mod& mod_;
    std::span<const ShownNumber> shown_;
    const WindowFacts& facts_;
};

// Turns the named parts into finished texts: the author's words, the program's names, numbers.
class Writer {
public:
    Writer(const Mod& mod, const WindowFacts& facts, std::string_view language)
        : mod_(mod), facts_(facts), language_(language) {}

    std::vector<WindowPart> parts(const scripting::Page& page) {
        std::vector<WindowPart> out;
        for (const scripting::PagePart& part : page) {
            if (left_ < kLeast) {
                break;
            }
            out.push_back(one(part));
        }
        return out;
    }

private:
    WindowPart one(const scripting::PagePart& part) {
        WindowPart out{.kind = part.kind, .most = part.most, .button = part.button, .number = part.number};
        if (part.kind != WindowPart::Kind::table) {
            out.text = taken(filled(part), kLongestWindowText);
        }
        if (part.kind == WindowPart::Kind::bar && part.value.kind == PageValue::Kind::number) {
            out.value = part.value.number;
        }
        for (const std::string& column : part.columns) {
            out.columns.push_back(taken(words(column), kLongestWindowCell));
        }
        for (const std::vector<PageValue>& row : part.rows) {
            std::vector<WindowPart::Cell>& cells = out.rows.emplace_back();
            for (const PageValue& value : row) {
                cells.push_back(
                    {.text = left_ < kLeast ? std::string{} : taken(written(value), kLongestWindowCell),
                     .number = value.kind == PageValue::Kind::number || value.kind == PageValue::Kind::unknown});
            }
            cells.resize(part.columns.size());  // a row that stops early has empty cells behind it
        }
        return out;
    }

    // A text of the author as one line: no line break of his makes two lines that could look like another speaker.
    [[nodiscard]] std::string words(const std::string& name) const {
        std::string out = mod_.words.find(name, language_, mod_.head.default_language);
        std::ranges::replace(out, '\n', ' ');
        return with_units(out, facts_.units);  // before any value stands in it
    }
    [[nodiscard]] std::string written(const PageValue& value) const {
        const auto place = static_cast<std::size_t>(std::max<std::int64_t>(value.number, 1) - 1);
        switch (value.kind) {
            case PageValue::Kind::unknown:
                return std::string{kUnknown};
            case PageValue::Kind::number:
                return std::format("{}", value.number);
            case PageValue::Kind::word:
                return words(value.word);
            case PageValue::Kind::empire:
                return value.number == 0               ? facts_.own_name
                       : place < facts_.empires.size() ? facts_.empires[place].name
                                                       : std::string{kUnknown};
            case PageValue::Kind::colony:
                return place < facts_.colonies.size() ? facts_.colonies[place].name : std::string{kUnknown};
            case PageValue::Kind::choice:
                return named(&OrderFacts::choices, place);
            case PageValue::Kind::star:
                return named(&OrderFacts::stars, place);
            case PageValue::Kind::leader:
                return named(&OrderFacts::leaders, place);
            case PageValue::Kind::item: {
                const bool known = facts_.orders && facts_.orders->items.contains(value.number);
                return known ? facts_.orders->items.at(value.number) : std::string{kUnknown};
            }
        }
        return std::string{kUnknown};
    }
    // The name of a thing in one of the lists that the orders have.
    template <class T>
    [[nodiscard]] std::string named(std::vector<T> OrderFacts::* list, std::size_t place) const {
        return facts_.orders && place < ((*facts_.orders).*list).size() ? ((*facts_.orders).*list)[place].name
                                                                        : std::string{kUnknown};
    }
    // {1} to {9} of the text by its values, in one pass: what stands in a value is never looked through again. A place
    // without a value is not known.
    [[nodiscard]] std::string filled(const scripting::PagePart& part) const {
        const std::string text = words(part.word);
        std::vector<std::string> values;  // a text may name each of them more than a thousand times
        for (const PageValue& value : part.places) {
            values.push_back(cut(written(value), kLongestWindowCell));
        }
        constexpr std::size_t kPlace = 3;  // "{1}"
        std::string out;
        for (std::size_t i = 0; i < text.size();) {
            const bool place = i + kPlace <= text.size() && text[i] == '{' && text[i + 1] >= '1' &&
                               text[i + 1] <= '9' && text[i + 2] == '}';
            if (!place) {
                out += text[i++];
                continue;
            }
            const auto n = static_cast<std::size_t>(text[i + 1] - '1');
            out += n < values.size() ? values[n] : std::string{kUnknown};
            i += kPlace;
        }
        return out;
    }
    // So much of the text as one may be long and the window has room for.
    std::string taken(std::string text, std::size_t most) {
        if (left_ < kLeast) {
            return {};
        }
        text = cut(text, std::min(most, left_));
        left_ -= std::min(left_, letters(text));
        return text;
    }

    const Mod& mod_;
    const WindowFacts& facts_;
    std::string_view language_;
    static constexpr std::size_t kLeast = 20;  // with fewer letters left the window is full
    std::size_t left_ = kMostWindowLetters;
};

// The author's texts that the parts of a window name: a whole text, the head of a column, a word in a cell or in a
// place of a text.
TextRooms rooms_of(const scripting::Page& page) {
    TextRooms out;
    const auto words = [&out](const std::vector<PageValue>& values) {
        for (const PageValue& value : values) {
            if (value.kind == PageValue::Kind::word) {
                note_room(out, value.word, kLongestWindowCell);
            }
        }
    };
    for (const scripting::PagePart& part : page) {
        if (part.kind != WindowPart::Kind::table) {
            note_room(out, part.word, kLongestWindowText);
        }
        words(part.places);
        for (const std::string& column : part.columns) {
            note_room(out, column, kLongestWindowCell);
        }
        for (const std::vector<PageValue>& row : part.rows) {
            words(row);
        }
    }
    return out;
}

}  // namespace

void note_room(TextRooms& rooms, const std::string& name, std::size_t most) {
    const auto at = rooms.try_emplace(name, most).first;
    at->second = std::min(at->second, most);
}

void OrderFacts::need(OrderPart part, std::size_t colony) {
    if (!fetch) {
        return;
    }
    if (part == OrderPart::offers) {
        need(OrderPart::colonies);
        if (colony < 1 || colony > colonies.size() || std::exchange(colonies[colony - 1].offered, true)) {
            return;
        }
    } else if (std::exchange(there.at(static_cast<std::size_t>(part)), true)) {
        return;
    }
    fetch(*this, part, colony);
}

void OrderFacts::need_all() {
    for (const OrderPart part :
         {OrderPart::choices, OrderPart::colonies, OrderPart::items, OrderPart::stars, OrderPart::leaders}) {
        need(part);
    }
    for (std::size_t c = 1; c <= colonies.size(); ++c) {
        need(OrderPart::offers, c);
    }
}

std::int64_t item_number(std::int16_t code) noexcept {
    constexpr std::int16_t kFirstShip = -100;
    return code > 0 ? code : code <= kFirstShip ? kItemShip : kItemSpecial - code;
}

std::optional<std::int16_t> item_code(std::int64_t number) noexcept {
    if (number > 0 && number < kItemSpecial) {
        return static_cast<std::int16_t>(number);
    }
    return number > kItemSpecial && number < kItemShip ? std::optional{static_cast<std::int16_t>(kItemSpecial - number)}
                                                       : std::nullopt;
}

bool binds(WindowOrder::Kind kind) noexcept {
    return kind >= WindowOrder::Kind::war;
}

WindowOrders ask_orders(const Mod& mod, std::span<const ShownNumber> shown, const WindowFacts& facts,
                        const WindowPress& press) {
    WindowOrders out;
    const bool pressed = !press.button.empty();
    if (mod.window.empty() || !facts.orders || !mod.orders.at(pressed ? 0 : 1)) {
        return out;
    }
    const auto engine = scripting::make_lua_engine();
    const WindowAccess access(mod, shown, facts);
    const scripting::EventInfo moment{.event = pressed ? scripting::Event::press : scripting::Event::my_turn,
                                      .turn = facts.turn,
                                      .button = press.button,
                                      .number = press.number};
    const scripting::CollectedOrders collected = scripting::collect_orders(*engine, mod.window, access, moment);
    out.fault = collected.result.fault;
    out.instructions = collected.result.instructions;
    out.listens = collected.listens;
    out.detail = scripting::clean_text(collected.result.message, kLongestDetail);
    for (const scripting::Command& c : collected.orders) {
        out.orders.push_back(window_order(c));
    }
    OPENMOO2_LOG_DEBUG("mods", "window of {}: {} orders named, {} instructions, {}", log::untrusted(mod.head.id),
                       out.orders.size(), out.instructions, scripting::to_string(out.fault));
    return out;
}

std::string with_units(std::string_view text, const Units& units) {
    std::string out;
    while (!text.empty()) {
        const std::size_t at = std::min(text.find('{'), text.size());
        out += text.substr(0, at);
        text.remove_prefix(at);
        bool found = false;
        for (const auto& [place, unit] :
             {std::pair{std::string_view{"{money}"}, std::string_view{units.money}},
              std::pair{std::string_view{"{research}"}, std::string_view{units.research}}}) {
            if (!found && text.starts_with(place)) {
                out += unit;
                text.remove_prefix(place.size());
                found = true;
            }
        }
        if (!found && !text.empty()) {  // a brace of another kind
            out += text.front();
            text.remove_prefix(1);
        }
    }
    return out;
}

FilledWindow fill_window(const Mod& mod, std::span<const ShownNumber> shown, const WindowFacts& facts,
                         std::string_view language, std::string_view panel) {
    FilledWindow out;
    if (mod.window.empty()) {
        return out;
    }
    const auto engine = scripting::make_lua_engine();
    const WindowAccess access(mod, shown, facts);
    scripting::EventInfo moment{.event = scripting::Event::page, .turn = facts.turn};
    if (!panel.empty()) {
        moment.event = scripting::Event::panel;
        moment.screen = panel;
        moment.colony = static_cast<std::int64_t>(facts.colony_on_screen);
    }
    const scripting::FilledPage page = scripting::fill_page(*engine, mod.window, access, moment);
    out.fault = page.result.fault;
    out.instructions = page.result.instructions;
    out.listens = page.listens;
    static_assert(kOrderMoments[0] == "press" && kOrderMoments[1] == "my_turn");
    const auto has = [&page](scripting::Event e) {
        return ((page.result.events >> static_cast<unsigned>(e)) & 1U) != 0;
    };
    out.orders = {has(scripting::Event::press), has(scripting::Event::my_turn)};
    out.detail = scripting::clean_text(page.result.message, kLongestDetail);
    out.parts = Writer(mod, facts, language).parts(page.page);
    out.texts = rooms_of(page.page);
    OPENMOO2_LOG_DEBUG("mods", "window of {}: {} parts, {} instructions, {}", log::untrusted(mod.head.id),
                       out.parts.size(), out.instructions, scripting::to_string(out.fault));
    return out;
}

}  // namespace openmoo2::mods
