// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The parts of a window as window.lua names them (page.hpp). No Lua in here.
#include "openmoo2/scripting/page.hpp"

#include <format>
#include <new>

namespace openmoo2::scripting {
namespace {

// The value of an argument that may be nil.
PageValue number_or_unknown(const Value& arg) {
    const auto* number = std::get_if<std::int64_t>(&arg);
    return number == nullptr ? PageValue{} : PageValue{.kind = PageValue::Kind::number, .number = *number};
}

}  // namespace

std::string PageBuilder::begin(PagePart part) {
    if (page_.size() >= kMostPageParts) {
        return std::format("more than {} parts in one window", kMostPageParts);
    }
    page_.push_back(std::move(part));
    return {};
}

// A value goes where the script has written last: into the newest row of a table, else into the next place of the text.
std::string PageBuilder::put(PageValue value) {
    if (page_.empty()) {
        return "there is no text or row yet that it could stand in";
    }
    PagePart& last = page_.back();
    if (last.kind != PagePart::Kind::table) {
        if (last.places.size() >= kMostPagePlaces) {
            return std::format("more than {} values for one text", kMostPagePlaces);
        }
        last.places.push_back(std::move(value));
        return {};
    }
    if (last.rows.empty()) {
        return "the table has no row yet: page.row() begins one";
    }
    if (last.rows.back().size() >= last.columns.size()) {
        return std::format("the row is full: the table has {} columns", last.columns.size());
    }
    last.rows.back().push_back(std::move(value));
    return {};
}

std::string PageBuilder::add(Function part, std::span<const Value> args) {
    using Part = PagePart::Kind;
    const auto text_name = [&args] { return std::get<std::string>(args[0]); };
    const auto in_list = [&args](PageValue::Kind kind) {
        return PageValue{.kind = kind, .number = std::get<std::int64_t>(args[0])};
    };
    const bool in_table = !page_.empty() && page_.back().kind == Part::table;
    switch (part) {
        case Function::heading:
            return begin({.kind = Part::heading, .word = text_name()});
        case Function::text:
            return begin({.kind = Part::text, .word = text_name()});
        case Function::table:
            return begin({.kind = Part::table});
        case Function::bar:
            return begin({.kind = Part::bar,
                          .word = text_name(),
                          .value = number_or_unknown(args[1]),
                          .most = std::get<std::int64_t>(args[2])});
        case Function::button:
            if (buttons_ >= kMostPageButtons) {
                return std::format("more than {} buttons in one window", kMostPageButtons);
            }
            ++buttons_;
            return begin({.kind = Part::button,
                          .word = text_name(),
                          .button = std::get<std::string>(args[1]),
                          .number = std::get<std::int64_t>(args[2])});
        case Function::column:
            if (!in_table || !page_.back().rows.empty()) {
                return "columns are named behind page.table() and before the first row";
            }
            if (page_.back().columns.size() >= kMostPageColumns) {
                return std::format("more than {} columns in one table", kMostPageColumns);
            }
            page_.back().columns.push_back(text_name());
            return {};
        case Function::row:
            if (!in_table || page_.back().columns.empty()) {
                return "a row needs a table with columns before it";
            }
            if (rows_ >= kMostPageRows) {
                return std::format("more than {} rows in one window", kMostPageRows);
            }
            ++rows_;
            page_.back().rows.emplace_back();
            return {};
        case Function::number:
            return put(number_or_unknown(args[0]));
        case Function::word:
            return put({.kind = PageValue::Kind::word, .word = text_name()});
        case Function::empire_name:
            return put(in_list(PageValue::Kind::empire));
        case Function::colony_name:
            return put(in_list(PageValue::Kind::colony));
        case Function::choice_name:
            return put(in_list(PageValue::Kind::choice));
        case Function::star_name:
            return put(in_list(PageValue::Kind::star));
        case Function::leader_name:
            return put(in_list(PageValue::Kind::leader));
        case Function::item_name:
            return put(in_list(PageValue::Kind::item));
        default:
            return "this is no part of a window";
    }
}

// Runs the text for a window. What this PC cannot do is a fault of its own, not one of the script.
namespace {
EngineResult run_window(ScriptEngine& engine, const ScriptText& text, const EventInfo& moment, ApiSession& session,
                        const Limits& limits) {
    try {
        return engine.run(text, moment, session, limits);
    } catch (const MachineFault& fault) {
        return {.fault = Fault::machine, .message = fault.what()};
    } catch (const std::bad_alloc&) {
        return {.fault = Fault::machine, .message = "this PC has no memory left"};
    }
}
bool listens_to(const EngineResult& result, Event event) {
    return ((result.events >> static_cast<unsigned>(event)) & 1U) != 0;
}
}  // namespace

CollectedOrders collect_orders(ScriptEngine& engine, const ScriptText& text, const GameAccess& facts,
                               const EventInfo& moment) {
    CollectedOrders out;
    ApiSession session(facts, moment.event == Event::press ? OrderMoment::press : OrderMoment::my_turn);
    out.result = run_window(engine, text, moment, session, kOrderLimits);
    out.listens = listens_to(out.result, moment.event);
    if (out.result.fault == Fault::none) {
        out.orders = session.commands();
    }
    return out;
}

FilledPage fill_page(ScriptEngine& engine, const ScriptText& text, const GameAccess& facts, const EventInfo& moment) {
    FilledPage out;
    PageBuilder builder;
    ApiSession session(facts, builder);
    out.result = run_window(engine, text, moment, session, moment.event == Event::panel ? kPanelLimits : kWindowLimits);
    out.listens = listens_to(out.result, moment.event);
    if (out.result.fault == Fault::none) {
        out.page = builder.take();
    }
    return out;
}

}  // namespace openmoo2::scripting
