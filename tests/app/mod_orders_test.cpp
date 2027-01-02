// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Orders of a mod's script for the player (#2847) in a running game, without the player's data. What has to hold:
// nothing without his two switches, no order that is not in the list, one press back in one step, what binds only
// behind a question, by itself once in a turn whatever is saved and loaded, and his own orders first.
#include "../../src/app/src/mod_orders.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/mod_order_windows.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "../work_time.hpp"
#include "mod_script_game.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/last_save.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/outlook.hpp"

using namespace openmoo2;
using namespace mod_script_game;
using app::ModOrders;
using app::OrderSwitch;

namespace {

constexpr std::string_view kQuiet = "on('turn_end', function() end)";
constexpr std::size_t kTax = 0x31;

// `press` runs when its button is pressed (`n` = its number), `turn` at the start of a turn.
test::ModFiles orders_mod(const std::string& press, const std::string& turn = {}, const std::string& id = "test.orders",
                          const std::string& main = std::string{kQuiet}) {
    test::ModFiles files =
        test::mod_files(id, "", std::format(R"("orders": ["press"{}])", turn.empty() ? "" : R"(, "my_turn")"));
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = std::format(R"({{"title": "Title of {}", "a": "A {{1}}"}})", id);
        }
    }
    files.emplace_back("script/main.lua", main);
    files.emplace_back("script/window.lua",
                       "on('page', function() page.button('a', 'go', 7) page.number(game.tax()) end)\n"
                       "on('press', function(e) local n = e.number " +
                           press + " end)\n" + (turn.empty() ? "" : "on('my_turn', function(e) " + turn + " end)"));
    return files;
}

struct Orders : Game {
    Orders(const std::string& name, const std::string& press, const std::string& turn = {}, bool recorded = false)
        : Game(name) {
        session.comforts = ComfortFeatures{};
        session.comforts.replays = recorded;
        add(orders_mod(press, turn), "test.orders");
        (void)begin();
        REQUIRE(session.mod_scripts);
        REQUIRE(session.mod_scripts->at(0).runs());
        session.undo.observe(session);  // as the program does at every tick
    }
    [[nodiscard]] const mods::Mod& mod(std::size_t i = 0) const { return *session.mod_scripts->at(i).mod; }
    void allow(OrderSwitch which = OrderSwitch::press, std::size_t i = 0) {
        app::switch_orders(session, mod(i), which, true);
    }
    ModOrders press(std::int64_t number = 7, std::size_t i = 0) {
        return app::press_mod_button(session, i, {.button = "go", .number = number});
    }
    [[nodiscard]] int tax() const { return session.save->players[0].raw[kTax]; }
    [[nodiscard]] mods::WindowFacts facts(app::WindowKeys& keys) const {
        auto out = app::window_facts(session, {}, &keys);
        INFO((out ? std::string{} : out.error()));
        REQUIRE(out.has_value());
        REQUIRE(out->orders.has_value());
        out->orders->need_all();
        return std::move(*out);
    }
    [[nodiscard]] std::vector<std::int16_t> queue(std::size_t colony = 0) const {
        app::WindowKeys keys;
        (void)facts(keys);
        return keys.lists.at(colony);
    }
    // All that an order can change, and what the undo has to put back.
    [[nodiscard]] auto all() const { return std::tuple{bytes(), session.journal, session.build_waits, session.scouts}; }
    // He has closed all windows of the turn, so the map is his.
    void read_all() {
        session.pending_reports.clear();
        session.pending_news.clear();
        session.pending_invaders.reset();
        session.pending_summary = false;
    }
    // The start of the turn, as the map asks for it: every note that it brings.
    std::vector<ModOrders> starts() {
        std::vector<ModOrders> out;
        read_all();
        for (int n = 0; n < 20; ++n) {
            auto one = app::next_orders_of_turn(session);
            if (!one) {
                return out;
            }
            if (one->given > 0 || !one->lines.empty() || !one->instead.empty()) {
                out.push_back(std::move(*one));
            }
        }
        FAIL_CHECK("the start of the turn never ends");
        return out;
    }
};

std::string last_log(const Orders& g) {
    return g.session.log.empty() ? std::string{} : g.session.log.events().back().text;
}
std::string lines_of(const ModOrders& o) {
    std::string out = o.instead;
    for (const ModOrders::Line& line : o.lines) {
        out += std::format("[{}{}]", line.given ? "" : "no: ", line.text);
    }
    return out;
}

}  // namespace

// ---- what he allows ----

TEST_CASE("mod orders: nothing is ordered without his switches", "[app][mods][script][orders][security]") {
    Orders g("mod-orders-off", "act.tax(30)", "act.tax(20)");
    const auto before = g.all();
    const auto save = g.session.save;
    CHECK_FALSE(app::may_order(g.session, g.mod(), OrderSwitch::press));
    CHECK_FALSE(app::may_order(g.session, g.mod(), OrderSwitch::my_turn));
    CHECK_FALSE(app::mod_acts_by_itself(g.session));
    CHECK(g.press().given == 0);
    CHECK(g.starts().empty());
    CHECK(g.session.save == save);
    CHECK(g.all() == before);
    SECTION("each switch is for its own moment") {
        g.allow(OrderSwitch::my_turn);
        CHECK(app::mod_acts_by_itself(g.session));
        CHECK(g.press().given == 0);
        CHECK(g.tax() != 30);
        app::switch_orders(g.session, g.mod(), OrderSwitch::my_turn, false);
        g.allow(OrderSwitch::press);
        g.turn();
        CHECK(g.starts().empty());
        CHECK_FALSE(app::mod_acts_by_itself(g.session));
        CHECK(g.press().given == 1);
        CHECK(g.tax() == 30);
    }
    SECTION("a new version of the mod begins with both off") {
        g.allow(OrderSwitch::press);
        g.allow(OrderSwitch::my_turn);
        const mods::ReadMod other = test::read_mod(orders_mod("act.tax(40)", "act.tax(20)"));
        REQUIRE(other.mod);
        REQUIRE(other.mod->head.id == g.mod().head.id);
        CHECK_FALSE(app::may_order(g.session, *other.mod, OrderSwitch::press));
        CHECK_FALSE(app::may_order(g.session, *other.mod, OrderSwitch::my_turn));
    }
    SECTION("a mod that does not ask for it in its file cannot get it") {
        const mods::ReadMod other = test::read_mod(orders_mod("act.tax(40)"));
        REQUIRE(other.mod);
        app::switch_orders(g.session, *other.mod, OrderSwitch::my_turn, true);
        CHECK_FALSE(app::may_order(g.session, *other.mod, OrderSwitch::my_turn));
        CHECK(g.session.options.mod_orders.empty());
    }
    SECTION("the switches are no part of a save") {
        g.allow(OrderSwitch::press);
        REQUIRE(app::save_to_slot(g.session, 2, "s").empty());
        g.session.options.mod_orders.clear();
        REQUIRE(
            app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE2"))
                .has_value());
        CHECK(g.session.options.mod_orders.empty());
        CHECK(g.press().given == 0);
    }
}

TEST_CASE("mod orders: none in Classic, in a campaign, in a turn, behind a question, in a run of turns",
          "[app][mods][script][orders][security][classic]") {
    Orders g("mod-orders-closed", "act.tax(30)", "act.tax(20)");
    g.allow(OrderSwitch::press);
    g.allow(OrderSwitch::my_turn);
    const auto closed = [&g] {
        const auto save = g.session.save;
        const auto lines = mods::script_lines(*g.session.mod_scripts);
        const bool none = !app::mod_orders_open(g.session) && g.press().given == 0 &&
                          !app::next_orders_of_turn(g.session) && g.session.save == save;
        return none && mods::script_lines(*g.session.mod_scripts) == lines;  // the turn is not settled either
    };
    REQUIRE(app::mod_orders_open(g.session));
    SECTION("Classic") {
        g.session.program_mode = save::SidecarMode::classic;
        CHECK(closed());
        CHECK_FALSE(app::mod_acts_by_itself(g.session));
    }
    SECTION("a campaign") {
        g.session.campaign = std::make_shared<app::CampaignGame>();
        CHECK(closed());
    }
    SECTION("a turn in the middle") {
        g.session.turn = std::make_shared<app::TurnRecord>();
        CHECK(closed());
    }
    SECTION("the question about its script is not answered") {
        g.session.scripts_allowed.clear();
        CHECK(closed());
    }
    SECTION("turns that run by themselves") {
        g.session.run.active = true;
        CHECK(closed());
    }
    SECTION("a report of the turn waits") {
        g.session.pending_reports.emplace_back("one");
        CHECK(closed());
    }
    SECTION("the game was left") {
        g.session.in_game = false;
        CHECK(closed());
    }
}

// ---- one press ----

TEST_CASE("mod orders: an order goes the way of a click and leaves its traces", "[app][mods][script][orders]") {
    Orders g("mod-orders-press", "act.tax(30)");
    g.allow();
    Orders hand("mod-orders-hand", "act.tax(30)");
    REQUIRE(g.bytes() == hand.bytes());
    REQUIRE(app::issue_command(hand.session, {.player = 0, .order = sim::SetTaxRate{30}}).ok());
    const ModOrders out = g.press();
    INFO(lines_of(out));
    CHECK(out.given == 1);
    CHECK(out.can_go_back);
    CHECK(g.bytes() == hand.bytes());  // the very game that his own click makes
    // The journal has the order as ever, and behind it a line that says whose it was.
    REQUIRE(g.session.journal.size() == hand.session.journal.size() + 1);
    CHECK(std::equal(hand.session.journal.begin(), hand.session.journal.end(), g.session.journal.begin()));
    CHECK(g.session.journal.back() == "35000 mod-orders test.orders 1 press");
    CHECK(last_log(g) == "Mod \"Title of test.orders\": tax rate 30% instead of 0%");
    // The same again changes nothing: not given, not counted, no line.
    const auto before = g.all();
    const std::size_t log = g.session.log.size();
    const ModOrders again = g.press();
    CHECK(again.given == 0);
    CHECK(again.lines.empty());
    CHECK(g.all() == before);
    CHECK(g.session.log.size() == log);
}

TEST_CASE("mod orders: one step takes all orders of a press back, byte for byte", "[app][mods][script][orders][undo]") {
    const bool comfort = GENERATE(true, false);
    const bool by_key = comfort && GENERATE(true, false);
    CAPTURE(comfort, by_key);
    Orders g("mod-orders-back",
             "act.tax(30) act.build(1, 203) act.build(1, 207) act.people(1, 'farmers', 'workers', 1) "
             "act.research(2) act.send(1, game.fleet(1, 'star'))");
    g.allow();
    g.session.comforts.undo_orders = comfort;
    // An order of his own before it stays.
    REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::SetTaxRate{10}}).ok());
    g.session.undo.observe(g.session);
    const auto before = g.all();
    const std::size_t steps = g.session.undo.size();
    const ModOrders out = g.press();
    INFO(lines_of(out));
    CHECK(out.given == 5);
    CHECK(g.all() != before);
    CHECK(g.session.undo.size() == steps + (comfort ? 1U : 0U));
    CHECK(g.session.undo.end() == app::UndoEnd::nothing);  // none of them has drawn a number
    if (by_key) {
        CHECK(g.session.undo.take_back(g.session) == app::UndoWhat::script);
    } else {
        CHECK(app::take_mod_orders_back(g.session, out));
        CHECK(last_log(g) == "The orders of a mod were taken back.");
        CHECK_FALSE(app::take_mod_orders_back(g.session, out));  // once
    }
    CHECK(g.all() == before);
    CHECK(g.tax() == 10);
    CHECK(g.session.undo.size() == steps);
}

TEST_CASE("mod orders: taking back does nothing when something has happened since",
          "[app][mods][script][orders][undo]") {
    Orders g("mod-orders-late", "act.tax(30)");
    g.allow();
    const ModOrders out = g.press();
    REQUIRE(out.can_go_back);
    REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::SetTaxRate{50}}).ok());
    const auto now = g.all();
    CHECK_FALSE(app::take_mod_orders_back(g.session, out));
    CHECK(g.all() == now);
}

TEST_CASE("mod orders: orders that cancel each other take no order of his own along",
          "[app][mods][script][orders][undo]") {
    Orders g("mod-orders-nothing", "act.tax(30) act.tax(10)");
    g.allow();
    REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::SetTaxRate{10}}).ok());
    g.session.undo.observe(g.session);
    const auto before = g.all();
    const ModOrders out = g.press();
    REQUIRE(out.given == 2);
    CHECK(app::take_mod_orders_back(g.session, out));
    CHECK(g.all() == before);
    CHECK(g.tax() == 10);
    CHECK(g.session.undo.take_back(g.session) == app::UndoWhat::tax);
    CHECK(g.tax() == 0);
}

// ---- the list ----

TEST_CASE("mod orders: each place keeps its thing, whatever the orders before it do", "[app][mods][script][orders]") {
    Orders g("mod-orders-places",
             "if n == 1 then act.build(1, 203) act.build(1, 207) act.build(1, 207) "
             "elseif n == 2 then act.unbuild(1, 1) act.unbuild(1, 2) "
             "else act.unbuild(1, 1) act.unbuild(1, 1) end");
    g.allow();
    const std::vector<std::int16_t> first = g.queue();
    (void)g.press(1);
    const std::vector<std::int16_t> full = g.queue();
    REQUIRE(full.size() == first.size() + 3);
    SECTION("two places are the two things that stood there") {
        const ModOrders out = g.press(2);
        INFO(lines_of(out));
        CHECK(out.given == 2);
        CHECK(g.queue() == std::vector<std::int16_t>(full.begin() + 2, full.end()));
    }
    SECTION("the same place twice is one thing, and the one behind it stays") {
        const ModOrders out = g.press(3);
        INFO(lines_of(out));
        CHECK(out.given == (full[0] == full[1] ? 2 : 1));
        CHECK(g.queue().size() == full.size() - out.given);
    }
}

TEST_CASE("mod orders: an order can make the next one possible, and a list is never longer than seven",
          "[app][mods][script][orders]") {
    Orders g("mod-orders-full", "for i = 1, 64 do act.build(1, 207) end");
    g.allow();
    const ModOrders out = g.press();
    INFO(lines_of(out));
    CHECK(g.queue().size() == 7);
    CHECK(out.given <= 7);
    CHECK(out.given >= 1);
    CHECK(out.lines.size() == 64);  // the others are told, in grey
    CHECK(app::take_mod_orders_back(g.session, out));
}

// Everything that the lists offer is given once. No order of the list may draw from the game's luck: that would end the
// chain of the undo, and give another game than the one without the order.
TEST_CASE("mod orders: every free order that the game offers can go back, and none draws",
          "[app][mods][script][orders][undo][security]") {
    Orders g("mod-orders-every",
             "if n < 1000 then act.build(1, n) elseif n < 2000 then act.research(n - 1000) "
             "elseif n < 3000 then act.send(1, n - 2000) elseif n < 4000 then act.tax(n - 3000) "
             "elseif n == 4001 then act.people(1, 'farmers', 'scientists', 2) else act.buy(1) end");
    g.allow();
    app::WindowKeys keys;
    const mods::WindowFacts facts = g.facts(keys);
    std::vector<std::int64_t> all;
    for (const std::int64_t item : facts.orders->colonies.at(0).can_build) {
        all.push_back(item);
    }
    for (std::size_t c = 1; c <= facts.orders->choices.size(); ++c) {
        all.push_back(1000 + static_cast<std::int64_t>(c));
    }
    for (std::size_t s = 1; s <= facts.orders->stars.size(); ++s) {
        all.push_back(2000 + static_cast<std::int64_t>(s));
    }
    for (int percent = 10; percent <= 50; percent += 10) {
        all.push_back(3000 + percent);
    }
    all.push_back(4001);
    REQUIRE(facts.orders->colonies.at(0).can_build.size() > 5);
    REQUIRE(facts.orders->choices.size() > 3);
    REQUIRE(facts.orders->fleets.size() == 1);
    std::size_t given = 0;
    for (const std::int64_t number : all) {
        CAPTURE(number);
        const auto before = g.all();
        const auto luck = save::to_turn_state(*g.session.save, "s")->rng.seed();
        const ModOrders out = g.press(number);
        INFO(lines_of(out));
        CHECK(save::to_turn_state(*g.session.save, "s")->rng.seed() == luck);
        CHECK(g.session.undo.end() == app::UndoEnd::nothing);
        if (out.given > 0) {
            ++given;
            CHECK(app::take_mod_orders_back(g.session, out));
        }
        CHECK(g.all() == before);
    }
    CHECK(given > facts.orders->colonies.at(0).can_build.size());
}

TEST_CASE("mod orders: a mistake in the script gives no order at all", "[app][mods][script][orders]") {
    Orders g("mod-orders-fault", "act.tax(30) act.build(1, 203) error('stop')");
    g.allow();
    const auto before = g.all();
    const ModOrders out = g.press();
    CHECK(out.given == 0);
    CHECK_FALSE(out.instead.empty());
    CHECK(g.all() == before);
    CHECK(app::window_failed(g.session, g.session.mod_scripts->at(0)));
    CHECK(g.press().instead.empty());  // its windows are off now
}

TEST_CASE("mod orders: a fleet goes only where it is safe as far as he knows", "[app][mods][script][orders]") {
    Orders g("mod-orders-stars", "act.send(1, n)");
    g.allow();
    app::WindowKeys keys;
    const mods::WindowFacts facts = g.facts(keys);
    const auto& o = *facts.orders;
    REQUIRE(o.fleets.size() == 1);
    for (std::size_t s = 0; s < o.stars.size(); ++s) {
        CAPTURE(s);
        const ModOrders out = g.press(static_cast<std::int64_t>(s) + 1);
        if (!o.stars[s].open) {
            CHECK(out.given == 0);
            CHECK(out.lines.empty());  // it was not even named
        }
        if (out.given > 0) {
            CHECK(app::take_mod_orders_back(g.session, out));
        }
    }
    // A star that he has never been to is closed, also when he knows its name.
    save::SaveFile other = *g.session.save;
    const std::size_t home = keys.stars.at(static_cast<std::size_t>(o.fleets[0].star) - 1);
    other.stars[home].raw[0x33] &= 0xFEU;
    g.session.save = std::make_shared<const save::SaveFile>(std::move(other));
    app::WindowKeys later;
    const mods::WindowFacts now = g.facts(later);
    for (std::size_t s = 0; s < now.orders->stars.size(); ++s) {
        if (later.stars[s] == home) {
            CHECK_FALSE(now.orders->stars[s].open);
        }
    }
}

// ---- what binds ----

TEST_CASE("mod orders: what binds needs a press of its own and his yes", "[app][mods][script][orders][security]") {
    Orders g("mod-orders-binds",
             "if n == 1 then act.scrap(1) elseif n == 2 then act.tax(30) act.scrap(1) "
             "elseif n == 3 then act.scrap(1) act.tax(30) else act.dismiss(1) end",
             "act.scrap(1) act.tax(20)");
    g.allow(OrderSwitch::press);
    g.allow(OrderSwitch::my_turn);
    const auto before = g.all();
    SECTION("alone: it only waits for the answer") {
        const ModOrders asked = g.press(1);
        REQUIRE(asked.waits.has_value());
        CHECK(asked.waits->kind == mods::WindowOrder::Kind::scrap);
        CHECK(asked.given == 0);
        CHECK(g.all() == before);
        CHECK(asked.question.find("Title of test.orders") != std::string::npos);
        const ModOrders out = app::give_agreed_order(g.session, asked);
        CHECK(out.given == 1);
        CHECK(g.session.journal.back() == "35000 mod-orders test.orders 1 agreed");
        CHECK(app::give_agreed_order(g.session, asked).given == 0);  // one yes, one order
    }
    SECTION("the game is another one when he answers") {
        const ModOrders asked = g.press(1);
        REQUIRE(asked.waits.has_value());
        REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::SetTaxRate{50}}).ok());
        const auto now = g.all();
        CHECK(app::give_agreed_order(g.session, asked).given == 0);
        CHECK(g.all() == now);
    }
    SECTION("he switches the mod off while the question is open") {
        const ModOrders asked = g.press(1);
        app::switch_orders(g.session, g.mod(), OrderSwitch::press, false);
        CHECK(app::give_agreed_order(g.session, asked).given == 0);
        CHECK(g.all() == before);
    }
    SECTION("never beside another order") {
        const ModOrders first = g.press(2);
        CHECK_FALSE(first.waits.has_value());
        CHECK(first.given == 1);  // the tax
        REQUIRE(app::take_mod_orders_back(g.session, first));
        const ModOrders second = g.press(3);
        CHECK(second.waits.has_value());  // the scrapping alone; the tax was refused
        CHECK(g.all() == before);
    }
    SECTION("never by itself") {
        const auto ships = g.session.save->ships;
        const auto notes = g.starts();
        REQUIRE(notes.size() == 1);
        CHECK(notes[0].given == 1);
        CHECK(g.tax() == 20);
        CHECK(g.session.save->ships == ships);
    }
}

TEST_CASE("mod orders: what the game does not sell is refused before the question (#3038)",
          "[app][mods][script][orders]") {
    constexpr std::size_t kBarracks = 2;
    Orders g("mod-orders-sell", "if act.sell(1, n) then return end act.tax(30)");
    g.allow();
    app::WindowKeys keys;
    (void)g.facts(keys);
    const std::uint16_t colony = keys.colonies.at(0);
    auto save = std::make_shared<save::SaveFile>(*g.session.save);
    save->colonies.at(colony).raw[save::kColonyBuildingOffset + sim::kCapitalBuilding] = 1;
    save->colonies.at(colony).raw[save::kColonyBuildingOffset + kBarracks] = 1;
    g.session.save = save;
    g.session.undo.observe(g.session);
    // The capital building: no question, and the script hears it.
    const ModOrders never = g.press(sim::kCapitalBuilding);
    CHECK_FALSE(never.waits.has_value());
    CHECK(g.tax() == 30);
    // Another one is asked about, sold at a yes, and then it is the only one of this turn.
    const ModOrders asked = g.press(kBarracks);
    REQUIRE(asked.waits.has_value());
    CHECK(app::give_agreed_order(g.session, asked).given == 1);
    save = std::make_shared<save::SaveFile>(*g.session.save);
    save->colonies.at(colony).raw[save::kColonyBuildingOffset + kBarracks] = 1;
    g.session.save = save;
    CHECK_FALSE(g.press(kBarracks).waits.has_value());
}

// ---- by itself ----

TEST_CASE("mod orders: by itself once in a turn, whatever is saved, loaded, taken back or switched",
          "[app][mods][script][orders][saves]") {
    Orders g("mod-orders-turn", "act.tax(30)", "act.tax(10 * (e.turn % 5) + 10) act.build(1, 207)");
    g.allow(OrderSwitch::my_turn);
    const auto save = [&g](int slot) { REQUIRE(app::save_to_slot(g.session, slot, "s").empty()); };
    const auto load = [&g](int slot) {
        REQUIRE(app::load_into_session(g.options, g.session,
                                       app::game_save_path(g.session, g.session.save_dir, std::format("SAVE{}", slot)))
                    .has_value());
    };
    g.turn();
    save(2);  // the turn is there, and the mod has not acted yet: the save that the program makes by itself
    load(2);  // a saved game differs from the played one in its head: from here on all are loaded ones
    const auto first = g.starts();
    REQUIRE(first.size() == 1);
    CHECK(first[0].given == 2);
    CHECK(g.session.journal.back().ends_with("mod-orders test.orders 2 my_turn"));
    const save::Bytes acted = g.bytes();
    CHECK(g.starts().empty());  // once
    save(3);
    SECTION("a save from before the orders gives them once, the same ones") {
        for (int n = 0; n < 3; ++n) {
            load(2);
            const auto again = g.starts();
            REQUIRE(again.size() == 1);
            CHECK(lines_of(again[0]) == lines_of(first[0]));
            CHECK((g.bytes() == acted));
            CHECK(g.starts().empty());
        }
    }
    SECTION("a save from after them gives none") {
        load(3);
        const save::Bytes loaded = g.bytes();
        CHECK(g.starts().empty());
        CHECK((g.bytes() == loaded));
        g.turn();
        CHECK(g.starts().size() == 1);  // the next turn is another one
    }
    SECTION("nor does taking back") {
        REQUIRE(app::take_mod_orders_back(g.session, first[0]));
        CHECK(g.starts().empty());
        save(4);
        load(4);
        CHECK(g.starts().empty());
        CHECK((g.bytes() != acted));
    }
    SECTION("a turn in which it was off is settled, too") {
        app::switch_orders(g.session, g.mod(), OrderSwitch::my_turn, false);
        g.turn();
        CHECK(g.starts().empty());
        g.allow(OrderSwitch::my_turn);
        CHECK(g.starts().empty());  // in the middle of the turn
        save(4);
        load(4);
        CHECK(g.starts().empty());
        g.turn();
        CHECK(g.starts().size() == 1);
    }
}

TEST_CASE("mod orders: what he has ordered himself in the turn before, it leaves alone by itself",
          "[app][mods][script][orders]") {
    Orders g("mod-orders-own", "act.tax(50)", "act.tax(20) act.build(1, 207)");
    g.allow(OrderSwitch::my_turn);
    g.allow(OrderSwitch::press);
    (void)g.starts();
    REQUIRE(g.tax() == 20);
    SECTION("his hand") {
        REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::SetTaxRate{40}}).ok());
    }
    SECTION("his press of a button") {
        REQUIRE(g.press().given == 1);
    }
    const int his = g.tax();
    REQUIRE(his != 20);
    g.turn();
    REQUIRE(app::save_to_slot(g.session, 2, "s").empty());
    REQUIRE(app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE2"))
                .has_value());
    const auto notes = g.starts();
    REQUIRE(notes.size() == 1);
    INFO(lines_of(notes[0]));
    CHECK(g.tax() == his);
    CHECK(notes[0].lines.at(0).text.ends_with("(not given: you ordered that yourself)"));
    // Loading gives the same: what he did stands in the save, not in the memory of the program.
    const save::Bytes acted = g.bytes();
    REQUIRE(app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE2"))
                .has_value());
    (void)g.starts();
    const save::Bytes again = g.bytes();
    INFO("first other byte: " << (std::ranges::mismatch(again, acted).in1 - again.begin()));
    CHECK((again == acted));
    // One turn long: its own orders are not his.
    g.turn();
    (void)g.starts();
    CHECK(g.tax() == 20);
}

TEST_CASE("mod orders: by itself it buys nothing that makes debts", "[app][mods][script][orders]") {
    Orders g("mod-orders-debt", "act.build(1, 207) act.buy(1)", "act.build(1, 207) act.buy(1)");
    g.allow(OrderSwitch::my_turn);
    g.allow(OrderSwitch::press);
    const auto with = [&g](std::int32_t money, std::int16_t income) {
        save::SaveFile other = *g.session.save;
        other.players[0].treasury_bc = static_cast<std::uint32_t>(money);
        for (std::size_t i = 0; i < 4; ++i) {
            other.players[0].raw[0x32 + i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(money) >> (8 * i));
        }
        other.players[0].raw[0xB2] = static_cast<std::uint8_t>(income & 0xFF);
        other.players[0].raw[0xB3] = static_cast<std::uint8_t>((income >> 8) & 0xFF);
        g.session.save = std::make_shared<const save::SaveFile>(std::move(other));
    };
    const auto original = g.session.save;
    with(10'000, 5);
    const ModOrders rich = g.press();
    INFO(lines_of(rich));
    REQUIRE(rich.given == 2);
    REQUIRE(rich.spent > 0);
    const std::int64_t price = rich.spent;
    CHECK(rich.left == 10'000 - price);
    REQUIRE(app::take_mod_orders_back(g.session, rich));
    SECTION("enough for it, and the next turn earns something") {
        with(static_cast<std::int32_t>(price), 5);
        const auto notes = g.starts();
        REQUIRE(notes.size() == 1);
        CHECK(notes[0].spent == price);
        CHECK(notes[0].left == 0);
    }
    SECTION("one BC short") {
        with(static_cast<std::int32_t>(price) - 1, 5);
        const auto notes = g.starts();
        REQUIRE(notes.size() == 1);
        CHECK(notes[0].spent == 0);
    }
    // His own list of some turns ago: when all of it stands, each turn costs more than it brings. To have it sooner
    // would only bring that day nearer.
    SECTION("more than enough, but what he has ordered will cost more than he earns") {
        with(10'000, 5);
        app::WindowKeys keys;
        (void)g.facts(keys);
        save::SaveFile other = *g.session.save;
        save::Colony& c = other.colonies.at(keys.colonies.at(0));
        for (std::size_t i = 0; i < 7; ++i) {
            constexpr std::size_t kQueue = 0x115;
            c.queue[i] = sim::kQueueFreighters;
            c.raw[kQueue + 2 * i] = static_cast<std::uint8_t>(sim::kQueueFreighters & 0xFF);
            c.raw[kQueue + 2 * i + 1] = 0xFF;
        }
        g.session.save = std::make_shared<const save::SaveFile>(std::move(other));
        REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::SetTaxRate{0}}).ok());  // all worked out anew
        const auto notes = g.starts();
        REQUIRE(notes.size() == 1);
        INFO(lines_of(notes[0]));
        CHECK(notes[0].spent == 0);
        CHECK(notes[0].lines.back().text.ends_with("into debt)"));
        CHECK(g.press().spent > 0);  // behind the button he may
    }
}

TEST_CASE("mod orders: by itself the last armed ship stays at a colony", "[app][mods][script][orders]") {
    // The first star that it can reach; the others are refused.
    const std::string go = "for i = 1, game.stars() do if i ~= game.fleet(1, 'star') then act.send(1, i) end end";
    Orders g("mod-orders-guard", go, go);
    g.allow(OrderSwitch::my_turn);
    g.allow(OrderSwitch::press);
    app::WindowKeys keys;
    REQUIRE(g.facts(keys).orders->fleets.size() == 1);
    const std::vector<std::uint16_t> ships = keys.fleets.at(0);
    REQUIRE(ships.size() >= 2);
    const std::size_t home = g.session.save->ships[ships[0]].star_or_trip;
    // Every star is known and empty, so that there is somewhere to go; the first `armed` ships get a weapon.
    const auto prepare = [&](std::size_t armed) {
        save::SaveFile other = *g.session.save;
        for (std::size_t s = 0; s < other.stars.size(); ++s) {
            other.stars[s].raw[0x33] |= 1U;
        }
        for (std::size_t i = 0; i < ships.size(); ++i) {
            save::Ship& ship = other.ships[ships[i]];
            ship.raw[0x11] = 0;
            ship.raw[0x1C] = ship.raw[0x1E] = ship.raw[0x1F] = i < armed ? 1 : 0;
        }
        g.session.save = std::make_shared<const save::SaveFile>(std::move(other));
    };
    const auto at_home = [&] {
        return std::ranges::count_if(ships, [&](std::uint16_t s) {
            return g.session.save->ships[s].mode == 0 && g.session.save->ships[s].star_or_trip == home;
        });
    };
    SECTION("one armed ship among others") {
        prepare(1);
        CHECK(app::armed_ship(g.session.save->ships[ships[0]]));
        CHECK_FALSE(app::armed_ship(g.session.save->ships[ships[1]]));
        const auto notes = g.starts();
        REQUIRE(notes.size() == 1);
        INFO(lines_of(notes[0]));
        CHECK(at_home() == 1);
        CHECK(g.session.save->ships[ships[0]].mode == 0);
    }
    SECTION("all armed: one stays, and the note says so") {
        prepare(ships.size());
        const auto notes = g.starts();
        REQUIRE(notes.size() == 1);
        INFO(lines_of(notes[0]));
        CHECK(at_home() == 1);
        CHECK(std::ranges::any_of(notes[0].lines, [](const ModOrders::Line& l) {
            return l.given && l.text.find("1 stays as a guard") != std::string::npos;
        }));
    }
    SECTION("behind a button he decides himself") {
        prepare(ships.size());
        g.read_all();
        CHECK(g.press().given == 1);
        CHECK(at_home() == 0);
    }
}

// The rules do not count the reports of a turn as read while a colony builds nothing. That is what many mods are for.
TEST_CASE("mod orders: a colony without work keeps no mod from acting", "[app][mods][script][orders]") {
    Orders g("mod-orders-idle", "act.build(1, 203)", "if not game.item(1, 1) then act.build(1, 203) end");
    g.allow(OrderSwitch::my_turn);
    g.allow(OrderSwitch::press);
    g.turn();
    REQUIRE(g.queue().empty());
    SECTION("by itself") {
        CHECK(g.starts().size() == 1);
        CHECK(g.queue() == std::vector<std::int16_t>{sim::kQueueHousing});
    }
    SECTION("behind a button") {
        g.read_all();
        CHECK(g.press().given == 1);
    }
}

// What stands and who lives in the empire of the player, for the long game below.
struct Empire {
    std::int64_t money = 0, buildings = 0, people = 0, ships = 0, leaders = 0;
    explicit Empire(const save::SaveFile& g) {
        for (std::size_t i = 4; i > 0; --i) {
            money = money * 256 + g.players[0].raw[0x32 + i - 1];
        }
        money = static_cast<std::int32_t>(static_cast<std::uint32_t>(money));
        for (const save::Colony& c : g.colonies) {
            if (c.used() && c.raw[0] == 0) {
                people += c.raw[0x0A];
                buildings += std::count_if(c.raw.begin() + 0x137, c.raw.begin() + 0x137 + 48,
                                           [](std::uint8_t b) { return b != 0; });
            }
        }
        ships = std::ranges::count_if(g.ships, [](const save::Ship& s) { return s.used() && s.owner == 0; });
    }
};

// The heart of "never": a mod that does all it can to ruin him, for thirty turns. When the money runs out the rules
// sell his buildings, scrap his ships and dismiss his leaders, and when food is missing people die. None of that comes.
TEST_CASE("mod orders: thirty turns with a greedy mod cost him nothing", "[app][mods][script][orders][security]") {
    Orders g("mod-orders-greedy", "act.tax(0)",
             "act.tax(0) for c = 1, game.own('colonies') do act.people(c, 'farmers', 'scientists', 42) "
             "act.people(c, 'workers', 'scientists', 42) for n = 1, 48 do if game.can_build(c, n) then act.build(c, n) "
             "end end act.build(c, 207) act.build(c, 215) act.buy(c) act.build(c, 250) act.build(c, 251) end");
    g.allow(OrderSwitch::my_turn);
    save::SaveFile rich = *g.session.save;  // enough to buy for some turns, so that the upkeep comes early
    rich.players[0].raw[0x32] = 0xE8;
    rich.players[0].raw[0x33] = 3;
    rich.players[0].treasury_bc = 1000;
    g.session.save = std::make_shared<const save::SaveFile>(std::move(rich));
    Empire before(*g.session.save);
    std::size_t given = 0, debts = 0, famine = 0;
    for (int turn = 1; turn <= 30; ++turn) {
        for (const ModOrders& note : g.starts()) {
            given += note.given;
            for (const ModOrders::Line& line : note.lines) {
                debts += line.text.find("into debt") != std::string::npos ? 1U : 0U;
                famine += line.text.find("would starve") != std::string::npos ? 1U : 0U;
            }
        }
        g.turn();
        const Empire now(*g.session.save);
        CAPTURE(turn, now.money, now.buildings, now.people, now.ships, before.buildings, before.people, before.ships);
        CHECK(now.money >= 0);
        CHECK(now.buildings >= before.buildings);
        CHECK(now.people >= before.people);
        CHECK(now.ships >= before.ships);
        before = now;
    }
    CAPTURE(given, debts, famine);
    CHECK(given > 5);  // it did work for him
    CHECK(debts > 0);  // and was held back
    CHECK(famine > 0);
}

TEST_CASE("mod orders: by itself a mod is stopped for this turn after eight orders into famine",
          "[app][mods][script][orders][security]") {
    const int bad = GENERATE(7, 8);
    Orders g("mod-orders-stopped", "act.tax(30)",
             std::format("for i = 1, {} do act.people(1, 'farmers', 'scientists', 42) end act.tax(20)", bad));
    g.allow(OrderSwitch::my_turn);
    const int tax_before = g.tax();
    const auto notes = g.starts();
    REQUIRE(notes.size() == 1);
    INFO(lines_of(notes[0]));
    REQUIRE(notes[0].lines.size() == static_cast<std::size_t>(bad) + 1);
    CHECK(notes[0].lines.back().given == (bad == 7));
    CHECK(notes[0].lines.back().text.ends_with("(not tried)") == (bad == 8));
    CHECK(app::note_of(g.session, notes[0]).words.starts_with("Too many orders would have brought") == (bad == 8));
    CHECK((g.tax() == tax_before) == (bad == 8));
    // Only for this turn.
    g.turn();
    CHECK(g.starts().size() == 1);
}

// A freighter costs nothing while it stands in the list, and one that lies idle costs nothing either: the bill comes
// when it carries food.
TEST_CASE("mod orders: by itself no freighters that nobody can pay", "[app][mods][script][orders][security]") {
    Orders g("mod-orders-freighters", "act.tax(0)", "act.tax(0) for i = 1, 7 do act.build(1, 215) end");
    g.allow(OrderSwitch::my_turn);
    const auto notes = g.starts();
    REQUIRE(notes.size() == 1);
    INFO(lines_of(notes[0]));
    CHECK(notes[0].lines.size() > notes[0].given);
    CHECK(notes[0].lines.back().text.ends_with("into debt)"));
    CHECK(std::ranges::count(g.queue(), sim::kQueueFreighters) < 7);
}

TEST_CASE("mod orders: his newest yes is never forgotten, and as many as the settings hold are kept",
          "[app][mods][script][orders][security]") {
    Orders g("mod-orders-many", "act.tax(30)", "act.tax(20)");
    for (int n = 0; n < 300; ++n) {
        g.session.options.mod_orders += std::format("{}{:064x}:press", n == 0 ? "" : " ", n);
    }
    g.allow();
    const std::string& kept = g.session.options.mod_orders;
    CHECK(app::may_order(g.session, g.mod(), OrderSwitch::press));
    CHECK(kept.size() <= kMostModOrders);
    CHECK(kept.size() > kMostModOrders - 80);
    CHECK(std::ranges::count(kept, ' ') > 130);
    CHECK(kept.find(std::format("{:064x}:press", 299)) != std::string::npos);  // the oldest ones go
    CHECK(kept.find(std::format("{:064x}:press", 0)) == std::string::npos);
    g.allow(OrderSwitch::my_turn);
    CHECK(app::may_order(g.session, g.mod(), OrderSwitch::press));
    CHECK(app::may_order(g.session, g.mod(), OrderSwitch::my_turn));
    CHECK(kept.size() <= kMostModOrders);
}

// The sign itself is that of a long turn (early_press_test.cpp); here: it is asked for, and the orders are the same.
TEST_CASE("mod orders: a mod that works longer by itself gets the sign of a long turn", "[app][mods][script][orders]") {
    Orders quick("mod-orders-quick", "act.tax(30)", "act.tax(20)");
    Orders slow("mod-orders-slow", "act.tax(30)", "act.tax(20)");
    for (Orders* g : {&quick, &slow}) {
        int signs = 0;
        bool over = false;
        g->allow(OrderSwitch::my_turn);
        g->read_all();
        g->session.test_turn_time = std::chrono::milliseconds{g == &slow ? 900 : 0};
        g->session.while_turn_runs = [&](const std::function<app::TurnStands()>& until_it_stands) {
            ++signs;
            // Windows shuts down at this moment: the game that is saved has the orders, whole, and its turn is settled.
            app::LastSave last(g->session, {});
            const app::TurnStands stands = until_it_stands();
            over = stands == app::TurnStands::happened;
            last.take_for_closing(stands);
            CHECK(g->tax() == 20);
            CHECK(g->session.mod_scripts->at(0).settled == 1);
            CHECK(g->session.journal.back().ends_with("mod-orders test.orders 1 my_turn"));
        };
        const auto orders = app::next_orders_with_sign(g->session);
        REQUIRE(orders.has_value());
        CHECK(orders->given == 1);
        CHECK(signs == (g == &slow ? 1 : 0));
        CHECK(over == (g == &slow));
        CHECK(g->session.stood_still == (g == &slow));
        CHECK_FALSE(app::next_orders_with_sign(g->session).has_value());
        CHECK(signs == (g == &slow ? 1 : 0));  // nothing to do: no other thread, no sign
    }
    CHECK(slow.bytes() == quick.bytes());
}

TEST_CASE("mod orders: behind a button he may ruin himself, but he reads it first", "[app][mods][script][orders]") {
    Orders g("mod-orders-warns",
             "if n == 1 then act.people(1, 'farmers', 'scientists', 42) elseif n == 2 then "
             "act.tax(0) for i = 1, 6 do act.build(1, 207) end else act.tax(10) end");
    g.allow();
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const bool de = language == Language::german;
        const ModOrders hungry = g.press(1);
        INFO(lines_of(hungry) << hungry.warning);
        REQUIRE(hungry.given == 1);
        CHECK(app::note_of(g.session, hungry)
                  .words.starts_with(de ? "Das führt zu einer Hungersnot." : "This leads to famine."));
        CHECK(app::note_of(g.session, hungry).can_go_back);
        REQUIRE(app::take_mod_orders_back(g.session, hungry));
        const ModOrders costly = g.press(2);
        INFO(lines_of(costly) << costly.warning);
        REQUIRE(costly.given > 1);
        CHECK(app::note_of(g.session, costly).words.starts_with(de ? "Das führt i" : "This leads to debts in"));
        CHECK(costly.warning.find(de ? "zu Schulden" : "debts") != std::string::npos);
        REQUIRE(app::take_mod_orders_back(g.session, costly));
        const ModOrders harmless = g.press(3);
        CHECK(harmless.warning.empty());
        REQUIRE(app::take_mod_orders_back(g.session, harmless));
    }
}

// Colonists of the home world in the saved game: the race of each, 9 = an android of this layout.
void people_of(Orders& g, const std::vector<int>& races, int job) {
    constexpr std::size_t kPeople = 0x0A, kFirst = 0x0C;
    save::SaveFile other = *g.session.save;
    app::WindowKeys keys;
    (void)g.facts(keys);
    save::Colony& c = other.colonies.at(keys.colonies.at(0));
    const int android = sim::layout_for_slots(other.players.size()).android();
    c.population = c.raw[kPeople] = static_cast<std::uint8_t>(races.size());
    for (std::size_t i = 0; i < races.size(); ++i) {
        std::uint32_t word = c.raw[kFirst + 4 * i] | static_cast<std::uint32_t>(c.raw[kFirst + 4 * i + 1]) << 8U |
                             static_cast<std::uint32_t>(c.raw[kFirst + 4 * i + 2]) << 16U |
                             static_cast<std::uint32_t>(c.raw[kFirst + 4 * i + 3]) << 24U;
        if (i > 0) {  // like the first one in everything but its people
            word = c.raw[kFirst] | static_cast<std::uint32_t>(c.raw[kFirst + 1]) << 8U |
                   static_cast<std::uint32_t>(c.raw[kFirst + 2]) << 16U |
                   static_cast<std::uint32_t>(c.raw[kFirst + 3]) << 24U;
        }
        word = (word & ~0xFU & ~(3U << 7U)) | static_cast<std::uint32_t>(races[i] == 9 ? android : races[i]) |
               static_cast<std::uint32_t>(job) << 7U;
        for (std::size_t b = 0; b < 4; ++b) {
            c.raw[kFirst + 4 * i + b] = static_cast<std::uint8_t>(word >> (8 * b));
        }
        c.pop_job.at(i) = word;  // a save has them twice: as bytes and as numbers, which the orders work with
    }
    g.session.save = std::make_shared<const save::SaveFile>(std::move(other));
}

TEST_CASE("mod orders: the number of colonists in the note is the true one, and androids stop nobody",
          "[app][mods][script][orders]") {
    Orders g("mod-orders-people", "act.people(1, 'workers', 'scientists', n)");
    g.allow();
    SECTION("fewer than were wanted") {
        people_of(g, {0, 0, 0, 0, 0}, 1);
        const ModOrders out = g.press(42);
        REQUIRE(out.given == 1);
        CHECK(out.lines[0].text.ends_with(": 5 from workers to scientists"));
    }
    SECTION("androids keep their work, the others go") {
        people_of(g, {0, 0, 9, 9, 9, 9}, 1);
        const ModOrders out = g.press(4);
        INFO(lines_of(out));
        REQUIRE(out.given == 1);
        CHECK(out.lines[0].text.ends_with(": 2 from workers to scientists"));
    }
}

TEST_CASE("mod orders: 64 orders of the game are the most, however many one of the script is",
          "[app][mods][script][orders][security]") {
    Orders g(
        "mod-orders-most",
        "for i = 1, 32 do act.people(1, 'workers', 'scientists', 42) act.people(1, 'scientists', 'workers', 42) end");
    g.allow();
    people_of(g, {0, 1, 2, 0, 1, 2}, 1);  // three peoples: each order of the script is three of the game
    const std::size_t before = g.session.journal.size();
    const ModOrders out = g.press();
    CHECK(out.given < 64);
    CHECK(out.lines.back().text.ends_with("(not given: more than 64 orders at once)"));
    CHECK(g.session.journal.size() == before + 64 + 1);
    CHECK(g.session.journal.back().ends_with("mod-orders test.orders 64 press"));
    CHECK(app::take_mod_orders_back(g.session, out));
}

TEST_CASE("mod orders: the same thing ordered again and again is one line in the log", "[app][mods][script][orders]") {
    Orders g("mod-orders-log", "for i = 1, 32 do act.tax(10) act.tax(20) end act.build(1, 203) act.build(1, 207)");
    g.allow();
    const std::size_t before = g.session.log.size();
    const ModOrders out = g.press();
    CHECK(out.given == 64);
    CHECK(out.lines.size() >= 64);  // the note has all of them
    CHECK(g.session.log.size() == before + 1);
    CHECK(last_log(g).ends_with("tax rate 20% instead of 10%"));
}

TEST_CASE("mod orders: no page and no order while the map is about to open a window of the turn",
          "[app][mods][script][orders]") {
    Orders g("mod-orders-comes", "act.tax(30)", "act.tax(20)");
    g.allow(OrderSwitch::press);
    g.allow(OrderSwitch::my_turn);
    REQUIRE(app::has_mod_windows(g.session));
    bool comes = true;
    g.session.window_comes = [&comes] { return comes; };
    CHECK_FALSE(app::has_mod_windows(g.session));
    CHECK(app::open_mod_windows(g.session).kind == ui::Transition::Kind::stay);
    CHECK_FALSE(app::mod_orders_open(g.session));
    CHECK(g.press().given == 0);
    CHECK_FALSE(app::next_orders_of_turn(g.session).has_value());
    comes = false;
    CHECK(g.press().given == 1);
    CHECK(g.starts().size() == 1);
}

// Who begins or ends to explore by himself leaves or joins the fleets of the lists, and no save is another one for
// that.
TEST_CASE("mod orders: a page knows the fleets of now also when only an explorer was stopped",
          "[app][mods][script][orders]") {
    Game g("mod-orders-scouts");
    test::ModFiles files = orders_mod("act.tax(30)");
    for (auto& [name, text] : files) {
        if (name == "script/window.lua") {
            text =
                "on('page', function() page.text('a') page.number(game.fleet(1, 'ships')) end)\n"
                "on('press', function() end)";
        }
    }
    g.add(files, "test.orders");
    (void)g.begin();
    const std::string all = app::mod_page(g.session, 0).parts.at(0).text;
    const auto ship =
        std::ranges::find_if(g.session.save->ships, [](const save::Ship& s) { return app::waits_in_orbit(s, 0); });
    REQUIRE(ship != g.session.save->ships.end());
    g.session.scouts.push_back({.empire = 0, .ship = static_cast<std::uint16_t>(ship - g.session.save->ships.begin())});
    CHECK(app::mod_page(g.session, 0).parts.at(0).text != all);
    g.session.scouts.clear();
    CHECK(app::mod_page(g.session, 0).parts.at(0).text == all);
}

// Two short cuts past what the build screen does for a colony: they have to say the same.
TEST_CASE("mod orders: the price and the list of a colony are those of its screens", "[app][mods][script][orders]") {
    Orders g("mod-orders-same", "act.build(1, n)");
    g.allow();
    const auto rules = app::play_rules(g.session);
    for (const std::int64_t item : {1, 7, 203, 207, 250}) {
        const ModOrders out = g.press(item);
        for (const std::int32_t money : {0, 40, 400, 30'000}) {
            save::SaveFile other = *g.session.save;
            for (std::size_t i = 0; i < 4; ++i) {
                other.players[0].raw[0x32 + i] =
                    static_cast<std::uint8_t>(static_cast<std::uint32_t>(money) >> (8 * i));
            }
            other.players[0].treasury_bc = static_cast<std::uint32_t>(money);
            auto state = save::to_turn_state(other, "s");
            REQUIRE(state.has_value());
            for (std::uint16_t c = 0; c < other.colonies.size(); ++c) {
                const auto asked = save::preview_buy(other, *rules, 0, c);
                const auto price = sim::price_to_buy(*state, *rules, 0, c);
                CAPTURE(item, money, c);
                REQUIRE(asked.has_value());
                CHECK(price == (asked->ok() ? std::optional{asked->bc} : std::nullopt));
                const auto whole = sim::build_screen_view(*state, *rules, 0, c);
                const auto lists = sim::build_screen_view(*state, *rules, 0, c, true, sim::BuildParts::lists);
                REQUIRE(whole.has_value() == lists.has_value());
                if (whole) {
                    CHECK(whole->building_ids == lists->building_ids);
                    CHECK(whole->ships == lists->ships);
                    CHECK(whole->queue == lists->queue);
                    CHECK(whole->building11_listed == lists->building11_listed);
                }
            }
        }
        if (out.given > 0) {
            CHECK(app::take_mod_orders_back(g.session, out));
        }
    }
}

// ---- other mods, saves, recordings ----

TEST_CASE("mod orders: each mod acts by itself, sees what the one before did, and has its own note",
          "[app][mods][script][orders]") {
    Game both("mod-orders-two");
    both.add(orders_mod("act.tax(10)", "act.tax(20)", "test.a"), "test.a");
    both.add(orders_mod("act.tax(10)", "act.tax(game.tax() + 10)", "test.b"), "test.b");
    (void)both.begin();
    for (std::size_t i = 0; i < 2; ++i) {
        app::switch_orders(both.session, *both.session.mod_scripts->at(i).mod, OrderSwitch::my_turn, true);
    }
    const auto first = app::next_orders_of_turn(both.session);
    REQUIRE(first.has_value());
    CHECK(first->script == 0);
    CHECK(both.session.save->players[0].raw[kTax] == 20);
    const auto second = app::next_orders_of_turn(both.session);
    REQUIRE(second.has_value());
    CHECK(second->script == 1);
    CHECK(both.session.save->players[0].raw[kTax] == 30);
    CHECK_FALSE(app::next_orders_of_turn(both.session).has_value());
    CHECK(app::take_mod_orders_back(both.session, *second));
    CHECK(both.session.save->players[0].raw[kTax] == 20);
}

TEST_CASE("mod orders: a recording of such a game plays without the mod", "[app][mods][script][orders][replay]") {
    Orders g("mod-orders-replay", "act.tax(30)", "act.tax(20) act.build(1, 207)", true);
    g.allow(OrderSwitch::press);
    g.allow(OrderSwitch::my_turn);
    for (int n = 0; n < 3; ++n) {
        (void)g.starts();
        (void)g.press();
        g.turn();
    }
    const app::ReplayBytes image = app::replay_image(*g.session.save);
    g.session.options.mod_orders.clear();
    g.session.mod_scripts.reset();
    auto player = app::ReplayPlayer::open(g.session);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == image);
}

TEST_CASE("mod orders: a game without them stays the same, and its save has no line of them",
          "[app][mods][script][orders][saves]") {
    Game g("mod-orders-none");
    g.add(scripted("on('turn_end', function() act.add('count', 1) end)"), "test.script");
    (void)g.begin();
    g.turn();
    g.session.pending_reports.clear();
    const auto save = g.session.save;
    const auto scripts = g.session.mod_scripts;
    CHECK_FALSE(app::next_orders_of_turn(g.session).has_value());
    CHECK(g.session.save == save);
    CHECK(g.session.mod_scripts == scripts);
    for (const std::string& line : mods::script_lines(*g.session.mod_scripts)) {
        CHECK(line.find("settled") == std::string::npos);
    }
    for (const std::string& line : g.session.journal) {
        CHECK(line.find(app::kModOrders) == std::string::npos);
    }
}

// ---- words ----

TEST_CASE("mod orders: the note and the questions in both languages", "[app][mods][script][orders]") {
    Orders g("mod-orders-words", "act.tax(30)", "act.tax(20)");
    g.allow(OrderSwitch::press);
    const ModOrders out = g.press();
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const bool de = language == Language::german;
        const ui::ModOrdersNote note = app::note_of(g.session, out);
        CHECK(note.words == (de ? "1 Befehl wurde gegeben." : "1 order was given."));
        CHECK(note.when == (de ? "Spielzug 1" : "Turn 1"));
        CHECK(note.can_go_back);
        CHECK(note.can_stop);
        // By itself: one order is "it", several are "them" (#3039).
        ModOrders alone = out;
        alone.by_itself = true;
        CHECK(app::note_of(g.session, alone).words ==
              (de ? "1 Befehl wurde gegeben. Der Mod hat ihn zu Beginn deines Spielzugs von selbst gegeben."
                  : "1 order was given. The mod gave it by itself at the start of your turn."));
        alone.given = 2;
        alone.lines.resize(2);
        CHECK(app::note_of(g.session, alone).words ==
              (de ? "2 Befehle wurden gegeben. Der Mod hat sie zu Beginn deines Spielzugs von selbst gegeben."
                  : "2 orders were given. The mod gave them by itself at the start of your turn."));
        // STOP and TAKE BACK: both sentences, whichever came first (#3040).
        using Back = app::NoteDone::Back;
        const std::string stopped =
            de ? "\nSeine Knöpfe geben jetzt keine Befehle mehr." : "\nIts buttons give no more orders.";
        CHECK(app::note_of(g.session, out, {.stopped = true}).words == note.words + stopped);
        const ui::ModOrdersNote both = app::note_of(g.session, out, {.back = Back::went, .stopped = true});
        CHECK(both.words.starts_with(de ? "Alles ist zurückgenommen." : "All of it is taken back."));
        CHECK(both.words.ends_with(stopped));
        CHECK(both.lines.empty());
        CHECK_FALSE(both.can_go_back);
        CHECK_FALSE(both.can_stop);
        CHECK(app::note_of(g.session, out, {.back = Back::failed, .stopped = true}).words.ends_with(stopped));
        const std::string question = app::own_turn_question(g.session);
        CHECK(question.find(de ? "zu Beginn deiner Spielzüge" : "at the start of your turns") != std::string::npos);
        CHECK(question.find("\n\n") != std::string::npos);
    }
}

// In a large game all lists together take longer than a page may: each is fetched when somebody asks about it, and what
// a colony can build for that colony alone. What is fetched is the same as all at once.
TEST_CASE("mod orders: only what a script asks for is fetched", "[app][mods][script][orders]") {
    Orders g("mod-orders-lazy", "act.tax(30)");
    app::WindowKeys all_keys;
    const mods::WindowFacts all = g.facts(all_keys);
    const auto after = [&g](const std::string& body, app::WindowKeys& keys) {
        auto facts = app::window_facts(g.session, {}, &keys);
        REQUIRE(facts.has_value());
        const auto mod = test::read_mod(orders_mod(body)).mod;
        REQUIRE(mod);
        const mods::WindowOrders asked = mods::ask_orders(*mod, {}, *facts, {.button = "go"});
        INFO(asked.detail);
        REQUIRE(asked.fault == scripting::Fault::none);
        return std::move(*facts);
    };
    app::WindowKeys keys;
    const mods::WindowFacts none = after("act.tax(game.tax() + 10)", keys);
    CHECK(none.orders->there == std::array<bool, mods::kOrderParts>{});
    CHECK(keys.colonies.empty());
    app::WindowKeys one_keys;
    const mods::WindowFacts one = after("local a = game.price(1)", one_keys);
    CHECK(one.orders->stars.empty());
    CHECK(one.orders->leaders.empty());
    CHECK(one.orders->colonies.at(0).offered);
    CHECK(one.orders->colonies[0].can_build == all.orders->colonies.at(0).can_build);
    CHECK(one.orders->colonies[0].list == all.orders->colonies[0].list);
    CHECK(one_keys.lists == all_keys.lists);
    app::WindowKeys star_keys;
    const mods::WindowFacts stars = after("local a = game.fleet(1, 'ships')", star_keys);
    CHECK(stars.orders->colonies.empty());
    CHECK(star_keys.stars == all_keys.stars);
    CHECK(star_keys.fleets == all_keys.fleets);
}

// ---- time ----

TEST_CASE("mod orders: the time they take in this small game", "[app][mods][script][orders]") {
    Orders g("mod-orders-time", "for i = 1, 32 do act.tax(10) act.tax(20) end");
    g.allow();
    ModOrders out;
    const double seconds = test::worked_seconds_of([&] { out = g.press(); });
    INFO(seconds << " s");
    CHECK(out.given == 64);
    CHECK(seconds < 3.0);
}
