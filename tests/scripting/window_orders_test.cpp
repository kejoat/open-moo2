// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two moments in which a window may order something for the player (#2847), in the closed room: where an order may
// stand, how many there can be, what binds stands alone, and that a fault leaves nothing. The facts are made up.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <format>
#include <string>
#include <vector>

#include "openmoo2/scripting/lua_engine.hpp"
#include "openmoo2/scripting/page.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace openmoo2::scripting;

namespace {

// Knows nothing and refuses only the tax rate 50.
class Facts final : public GameAccess {
public:
    Expected<Value, std::string> ask(Function /*question*/, std::span<const Value> /*args*/) const override {
        return Value{};
    }
    std::string refusal(const Command& command) const override {
        return command.function == Function::tax && command.args[0] == Value{std::int64_t{50}} ? "not now" : "";
    }
    std::string apply(const Command& /*command*/) override {
        FAIL_CHECK("the room orders nothing itself");  // not FAIL: the line behind it would be unreachable
        return {};
    }
};

CollectedOrders collected(const std::string& body, Event event = Event::press) {
    const auto engine = make_lua_engine();
    return collect_orders(*engine, std::format("on('{}', function(event) {} end)", to_string(event), body), Facts{},
                          {.event = event, .turn = 7, .button = "go", .number = -3});
}
std::vector<Function> named(const CollectedOrders& out) {
    INFO(out.result.message);
    REQUIRE(out.result.fault == Fault::none);
    std::vector<Function> all;
    for (const Command& c : out.orders) {
        all.push_back(c.function);
    }
    return all;
}

}  // namespace

TEST_CASE("orders of a window: a press says which button it was", "[scripting][orders]") {
    const CollectedOrders out = collected(
        "assert(event.turn == 7 and event.button == 'go' and event.number == -3) assert(act.tax(30) == true)");
    CHECK(named(out) == std::vector{Function::tax});
    CHECK(out.listens);
    CHECK(named(collected("assert(event.button == nil and event.number == nil) act.tax(30)", Event::my_turn)).size() ==
          1);
    // A text without a function for the moment orders nothing.
    const auto engine = make_lua_engine();
    const CollectedOrders none =
        collect_orders(*engine, "on('page', function() end)", Facts{}, {.event = Event::press, .button = "go"});
    CHECK_FALSE(none.listens);
    CHECK(none.orders.empty());
}

TEST_CASE("orders of a window: none while it is filled, and no part while it orders", "[scripting][orders][security]") {
    const auto engine = make_lua_engine();
    for (const Event event : {Event::page, Event::panel}) {
        for (const FunctionInfo& row : functions()) {
            if (!row.is_for(Owner::window) || table_of(row) != "act") {
                continue;
            }
            std::string args;
            for (const Param& p : row.params) {
                args += args.empty() ? "" : ", ";
                args += p.kind == Kind::choice ? std::format("'{}'", p.choices[0]) : std::format("{}", p.min);
            }
            INFO(row.name);
            const FilledPage page =
                fill_page(*engine, std::format("on('{}', function() act.{}({}) end)", to_string(event), row.name, args),
                          Facts{}, {.event = event});
            CHECK(page.result.fault == Fault::error);
            CHECK_THAT(page.result.message, ContainsSubstring("orders are given only in the moments"));
            // And in its moment the same call is one order.
            CHECK(collected(std::format("act.{}({})", row.name, args)).orders.size() == 1);
        }
    }
    CHECK_THAT(collected("page.heading('a')").result.message, ContainsSubstring("there is no window"));
}

TEST_CASE("orders of a window: at most 64, and a refused one does not count", "[scripting][orders]") {
    CHECK(kOrderLimits.commands_per_turn == 64);
    const CollectedOrders out = collected(
        "local yes, no = 0, 0 for i = 1, 100 do act.tax(50) if act.tax(10) then yes = yes + 1 else no = no + 1 end end "
        "assert(yes == 64 and no == 36)");
    CHECK(named(out).size() == 64);
    CHECK(named(collected("local ok, why = act.tax(50) assert(ok == false and why == 'the game refuses it now')"))
              .empty());
}

TEST_CASE("orders of a window: what binds stands alone and never by itself", "[scripting][orders][security]") {
    std::vector<std::string> binding;
    for (const FunctionInfo& row : functions()) {
        if (row.binds) {
            CHECK(row.is_for(Owner::window));
            binding.emplace_back(row.name);
        }
    }
    CHECK(binding == std::vector<std::string>{"declare_war", "scrap", "sell", "dismiss"});
    for (const std::string& name : binding) {
        INFO(name);
        const std::string call = std::format("act.{}(1{})", name, name == "sell" ? ", 1" : "");
        CHECK(named(collected(std::format("assert({} == true)", call))).size() == 1);
        CHECK(named(collected(std::format("act.tax(10) assert({} == false)", call))) == std::vector{Function::tax});
        CHECK(named(collected(std::format("{} assert(act.tax(10) == false) assert({} == false)", call, call))).size() ==
              1);
        const CollectedOrders alone = collected(
            std::format("local ok, why = {} assert(ok == false) assert(why == 'an order that binds needs a press')",
                        call),
            Event::my_turn);
        CHECK(named(alone).empty());
    }
}

TEST_CASE("orders of a window: a fault leaves none of them", "[scripting][orders]") {
    const CollectedOrders out = collected("act.tax(10) act.tax(20) error('x')");
    CHECK(out.result.fault == Fault::error);
    CHECK(out.orders.empty());
    const CollectedOrders endless = collected("act.tax(10) while true do end", Event::my_turn);
    CHECK(endless.result.fault != Fault::none);
    CHECK(endless.orders.empty());
}

TEST_CASE("orders of a window: a page has at most 40 buttons", "[scripting][orders]") {
    const auto engine = make_lua_engine();
    const auto page = [&engine](int buttons) {
        return fill_page(
            *engine, std::format("on('page', function() for i = 1, {} do page.button('a', 'go', i) end end)", buttons),
            Facts{}, {.event = Event::page});
    };
    const FilledPage full = page(40);
    REQUIRE(full.page.size() == 40);
    CHECK(full.page[39].kind == PagePart::Kind::button);
    CHECK(full.page[39].button == "go");
    CHECK(full.page[39].number == 40);
    CHECK(page(41).result.fault == Fault::error);
}
