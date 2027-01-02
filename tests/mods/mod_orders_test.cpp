// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders of a window (#2847) without a program around them: "orders" in mod.json, what a mod that asks for them may
// know besides, each order against those facts, and the line of the settled turn in a save.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "mod_support.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using Kind = mods::WindowOrder::Kind;

namespace {

test::ModFiles with(const std::string& window, const std::string& more = R"("orders": ["press", "my_turn"])") {
    test::ModFiles files = test::mod_files("test.orders", "", more);
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = R"({"title": "T", "a": "{1}"})";
        }
    }
    files.emplace_back("script/main.lua", "on('turn_end', function() end)");
    if (!window.empty()) {
        files.emplace_back("script/window.lua", window);
    }
    return files;
}
std::shared_ptr<const mods::Mod> mod_of(const test::ModFiles& files) {
    const mods::ReadMod read = test::read_mod(files);
    INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);
    return read.mod;
}
std::string mistake(const test::ModFiles& files) {
    const mods::ReadMod read = test::read_mod(files);
    REQUIRE_FALSE(read.mod);
    return read.problems.front().sentence(Language::english);
}

// Two colonies, two stars of which the second is open, one fleet, a colony leader and one for ships.
mods::WindowFacts facts() {
    mods::WindowFacts out{.turn = 4, .colonies = {{.name = "One"}, {.name = "Two"}}, .empires = {{.name = "They"}}};
    mods::OrderFacts o;
    o.tax = 20;
    o.choices = {{.name = "First", .technology = 11, .cost = 80, .chosen = true}, {.name = "Second"}};
    o.colonies = {{.list = {7, 300}, .can_build = {3, 202}, .buildings = {5, 9}, .price = 120, .people = {4, 3, 1}},
                  {.list = {1, 2, 3, 4, 5, 6, 7}, .can_build = {202}}};
    o.stars = {{.name = "Home", .colonies = 2, .armed = 1, .explored = true},
               {.name = "Far", .explored = true, .open = true}};
    o.fleets = {{.star = 1, .ships = 3, .armed = 1, .settlers = 1, .transports = 0}};
    o.leaders = {{.name = "Gov", .level = 2, .governs = true, .colony = 1}, {.name = "Cap", .level = 1}};
    o.items = {{3, "Three"}, {202, "Goods"}};
    out.orders = std::move(o);
    return out;
}

// The orders behind a press; a refused one leaves `false`, which `body` can look at.
mods::WindowOrders asked(const std::string& body, const mods::WindowFacts& of = facts()) {
    const auto mod = mod_of(with("on('press', function(e) " + body + " end)"));
    return mods::ask_orders(*mod, {}, of, {.button = "go", .number = 1});
}
mods::WindowOrder one(const std::string& call) {
    const mods::WindowOrders out = asked(std::format("assert({} == true)", call));
    INFO(call << ": " << out.detail);
    REQUIRE(out.orders.size() == 1);
    return out.orders[0];
}
bool refused(const std::string& call) {
    const mods::WindowOrders out = asked(std::format("assert({} == false)", call));
    INFO(call << ": " << out.detail);
    CHECK(out.fault == scripting::Fault::none);
    return out.orders.empty();
}

}  // namespace

TEST_CASE("mod orders: mod.json says what the mod wants", "[mods][script][orders]") {
    const std::string window = "on('press', function() end)";
    CHECK(mod_of(with(window))->orders == std::array{true, true});
    CHECK(mod_of(with(window, R"("orders": ["my_turn"])"))->orders == std::array{false, true});
    CHECK_FALSE(mod_of(with(window, ""))->wants_orders());
    CHECK_THAT(mistake(with("")), ContainsSubstring("\"orders\" are given by script/window.lua"));
    CHECK_THAT(mistake(with(window, R"("orders": ["war"])")), ContainsSubstring("must be \"press\" or \"my_turn\""));
    CHECK_THAT(mistake(with(window, R"("orders": [1])")), ContainsSubstring("must be \"press\" or \"my_turn\""));
    CHECK_THAT(mistake(with(window, R"("orders": ["press", "press"])")), ContainsSubstring("twice"));
    // It is part of what the player allows: with it the mod is another one.
    CHECK(mods::script_mark(*mod_of(with(window))) != mods::script_mark(*mod_of(with(window, ""))));
}

TEST_CASE("mod orders: without asking for them nothing runs and nothing more is known", "[mods][script][orders]") {
    const auto none =
        mod_of(with("on('press', function() act.tax(10) end) on('my_turn', function() act.tax(10) end)", ""));
    CHECK_FALSE(mods::ask_orders(*none, {}, facts(), {.button = "go"}).listens);
    const auto press_only = mod_of(with(
        "on('press', function() act.tax(10) end) on('my_turn', function() act.tax(10) end)", R"("orders": ["press"])"));
    CHECK(mods::ask_orders(*press_only, {}, facts(), {.button = "go"}).orders.size() == 1);
    CHECK(mods::ask_orders(*press_only, {}, facts(), {}).orders.empty());
    // Another mod beside the same screen has asked for them, and they share their facts: this one knows nothing all the
    // same.
    for (const std::string call : {"game.fleets()", "game.star(1, 'open')", "game.tax()"}) {
        INFO(call);
        const auto other = mod_of(with("on('panel', function() local x = " + call + " end)", R"("panels": ["map"])"));
        CHECK(mods::fill_window(*other, {}, facts(), "en", "map").fault == scripting::Fault::error);
        const auto asks = mod_of(
            with("on('panel', function() local x = " + call + " end)", R"("panels": ["map"], "orders": ["press"])"));
        CHECK(mods::fill_window(*asks, {}, facts(), "en", "map").fault == scripting::Fault::none);
    }
    mods::WindowFacts plain = facts();
    plain.orders.reset();
    CHECK(mods::ask_orders(*press_only, {}, plain, {.button = "go"}).orders.empty());
    for (const std::string call : {"game.fleets()", "game.tax()", "page.text('a') page.star_name(1)"}) {
        INFO(call);
        const auto page = mod_of(
            with("on('page', function() local x = " + (call.starts_with("page") ? "1 " + call : call) + " end)", ""));
        CHECK(mods::fill_window(*page, {}, plain, "en").fault == scripting::Fault::error);
    }
}

TEST_CASE("mod orders: what can be known for them", "[mods][script][orders]") {
    const std::vector<std::pair<std::string, std::string>> all{
        {"game.tax()", "20"},
        {"game.choices()", "2"},
        {"game.choice(1, 'technology')", "11"},
        {"game.choice(1, 'cost')", "80"},
        {"game.choice(1, 'chosen')", "1"},
        {"game.choice(2, 'chosen')", "0"},
        {"game.choice(3, 'chosen')", "nil"},
        {"game.item(1, 2)", "300"},
        {"game.item(1, 3)", "nil"},
        {"game.item(3, 1)", "nil"},
        {"game.can_build(1, 202)", "true"},
        {"game.can_build(1, 5)", "false"},
        {"game.can_build(9, 5)", "false"},
        {"game.has_building(1, 9)", "true"},
        {"game.has_building(2, 9)", "false"},
        {"game.price(1)", "120"},
        {"game.price(2)", "nil"},
        {"game.people(1, 'workers')", "3"},
        {"game.people(5, 'workers')", "nil"},
        {"game.fleets()", "1"},
        {"game.fleet(1, 'star')", "1"},
        {"game.fleet(1, 'settlers')", "1"},
        {"game.fleet(2, 'ships')", "nil"},
        {"game.stars()", "2"},
        {"game.star(1, 'armed')", "1"},
        {"game.star(1, 'open')", "0"},
        {"game.star(2, 'open')", "1"},
        {"game.leaders()", "2"},
        {"game.leader(1, 'governs')", "1"},
        {"game.leader(2, 'governs')", "0"},
        {"game.leader(1, 'colony')", "1"},
        {"game.leader(3, 'level')", "nil"},
    };
    for (const auto& [question, answer] : all) {
        const mods::WindowOrders out = asked(std::format("assert({} == {})", question, answer));
        INFO(question << ": " << out.detail);
        CHECK(out.fault == scripting::Fault::none);
    }
    const auto page =
        mod_of(with("on('page', function() page.button('a', 'go', 5) page.star_name(2) page.button('a', "
                    "'go', 6) page.leader_name(1) page.text('a') page.choice_name(2) page.text('a') "
                    "page.item_name(202) end)"));
    const mods::FilledWindow filled = mods::fill_window(*page, {}, facts(), "en");
    INFO(filled.detail);
    REQUIRE(filled.parts.size() == 4);
    CHECK(filled.parts[0].kind == mods::WindowPart::Kind::button);
    CHECK(filled.parts[0].text == "Far");
    CHECK(filled.parts[0].button == "go");
    CHECK(filled.parts[0].number == 5);
    CHECK(filled.parts[1].text == "Gov");
    CHECK(filled.parts[2].text == "Second");
    CHECK(filled.parts[3].text == "Goods");
    for (const std::string wrong : {"star_name(3)", "leader_name(3)", "choice_name(3)", "item_name(4)"}) {
        const auto bad = mod_of(with("on('page', function() page.text('a') page." + wrong + " end)"));
        CHECK(mods::fill_window(*bad, {}, facts(), "en").fault == scripting::Fault::error);
    }
}

TEST_CASE("mod orders: each order of the list, right and wrong", "[mods][script][orders][security]") {
    CHECK(one("act.tax(50)") == mods::WindowOrder{.kind = Kind::tax, .amount = 50});
    CHECK(refused("act.tax(15)"));
    CHECK(one("act.research(2)") == mods::WindowOrder{.kind = Kind::research, .thing = 2});
    CHECK(refused("act.research(3)"));
    CHECK(one("act.build(1, 202)") == mods::WindowOrder{.kind = Kind::build, .thing = 1, .amount = 202});
    CHECK(refused("act.build(1, 300)"));  // a ship that is being built
    CHECK(refused("act.build(1, 5)"));
    CHECK(refused("act.build(2, 202)"));  // the list is full
    CHECK(refused("act.build(3, 202)"));
    CHECK(one("act.unbuild(1, 2)") == mods::WindowOrder{.kind = Kind::unbuild, .thing = 1, .amount = 2});
    CHECK(refused("act.unbuild(1, 3)"));
    CHECK(one("act.buy(2)") == mods::WindowOrder{.kind = Kind::buy, .thing = 2});
    CHECK(refused("act.buy(3)"));
    CHECK(one("act.people(1, 'scientists', 'farmers', 2)") ==
          mods::WindowOrder{.kind = Kind::people, .thing = 1, .from = 2, .to = 0, .amount = 2});
    CHECK(refused("act.people(3, 'scientists', 'farmers', 2)"));
    CHECK(one("act.send(1, 2)") == mods::WindowOrder{.kind = Kind::send, .thing = 1, .to = 2});
    CHECK(refused("act.send(1, 1)"));  // not open
    CHECK(refused("act.send(1, 3)"));
    CHECK(refused("act.send(2, 2)"));
    CHECK(one("act.post(1, 2)") == mods::WindowOrder{.kind = Kind::post, .thing = 1, .to = 2});
    CHECK(one("act.post(1, 0)") == mods::WindowOrder{.kind = Kind::post, .thing = 1});
    CHECK(refused("act.post(2, 1)"));  // serves on ships
    CHECK(refused("act.post(1, 3)"));
    CHECK(one("act.declare_war(1)") == mods::WindowOrder{.kind = Kind::war, .thing = 1});
    CHECK(refused("act.declare_war(2)"));
    CHECK(one("act.scrap(1)") == mods::WindowOrder{.kind = Kind::scrap, .thing = 1});
    CHECK(refused("act.scrap(2)"));
    CHECK(one("act.sell(1, 5)") == mods::WindowOrder{.kind = Kind::sell, .thing = 1, .amount = 5});
    CHECK(refused("act.sell(1, 3)"));
    CHECK(refused("act.sell(1, 9)"));  // it stands there, and the game never sells it (#3038)
    mods::WindowFacts sold = facts();
    sold.orders->colonies[0].sold = true;
    CHECK(asked("assert(act.sell(1, 5) == false)", sold).orders.empty());
    CHECK(one("act.dismiss(2)") == mods::WindowOrder{.kind = Kind::dismiss, .thing = 2});
    CHECK(refused("act.dismiss(3)"));
    // And everything that binds is known as such by the program, too.
    for (std::size_t k = 0; k < mods::kWindowOrderKinds; ++k) {
        const auto kind = static_cast<Kind>(k);
        CHECK(mods::binds(kind) ==
              (kind == Kind::war || kind == Kind::scrap || kind == Kind::sell || kind == Kind::dismiss));
    }
}

TEST_CASE("mod orders: the trial of the tool presses every button and begins a turn", "[mods][script][orders]") {
    const auto tried = [](const std::string& window, const std::string& more) {
        return mods::try_script(*mod_of(with(window, more))).problems;
    };
    const std::string both = R"("orders": ["press", "my_turn"])", press = R"("orders": ["press"])";
    const std::string page = "on('page', function() page.button('a', 'one', 1) page.button('a', 'two', 2) end)\n";
    CHECK(tried(page + "on('press', function(e) act.tax(10 * e.number) end) on('my_turn', function() act.tax(0) end)",
                both)
              .empty());
    // A mistake behind the second button alone, in the third line.
    const auto second = tried(page + "on('press', function(e)\nif e.button == 'two' then error('no') end end)", press);
    REQUIRE(second.size() == 1);
    CHECK(second[0].line == 3);
    CHECK_FALSE(second[0].warning);
    CHECK_THAT(second[0].sentence(Language::english), ContainsSubstring("press, button \"two\""));
    // One that only an empire with fleets meets.
    const auto large = tried(page +
                                 "on('press', function() end) on('my_turn', function() if game.fleets() > 0 then "
                                 "error('no') end end)",
                             both);
    REQUIRE(large.size() == 1);
    CHECK_THAT(large[0].sentence(Language::english), ContainsSubstring("large empire, my_turn"));
    // A text that is not there is told with its name, its file and the line of the script (#3044).
    const auto missing = tried("on('page', function()\npage.text('zzz') end)", "");
    REQUIRE(missing.size() == 1);
    CHECK(missing[0].line == 2);
    CHECK_THAT(missing[0].sentence(Language::english), ContainsSubstring("there is no text zzz in text/en.json"));
    // What can never happen is only a warning.
    for (const auto& [window, more, words] : std::vector<std::array<std::string, 3>>{
             {page, "", "does not name \"press\""},
             {page, press, "no function for the moment \"press\""},
             {"on('page', function() page.text('a') end) on('press', function() end)", press, "there is no button"},
             {page + "on('press', function() end)", both, "no function for this moment"},
             // A function that mod.json does not name never acts (#3043).
             {page + "on('press', function() end) on('my_turn', function() act.tax(0) end)", press,
              "does not name \"my_turn\""},
             {"on('page', function() page.text('a') end) on('my_turn', function() act.tax(0) end)", "",
              "does not name \"my_turn\""},
             {"on('page', function() page.text('a') end) on('press', function() act.tax(0) end)", "",
              "does not name \"press\""}}) {
        INFO(words);
        const auto problems = tried(window, more);
        REQUIRE(problems.size() == 1);
        CHECK(problems[0].warning);
        CHECK_THAT(problems[0].sentence(Language::english), ContainsSubstring(words));
    }
}

TEST_CASE("mod orders: a window that has only a function for the start of a turn is told, too (#3043)",
          "[mods][script][orders]") {
    std::string all;
    for (const auto& p : mods::try_script(*mod_of(with("on('my_turn', function() act.tax(0) end)", ""))).problems) {
        all += p.sentence(Language::english) + "\n";
    }
    CHECK_THAT(all, ContainsSubstring("does not name \"my_turn\" in \"orders\""));
}

TEST_CASE("mod orders: the number of an item leads back to its code, and no other one does", "[mods][script][orders]") {
    for (int code = -99; code <= 48; ++code) {
        if (code != 0) {
            CAPTURE(code);
            CHECK(mods::item_code(mods::item_number(static_cast<std::int16_t>(code))) ==
                  static_cast<std::int16_t>(code));
        }
    }
    CHECK(mods::item_number(-100) == mods::kItemShip);
    CHECK(mods::item_number(-2100) == mods::kItemShip);
    for (const std::int64_t none :
         {std::int64_t{0}, std::int64_t{-1}, mods::kItemSpecial, mods::kItemShip, std::int64_t{999}}) {
        CHECK_FALSE(mods::item_code(none).has_value());
    }
}

TEST_CASE("mod orders: the settled turn stands in the save, for a mod that acts by itself alone",
          "[mods][script][orders][saves]") {
    const auto again = [](const mods::GameScripts& scripts, const std::vector<std::string>& lines) {
        return mods::read_scripts(mods::script_files(scripts), lines, *test::shipped_rules().numbers,
                                  test::shipped_limits());
    };
    const std::string window = "on('press', function() end)";
    mods::GameScripts scripts = mods::scripts_of(std::vector{mod_of(with(window))});
    // Nothing is settled: no line of it among those that every script has.
    const std::vector<std::string> plain = mods::script_lines(scripts);
    const auto settled = [](const std::string& line) { return line.starts_with("settled"); };
    CHECK(std::ranges::none_of(plain, settled));
    const auto and_line = [](std::vector<std::string> out, const std::string& line) {
        out.push_back(line);
        return out;
    };
    scripts[0].settled = 12;
    const std::vector<std::string> lines = mods::script_lines(scripts);
    CHECK(lines == and_line(plain, "settled 12"));
    const mods::ReadScripts read = again(scripts, lines);
    REQUIRE(read.scripts.size() == 1);
    CHECK(read.scripts[0].runs());
    CHECK(read.scripts[0].settled == 12);
    CHECK(mods::script_lines(read.scripts) == lines);
    for (const std::string wrong :
         {"settled 0", "settled -1", "settled x", "settled", "settled 1 2", "settled 9999999999999"}) {
        INFO(wrong);
        CHECK_FALSE(again(scripts, and_line(plain, wrong)).scripts.at(0).runs());
    }
    CHECK_FALSE(again(scripts, and_line(lines, lines.back())).scripts.at(0).runs());
    // A mod that does not ask for the moment has no such line, whatever a save says.
    mods::GameScripts other = mods::scripts_of(std::vector{mod_of(with(window, R"("orders": ["press"])"))});
    other[0].settled = 12;
    CHECK(std::ranges::none_of(mods::script_lines(other), settled));
    CHECK_FALSE(again(other, and_line(mods::script_lines(other), "settled 12")).scripts.at(0).runs());
}
