// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The parts of a window as window.lua names them (#2804): what it can say, in which order, how much, and that a fault
// leaves nothing. Needs no game: the facts are made up.
#include "openmoo2/scripting/page.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>
#include <vector>

#include "openmoo2/scripting/lua_engine.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace openmoo2::scripting;

namespace {

using Part = PagePart::Kind;
using Shown = PageValue::Kind;

// A player with a treasury of 120 who does not know anything else.
class Facts final : public GameAccess {
public:
    bool throws = false;
    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        if (throws) {
            throw std::runtime_error("the game failed");
        }
        if (question == Function::turn) {
            return Value{std::int64_t{7}};
        }
        if (question == Function::own && args[0] == Value{std::string{"treasury"}}) {
            return Value{std::int64_t{120}};
        }
        return Value{};
    }
    // The mod has every text but "missing".
    std::string refusal(const Command& command) const override {
        return !command.args.empty() && command.args[0] == Value{std::string{"missing"}} ? "no such text" : "";
    }
    std::string apply(const Command& /*command*/) override { throw std::logic_error("a window gives no orders"); }
};

FilledPage filled(const std::string& body, const GameAccess& facts = Facts{}) {
    const auto engine = make_lua_engine();
    return fill_page(*engine, "on('page', function(event) " + body + "\nend)", facts,
                     {.event = Event::page, .turn = 7});
}
std::string fault(const std::string& body) {
    const FilledPage page = filled(body);
    INFO(body);
    CHECK(page.result.fault == Fault::error);
    CHECK(page.page.empty());  // half a window is none
    return page.result.message;
}

}  // namespace

TEST_CASE("window script: its parts and values come out as it has named them", "[scripting][window]") {
    const FilledPage out = filled(R"(
        page.heading('head')
        page.text('words') page.number(event.turn) page.word('more') page.number(nil) page.empire_name(0)
        page.table() page.column('one') page.column('two')
        for i = 1, 2 do page.row() page.colony_name(i) page.number(i * 10) end
        page.row() page.number(game.own('food'))
        page.bar('debt', game.own('treasury'), 500)
        page.bar('left', nil, 1))");
    INFO(out.result.message);
    REQUIRE(out.result.fault == Fault::none);
    CHECK(out.listens);
    const Page expected{
        {.kind = Part::heading, .word = "head"},
        {.kind = Part::text,
         .word = "words",
         .places = {{.kind = Shown::number, .number = 7},
                    {.kind = Shown::word, .word = "more"},
                    {},
                    {.kind = Shown::empire, .number = 0}}},
        {.kind = Part::table,
         .columns = {"one", "two"},
         .rows = {{{.kind = Shown::colony, .number = 1}, {.kind = Shown::number, .number = 10}},
                  {{.kind = Shown::colony, .number = 2}, {.kind = Shown::number, .number = 20}},
                  {{}}}},  // not known is not 0
        {.kind = Part::bar, .word = "debt", .value = {.kind = Shown::number, .number = 120}, .most = 500},
        {.kind = Part::bar, .word = "left", .most = 1}};
    CHECK(out.page == expected);
}

TEST_CASE("window script: it has no orders and nothing of the other scripts", "[scripting][window][security]") {
    for (const char* body : {"act.tell(1, 'hello')", "act = {} act.tell(1, 'hello')", "game.treasury(1)",
                             "game.flag('seen')", "game.empires()", "page.tell(1, 'hello')", "message('hello')"}) {
        CHECK_THAT(fault(body), ContainsSubstring("nil value"));
    }
    CHECK_THAT(fault("page.heading = nil"), ContainsSubstring("read-only"));
    const auto engine = make_lua_engine();
    // A text that listens to a turn is none for a window, and one without `page` shows nothing.
    const FilledPage turn =
        fill_page(*engine, "on('turn_end', function() end)", Facts{}, {.event = Event::page, .turn = 1});
    CHECK(turn.result.fault == Fault::error);
    const FilledPage silent = fill_page(*engine, "local a = 1", Facts{}, {.event = Event::page, .turn = 1});
    CHECK(silent.result.fault == Fault::none);
    CHECK_FALSE(silent.listens);
    CHECK(silent.page.empty());
    CHECK_THAT(fill_page(*engine, "\nerror('here')", Facts{}, {.event = Event::page, .turn = 1}).result.message,
               ContainsSubstring("window.lua:2:"));
    CHECK(place_of("window.lua:2: here").line == 2);
}

TEST_CASE("window script: a value needs a place, a row a table, a column its turn", "[scripting][window]") {
    CHECK_THAT(fault("page.number(1)"), ContainsSubstring("no text or row"));
    CHECK_THAT(fault("page.row()"), ContainsSubstring("needs a table"));
    CHECK_THAT(fault("page.table() page.row()"), ContainsSubstring("needs a table with columns"));
    CHECK_THAT(fault("page.column('a')"), ContainsSubstring("before the first row"));
    CHECK_THAT(fault("page.table() page.column('a') page.row() page.column('b')"),
               ContainsSubstring("before the first row"));
    CHECK_THAT(fault("page.table() page.column('a') page.number(1)"), ContainsSubstring("no row yet"));
    CHECK_THAT(fault("page.table() page.column('a') page.row() page.number(1) page.number(2)"),
               ContainsSubstring("the table has 1 columns"));
    CHECK_THAT(fault("page.heading('missing')"), ContainsSubstring("page.heading: no such text ('missing')"));
    for (const char* wrong : {"page.heading('Not a key')", "page.heading(1)", "page.heading()", "page.number('1')",
                              "page.number(1.5)", "page.number(2000000000)", "page.bar('a', 1, 0)",
                              "page.colony_name(0)", "page.empire_name(-1)", "page.table(1)", "page.text('a', 'b')"}) {
        (void)fault(wrong);
    }
}

// Each limit alone: one less is allowed.
TEST_CASE("window script: the size of a window has limits", "[scripting][window][security]") {
    const auto parts = [](std::size_t n) { return std::format("for i = 1, {} do page.heading('a') end", n); };
    CHECK(filled(parts(kMostPageParts)).page.size() == kMostPageParts);
    CHECK_THAT(fault(parts(kMostPageParts + 1)), ContainsSubstring("more than 200 parts"));
    const auto columns = [](std::size_t n) {
        return std::format("page.table() for i = 1, {} do page.column('a') end", n);
    };
    CHECK(filled(columns(kMostPageColumns)).page.at(0).columns.size() == kMostPageColumns);
    CHECK_THAT(fault(columns(kMostPageColumns + 1)), ContainsSubstring("more than 8 columns"));
    // The rows of all tables count together.
    const auto rows = [](std::size_t n) {
        return std::format("for t = 1, 2 do page.table() page.column('a') for i = 1, {} do page.row() end end", n);
    };
    CHECK(filled(rows(kMostPageRows / 2)).page.at(1).rows.size() == kMostPageRows / 2);
    CHECK_THAT(fault(rows(kMostPageRows / 2 + 1)), ContainsSubstring("more than 500 rows"));
    const auto places = [](std::size_t n) {
        return std::format("page.text('a') for i = 1, {} do page.number(i) end", n);
    };
    CHECK(filled(places(kMostPagePlaces)).page.at(0).places.size() == kMostPagePlaces);
    CHECK_THAT(fault(places(kMostPagePlaces + 1)), ContainsSubstring("more than 9 values"));
}

TEST_CASE("window script: the largest table there can be fits into its work", "[scripting][window]") {
    const FilledPage out = filled(
        "page.table() for c = 1, 8 do page.column('a') end\n"
        "for r = 1, 500 do page.row() for c = 1, 8 do page.number(r * c) end end");
    INFO(out.result.message << ", " << out.result.instructions << " instructions");
    CHECK(out.result.fault == Fault::none);
    CHECK(out.result.instructions < kWindowLimits.instructions * 3 / 4);  // and leaves some for the questions
    const FilledPage endless = filled("while true do end");
    CHECK(endless.result.fault == Fault::instructions);
    const FilledPage caught = filled("page.heading('a') while true do pcall(game.turn) end");
    CHECK(caught.result.fault == Fault::instructions);
    CHECK(caught.page.empty());
}

TEST_CASE("window script: every filling begins from nothing", "[scripting][window]") {
    const std::string text = "n = (n or 0) + 1 on('page', function() n = n + 1 page.text('a') page.number(n) end)";
    const auto engine = make_lua_engine();
    const FilledPage first = fill_page(*engine, text, Facts{}, {.event = Event::page, .turn = 1}),
                     second = fill_page(*engine, text, Facts{}, {.event = Event::page, .turn = 1});
    CHECK(first.page == second.page);
    CHECK(first.result.instructions == second.result.instructions);
    CHECK(first.page.at(0).places.at(0).number == 2);
}

TEST_CASE("window script: what the game throws is no error of the script", "[scripting][window]") {
    Facts facts;
    facts.throws = true;
    const auto engine = make_lua_engine();
    CHECK_THROWS_AS(
        fill_page(*engine, "on('page', function() pcall(game.turn) end)", facts, {.event = Event::page, .turn = 1}),
        std::runtime_error);
}
