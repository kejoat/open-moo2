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
#include "script_names.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Function;
using scripting::PageValue;
using scripting::Value;

constexpr std::string_view kUnknown = "-";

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
        return {};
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
                return Unexpected{std::string{"this is no question for a window"}};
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
        WindowPart out{.kind = part.kind, .most = part.most};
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
        }
        return std::string{kUnknown};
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

}  // namespace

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
    constexpr std::size_t kLongestDetail = 500;
    out.detail = scripting::clean_text(page.result.message, kLongestDetail);
    out.parts = Writer(mod, facts, language).parts(page.page);
    OPENMOO2_LOG_DEBUG("mods", "window of {}: {} parts, {} instructions, {}", log::untrusted(mod.head.id),
                       out.parts.size(), out.instructions, scripting::to_string(out.fault));
    return out;
}

}  // namespace openmoo2::mods
