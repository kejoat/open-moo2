// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen without game data: the grid order of a fleet, the entering state, the small icons' places and the
// buttons that follow the state (docs/re/fleets-screen.md). Data-gated comparison with captures: fleets_data_test.cpp.
#include "openmoo2/ui/fleets_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdio>
#include <set>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/fleets_panel.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// A ship and a fleet icon with made-up values.
sim::FleetsShip ship(std::uint8_t kind, std::uint8_t hull, std::uint8_t picture) {
    sim::FleetsShip s;
    s.kind = kind;
    s.hull = hull;
    s.picture = picture;
    return s;
}

sim::FleetSight icon(std::uint8_t owner, sim::FleetSpot spot, std::uint16_t star) {
    sim::FleetSight f;
    f.owner = owner;
    f.picture = owner;
    f.spot = spot;
    f.star = star;
    return f;
}

// A map of three stars at the corners and in the middle of a 36-star galaxy (scale 15).
sim::FleetsView map_view() {
    sim::FleetsView v;
    v.viewer = 1;
    v.map_scale = 15;
    for (const auto& [x, y] : {std::pair<int, int>{0, 0}, {334, 124}, {600, 300}}) {
        sim::PlanetsMapStar s;
        s.x = static_cast<std::uint16_t>(x);
        s.y = static_cast<std::uint16_t>(y);
        v.stars.push_back(s);
    }
    return v;
}

// Made-up art: the icons alone, and the whole screen.
ui::FleetsArt icon_art() {
    ui::FleetsArt art;
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = {10, 9};
    for (auto& pic : art.small_icons) {
        pic[0] = sprite;
    }
    return art;
}

}  // namespace

TEST_CASE("fleets screen: the grid lists the highest hull and picture first, then colony ships, transports, outposts",
          "[ui][fleets]") {
    std::vector<sim::FleetsShip> ships{ship(4, 0, 0), ship(1, 0, 45), ship(0, 0, 3),
                                       ship(2, 0, 9), ship(0, 2, 5),  ship(0, 0, 7)};
    sim::sort_fleet_ships(ships);
    REQUIRE(ships.size() == 6);
    CHECK(ships[0].hull == 2);     // key 105
    CHECK(ships[1].picture == 7);  // key 7
    CHECK(ships[2].picture == 3);
    CHECK(ships[3].kind == 1);  // -1
    CHECK(ships[4].kind == 2);  // -2
    CHECK(ships[5].kind == 4);  // -3
}

TEST_CASE("fleets screen: the screen starts with the first fleet of the viewer in list order", "[ui][fleets]") {
    sim::FleetsView v = map_view();
    CHECK(v.first_own_icon() == -1);
    v.icons = {icon(3, sim::FleetSpot::star_primary, 0), icon(1, sim::FleetSpot::star_second, 1),
               icon(1, sim::FleetSpot::star_primary, 2)};
    v.ships.resize(3);
    v.ships[1] = {ship(0, 0, 1), ship(0, 0, 2)};
    CHECK(v.first_own_icon() == 1);
    const ui::FleetsState s = ui::fleets_initial_state(v);
    CHECK(s.icon == 1);
    CHECK(s.first_row == 0);
    CHECK(s.selected.size() == 2);
}

TEST_CASE("fleets screen: a star's marker centre follows the map scale", "[ui][fleets]") {
    const sim::FleetsView v = map_view();
    // x0 + (x * 1000 / 15) * 10 / (506000 / 305), y likewise with 400000 / 182
    CHECK(ui::fleets_star_at(v, 0) == render::Point{15, 52});
    CHECK(ui::fleets_star_at(v, 1) ==
          render::Point{15 + (334 * 1000 / 15) * 10 / 1659, 52 + (124 * 1000 / 15) * 10 / 2197});
    CHECK(ui::fleets_star_at(v, 1) ==
          render::Point{149, 89});  // the home star of the sample game (checked in a capture)
}

TEST_CASE("fleets screen: small icons sit around the star by slot", "[ui][fleets]") {
    sim::FleetsView v = map_view();
    v.icons = {icon(0, sim::FleetSpot::star_primary, 1), icon(0, sim::FleetSpot::star_second, 1),
               icon(0, sim::FleetSpot::star_third, 1), icon(0, sim::FleetSpot::star_ordered, 1)};
    const ui::FleetsArt art = icon_art();
    // The star's anchor is its marker centre minus 3 (computed with the divisors + 1): (146, 86) here (checked in a
    // capture).
    CHECK(ui::fleets_icon_at(v, art, 0) == render::Point{150, 79});  // top right: (+4, -3 - h / 2)
    CHECK(ui::fleets_icon_at(v, art, 1) == render::Point{136, 81});  // left, (-w, -5)
    CHECK(ui::fleets_icon_at(v, art, 2) == render::Point{136, 90});  // the next one down (+h)
    CHECK(ui::fleets_icon_at(v, art, 3) == render::Point{141, 79});  // ordered: (-w / 2, -3 - h / 2)
    // The field of the pointer goes a pixel further than the picture of 10 x 9 (field table read 2026-12-28, #1975).
    CHECK(ui::fleets_icon_field(v, art, 0) == render::Rect{150, 79, 11, 10});
}

TEST_CASE("fleets screen: an icon in transit sits at its own position", "[ui][fleets]") {
    sim::FleetsView v = map_view();
    sim::FleetSight f = icon(0, sim::FleetSpot::in_transit, sim::kNoStar);
    f.x = 334;
    f.y = 124;
    v.icons = {f};
    const ui::FleetsArt art = icon_art();
    // (334 * 10 / 15) = 222 -> 222 * 1000 / 1659 = 133; (124 * 10 / 15) = 82 -> 82 * 1000 / 2197 = 37; minus half the
    // icon
    CHECK(ui::fleets_icon_at(v, art, 0) == render::Point{15 + 133 - 5, 52 + 37 - 4});
}

TEST_CASE("fleets screen: a course starts at the icon also above the map's edge, on the leaders screen's map too",
          "[ui][fleets][leaders]") {
    sim::FleetsView v = map_view();
    sim::FleetSight f = icon(1, sim::FleetSpot::in_transit, sim::kNoStar);
    f.x = 334;
    f.y = 2;  // the icon stands over the upper edge of both maps
    f.route_to = 1;
    v.icons = {f};
    const ui::FleetsArt art = icon_art();
    const auto pixels_in_row = [](const ui::Surface& s, std::int32_t y) {
        int n = 0;
        for (std::int32_t x = 0; x < s.width(); ++x) {
            n += s.pixels().at({x, y}) != 0 ? 1 : 0;
        }
        return n;
    };
    for (const ui::FleetsMapLayout& map : {ui::kFleetsMapLayout, ui::kLeaderFleetMap}) {
        CAPTURE(map.box.x);
        ui::Surface surface;
        ui::fleets_draw_courses(surface, art, v, map, 0);
        const render::Point from = ui::fleets_icon_at(v, art, 0, map);
        REQUIRE(from.y + 4 <= map.box.y + 1);
        CHECK(pixels_in_row(surface, from.y + 4) > 0);
        // Another empire's fleet has one only where the view names its destination.
        v.icons[0].owner = 3;
        v.icons[0].line_to = sim::kNoStar;
        ui::Surface none;
        ui::fleets_draw_courses(none, art, v, map, 0);
        CHECK(pixels_in_row(none, from.y + 4) == 0);
        v.icons[0].owner = f.owner;
    }
}

namespace {

std::shared_ptr<const ui::FleetsArt> screen_art() {
    auto art = std::make_shared<ui::FleetsArt>(icon_art());
    auto table = std::make_shared<formats::StringTable>();
    table->strings.assign(400, "text");
    art->texts.h = table;
    return art;
}

// Input events for the screen under test.
ui::InputEvent press_at(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {at.x + 4, at.y + 4};
    return e;
}

// Input events for the screen under test.
ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

// Two fleets of the viewer: slots 5 (warship), 7 (transport) at star 1 and slot 3 at star 2, plus a foreign one.
sim::FleetsView order_view() {
    sim::FleetsView v = map_view();
    v.star_facts.resize(v.stars.size());
    v.own_ships = 3;
    v.icons = {icon(1, sim::FleetSpot::star_primary, 1), icon(1, sim::FleetSpot::star_primary, 2),
               icon(3, sim::FleetSpot::star_primary, 0)};
    v.ships = {{ship(0, 0, 1), ship(2, 0, 9)}, {ship(0, 0, 1)}, {ship(0, 0, 1)}};
    v.ships[0][0].slot = 5;
    v.ships[0][1].slot = 7;
    v.ships[1][0].slot = 3;
    v.ships[2][0].slot = 1;
    return v;
}

}  // namespace

TEST_CASE("fleets screen: dim buttons are silent, as the original has no fields there (#1976)", "[ui][fleets]") {
    ui::FleetsScreen screen(order_view(), screen_art());
    const auto sound = [&](render::Point at) { return screen.click_sound({at.x + 4, at.y + 4}); };
    CHECK(sound(ui::kFleetsAllAt) == ui::ClickSound::button);
    CHECK(sound(ui::kFleetsScrapAt) == ui::ClickSound::none);  // no ship is marked
    CHECK(sound(ui::kFleetsUpAt) == ui::ClickSound::none);     // the grid shows every ship
    CHECK(sound(ui::kFleetsDownAt) == ui::ClickSound::none);
    CHECK(sound(ui::kFleetsLeadersAt) == ui::ClickSound::button);
    screen.handle(press_at(ui::kFleetsAllAt));
    CHECK(sound(ui::kFleetsScrapAt) == ui::ClickSound::button);
    const render::Rect foreign = ui::fleets_icon_field(screen.view(), *screen_art(), 2);
    screen.handle(press_at({foreign.x, foreign.y}));
    REQUIRE(screen.state().icon == 2);
    CHECK(sound(ui::kFleetsAllAt) == ui::ClickSound::none);
    CHECK(sound(ui::kFleetsScrapAt) == ui::ClickSound::none);
}

TEST_CASE("fleets screen: marking, the filters and the arrows", "[ui][fleets]") {
    ui::FleetsScreen screen(order_view(), screen_art());
    openmoo2::test::walk_held(screen);
    CHECK(screen.state().icon == 0);
    CHECK(screen.selected_slots().empty());
    screen.handle(press_at(ui::kFleetsAllAt));
    CHECK(screen.selected_slots() == std::vector<std::uint16_t>{5, 7});
    screen.handle(press_at(ui::kFleetsNextAt));  // own fleets only, in the order of the ship table
    CHECK(screen.state().icon == 1);
    CHECK(screen.selected_slots().empty());
    screen.handle(press_at(ui::kFleetsPrevAt));
    CHECK(screen.state().icon == 0);
    screen.handle(press_at(ui::kFleetsCombatAt));  // the warships are hidden: ALL marks the rest
    CHECK(!screen.state().combat);
    CHECK(ui::fleets_listed(screen.view(), screen.state()) == std::vector<std::size_t>{1});
    screen.handle(press_at(ui::kFleetsAllAt));
    CHECK(screen.selected_slots() == std::vector<std::uint16_t>{7});
}

TEST_CASE("fleets screen: a black hole in the way does not tell the name of an unknown star, except in Classic",
          "[ui][fleets]") {
    for (const bool classic : {false, true}) {
        for (const bool known : {false, true}) {
            std::string told;
            ui::FleetsHooks hooks;
            hooks.names_unknown_star = classic;
            hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) {
                sim::MovePlan plan;
                plan.ok = false;
                plan.blocked = true;
                return std::optional{plan};
            };
            hooks.order = [](const sim::Command&) { return sim::CommandResult{}; };
            hooks.box = [&told](ui::FleetsHooks::Box, const std::string& text) {
                told = text;
                return ui::Transition::stay();
            };
            sim::FleetsView view = order_view();
            for (std::size_t s = 0; s < view.stars.size(); ++s) {
                view.stars[s].name = "Secret";
                view.stars[s].black_hole = false;
                view.star_facts[s].known = known;
            }
            ui::FleetsScreen screen(view, screen_art(), hooks);
            screen.handle(press_at(ui::kFleetsAllAt));
            REQUIRE_FALSE(screen.selected_slots().empty());
            static_cast<void>(screen.send_to(0));
            CHECK(told == (classic || known ? "text to Secret" : "text"));
            // Data in another language: no English word in the sentence (the Remake only, app::fleets_hooks).
            hooks.english_joint = false;
            ui::FleetsScreen other(view, screen_art(), hooks);
            other.handle(press_at(ui::kFleetsAllAt));
            static_cast<void>(other.send_to(0));
            CHECK(told == (classic || known ? "Secret: text" : "text"));
        }
    }
}

TEST_CASE("fleets screen: the line of a trip that can be made is not the black hole's (#2024)", "[ui][fleets]") {
    ui::FleetsTexts texts = screen_art()->texts;
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 8;
        face.advance.fill(4);
        for (auto& glyph : face.glyphs) {
            glyph.push_back({0, 0, 1});
        }
    }
    texts.fonts = fonts;
    sim::FleetsView view = order_view();
    for (std::size_t s = 0; s < view.stars.size(); ++s) {
        view.stars[s].black_hole = false;
    }
    const auto line = [&](bool ok, bool blocked) {
        sim::MovePlan plan;
        plan.ok = ok;
        plan.eta = 3;
        plan.blocked = blocked;
        ui::Surface surface;
        ui::draw_fleets_star_line(surface, texts, view, 0, plan);
        std::vector<std::uint8_t> out;
        for (std::int32_t y = 0; y < surface.height(); ++y) {
            for (std::int32_t x = 0; x < surface.width(); ++x) {
                out.push_back(surface.pixels().at({x, y}));
            }
        }
        return out;
    };
    const auto goes = line(true, false);
    CHECK(line(true, true) == goes);  // a navigator: marked as blocked, and still possible
    CHECK(line(false, true) != goes);
}

TEST_CASE("fleets screen: a click on a black hole without a marked ship is refused aloud in Classic only (#1776)",
          "[ui][fleets][classic]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        int told = 0;
        ui::FleetsHooks hooks;
        hooks.black_hole_first = classic;
        hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return std::optional<sim::MovePlan>{}; };
        hooks.order = [](const sim::Command&) { return sim::CommandResult{}; };
        hooks.box = [&told](ui::FleetsHooks::Box kind, const std::string&) {
            CHECK(kind == ui::FleetsHooks::Box::warning);
            ++told;
            return ui::Transition::stay();
        };
        sim::FleetsView view = order_view();
        for (auto& star : view.stars) {
            star.black_hole = false;
        }
        view.stars[0].black_hole = true;
        ui::FleetsScreen screen(view, screen_art(), hooks);
        REQUIRE(screen.selected_slots().empty());
        static_cast<void>(screen.send_to(1));  // any other star: nothing in both
        CHECK(told == 0);
        static_cast<void>(screen.send_to(0));
        CHECK(told == (classic ? 1 : 0));
        screen.handle(press_at(ui::kFleetsAllAt));  // with ships marked both say it
        static_cast<void>(screen.send_to(0));
        CHECK(told == (classic ? 2 : 1));
    }
}

TEST_CASE("fleets screen: scrapping asks, and NO leaves everything", "[ui][fleets]") {
    ui::FleetsHooks hooks;
    std::vector<sim::Command> orders;
    std::function<ui::Transition(bool)> answer;
    int questions = 0;
    int boxes = 0;
    hooks.order = [&](const sim::Command& c) {
        orders.push_back(c);
        return sim::CommandResult{};
    };
    hooks.scrap_facts = [](const std::vector<std::uint16_t>&) {
        sim::ScrapFacts f;
        f.at_own_colony = true;
        f.value = 10;
        return f;
    };
    hooks.ask = [&](const std::string&, std::function<ui::Transition(bool)> a) {
        ++questions;
        answer = std::move(a);
        return ui::Transition::stay();
    };
    hooks.box = [&](ui::FleetsHooks::Box, const std::string&) {
        ++boxes;
        return ui::Transition::stay();
    };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    screen.handle(press_at(ui::kFleetsScrapAt));
    CHECK(questions == 0);  // nothing marked
    screen.handle(press_at(ui::fleets_cell_at(0)));
    screen.handle(press_at(ui::kFleetsScrapAt));
    REQUIRE(questions == 1);
    answer(false);
    CHECK(orders.empty());
    CHECK(boxes == 1);
    screen.handle(key('s'));
    REQUIRE(questions == 2);
    answer(true);
    REQUIRE(orders.size() == 1);
    CHECK(sim::to_text(orders[0]) == "scrap 1 5");
}

TEST_CASE("fleets screen: the message after scrapping names the technologies that were learned", "[ui][fleets]") {
    // The name list holds 83 names of fields before those of the applications (#841: it named one 83 places too early).
    auto art = std::make_shared<ui::FleetsArt>(*screen_art());
    auto names = std::make_shared<std::vector<std::string>>();
    for (int k = 0; k < 300; ++k) {
        names->push_back("entry " + std::to_string(k));
    }
    art->texts.tech = names;
    ui::FleetsHooks hooks;
    hooks.order = [](const sim::Command&) {
        sim::CommandResult r;
        r.technologies.push_back({.ship = 5, .app = 121});
        r.technologies.push_back({.ship = 5, .app = 7});
        return r;
    };
    hooks.scrap_facts = [](const std::vector<std::uint16_t>&) {
        sim::ScrapFacts f;
        f.at_own_colony = true;
        f.value = 10;
        return f;
    };
    std::function<ui::Transition(bool)> answer;
    hooks.ask = [&](const std::string&, std::function<ui::Transition(bool)> a) {
        answer = std::move(a);
        return ui::Transition::stay();
    };
    std::vector<ui::ScrapReport> shown;
    hooks.reports = [&](std::vector<ui::ScrapReport> reports) {
        shown = std::move(reports);
        return ui::Transition::stay();
    };
    ui::FleetsScreen screen(order_view(), art, hooks);
    screen.handle(press_at(ui::fleets_cell_at(0)));
    screen.handle(press_at(ui::kFleetsScrapAt));
    REQUIRE(answer);
    answer(true);
    REQUIRE(shown.size() == 1);
    CHECK(shown[0].text.find("entry 204\n") != std::string::npos);
    CHECK(shown[0].text.find("entry 90\n") != std::string::npos);
    CHECK(shown[0].text.find("entry 121\n") == std::string::npos);
}

TEST_CASE("fleets screen: only the original reports an empty part of a scrapped ship or one name twice (#842, #863)",
          "[ui][fleets]") {
    auto art = std::make_shared<ui::FleetsArt>(*screen_art());
    auto names = std::make_shared<std::vector<std::string>>();
    for (int k = 0; k < 300; ++k) {
        names->push_back("entry " + std::to_string(k));
    }
    art->texts.tech = names;
    // What the message box shows after scrapping, for the technologies drawn; empty = no box.
    const auto reports = [&](std::vector<int> drawn, bool fixed) {
        ui::FleetsHooks hooks;
        hooks.fix_scrap_message = fixed;
        hooks.order = [&](const sim::Command&) {
            sim::CommandResult r;
            for (const int app : drawn) {
                r.technologies.push_back({.ship = 5, .app = app});
            }
            return r;
        };
        hooks.scrap_facts = [](const std::vector<std::uint16_t>&) {
            sim::ScrapFacts f;
            f.at_own_colony = true;
            f.value = 10;
            return f;
        };
        std::function<ui::Transition(bool)> answer;
        hooks.ask = [&](const std::string&, std::function<ui::Transition(bool)> a) {
            answer = std::move(a);
            return ui::Transition::stay();
        };
        std::vector<std::string> texts;
        hooks.reports = [&](std::vector<ui::ScrapReport> list) {
            for (const ui::ScrapReport& report : list) {
                texts.push_back(report.text);
            }
            return ui::Transition::stay();
        };
        ui::FleetsScreen screen(order_view(), art, hooks);
        screen.handle(press_at(ui::fleets_cell_at(0)));
        screen.handle(press_at(ui::kFleetsScrapAt));
        REQUIRE(answer);
        answer(true);
        return texts;
    };
    const auto times = [](const std::string& text, const std::string& word) {
        int n = 0;
        for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
            ++n;
        }
        return n;
    };
    CHECK(reports({0}, true).empty());
    REQUIRE(reports({0}, false).size() == 1);
    CHECK(times(reports({0}, false)[0], "entry") == 0);
    REQUIRE(reports({9, 0, 9}, true).size() == 1);
    CHECK(times(reports({9, 0, 9}, true)[0], "entry 92") == 1);
    REQUIRE(reports({9, 0, 9}, false).size() == 1);
    CHECK(times(reports({9, 0, 9}, false)[0], "entry 92") == 2);
    CHECK(times(reports({9, 0, 9}, false)[0], "entry") == 2);
}

TEST_CASE("fleets screen: an arrow to another fleet misplaces the bar only in the original (#803, #861)",
          "[ui][fleets][scroll]") {
    sim::FleetsView view = map_view();
    view.icons = {icon(1, sim::FleetSpot::star_primary, 0), icon(1, sim::FleetSpot::star_primary, 1)};
    view.ships.resize(2);
    const std::int32_t first = ui::fleets_initial_state(view).icon;
    REQUIRE((first == 0 || first == 1));
    view.ships[static_cast<std::size_t>(first)].assign(25, ship(0, 0, 1));
    view.ships[static_cast<std::size_t>(1 - first)].assign(49, ship(0, 0, 1));
    for (const bool fixed : {true, false}) {
        INFO("fixed " << fixed);
        ui::FleetsHooks hooks;
        hooks.fix_scroll_bar = fixed;
        ui::FleetsScreen screen(view, screen_art(), hooks);
        REQUIRE(screen.state().icon == first);
        screen.handle(key('.'));
        REQUIRE(screen.state().icon == 1 - first);
        ui::ScrollBar bar = screen.state().bar;
        CHECK(screen.state().first_row == 0);
        bar.follow(13, screen.state().first_row);
        CHECK(bar.top() == (fixed ? 0 : 38));  // read from the original with these two fleets
        screen.handle(key('.'));               // back to the smaller fleet: the bar would hang over the end
        bar = screen.state().bar;
        bar.follow(7, screen.state().first_row);
        CHECK(screen.state().first_row == 0);
        CHECK(bar.top() == 0);
    }
}

TEST_CASE("fleets screen: a relocation takes two clicks on stars", "[ui][fleets]") {
    ui::FleetsHooks hooks;
    std::vector<std::string> orders;
    hooks.order = [&](const sim::Command& c) {
        orders.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    hooks.relocation_start = [](int) { return sim::RelocationIssue::none; };
    hooks.relocation_goal = [](int, int, std::string&) { return sim::RelocationIssue::none; };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    const auto star = [&](std::size_t i) {
        const render::Rect f = ui::fleets_star_field(screen.view(), i);
        ui::InputEvent e = press_at({f.x, f.y});
        e.pos = {f.x + 2, f.y + 2};
        return e;
    };
    screen.handle(press_at(ui::kFleetsRelocateAt));
    CHECK(screen.state().mode == ui::FleetsMode::relocate);
    screen.handle(star(1));
    CHECK(screen.state().relocate_from == 1);
    CHECK(orders.empty());
    screen.handle(star(2));
    CHECK(orders == std::vector<std::string>{"relocate 1 1 2"});
}

TEST_CASE("fleets screen: a refused relocation is not reported as done (#1501)", "[ui][fleets]") {
    ui::FleetsHooks hooks;
    std::vector<std::string> orders;
    int boxes = 0;
    bool takes = false;
    hooks.order = [&](const sim::Command& c) {
        orders.push_back(sim::to_text(c));
        sim::CommandResult r;
        r.refusal = takes ? sim::CommandRefusal::none : sim::CommandRefusal::unsupported;
        return r;
    };
    hooks.relocation_start = [](int) { return sim::RelocationIssue::none; };
    hooks.relocation_goal = [](int, int, std::string&) { return sim::RelocationIssue::none; };
    hooks.box = [&](ui::FleetsHooks::Box, const std::string&) {
        ++boxes;
        return ui::Transition::stay();
    };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    const auto star = [&](std::size_t i) {
        const render::Rect f = ui::fleets_star_field(screen.view(), i);
        ui::InputEvent e = press_at({f.x, f.y});
        e.pos = {f.x + 2, f.y + 2};
        return e;
    };
    ui::InputEvent f5;
    f5.type = ui::InputEvent::Type::key_down;
    f5.key = ui::Key::function;
    f5.number = 5;
    const auto all_to_one = [&] {
        screen.handle(f5);
        screen.handle(star(2));
    };
    const auto same_star_twice = [&] {
        screen.handle(press_at(ui::kFleetsRelocateAt));
        screen.handle(star(1));
        screen.handle(star(1));
    };
    all_to_one();
    same_star_twice();
    CHECK(orders.size() == 2);
    CHECK(boxes == 0);  // the program's own notice says that no order was possible
    takes = true;
    all_to_one();
    same_star_twice();
    CHECK(boxes == 2);
}

TEST_CASE("fleets screen: a move that no order was possible for gets no reason of its own (#1503)", "[ui][fleets]") {
    for (const auto why : {sim::CommandRefusal::unsupported, sim::CommandRefusal::bad_ship}) {
        CAPTURE(why == sim::CommandRefusal::bad_ship);
        ui::FleetsHooks hooks;
        int boxes = 0;
        hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 1}; };
        hooks.order = [why](const sim::Command&) {
            sim::CommandResult r;
            r.refusal = why;
            return r;
        };
        hooks.box = [&](ui::FleetsHooks::Box, const std::string&) {
            ++boxes;
            return ui::Transition::stay();
        };
        ui::FleetsScreen screen(order_view(), screen_art(), hooks);
        screen.handle(press_at(ui::fleets_cell_at(0)));
        screen.send_to(2);
        CHECK(boxes == (why == sim::CommandRefusal::bad_ship ? 1 : 0));
    }
}

TEST_CASE("fleets screen: F5 refuses an unexplored star only with the repair (#867)", "[ui][fleets]") {
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        ui::FleetsHooks hooks;
        std::vector<std::string> orders;
        std::vector<ui::FleetsHooks::Box> boxes;
        hooks.fix_relocate_all = fixed;
        hooks.order = [&](const sim::Command& c) {
            orders.push_back(sim::to_text(c));
            return sim::CommandResult{};
        };
        hooks.relocation_goal = [](int, int to, std::string&) {
            return to == 1 ? sim::RelocationIssue::unexplored : sim::RelocationIssue::none;
        };
        hooks.box = [&](ui::FleetsHooks::Box kind, const std::string&) {
            boxes.push_back(kind);
            return ui::Transition::stay();
        };
        ui::FleetsScreen screen(order_view(), screen_art(), hooks);
        const auto star = [&](std::size_t i) {
            const render::Rect f = ui::fleets_star_field(screen.view(), i);
            ui::InputEvent e = press_at({f.x, f.y});
            e.pos = {f.x + 2, f.y + 2};
            return e;
        };
        ui::InputEvent f5;
        f5.type = ui::InputEvent::Type::key_down;
        f5.key = ui::Key::function;
        f5.number = 5;
        screen.handle(f5);
        REQUIRE(screen.state().mode == ui::FleetsMode::relocate_all);
        screen.handle(star(1));
        REQUIRE(boxes.size() == 1);
        CHECK(boxes[0] == (fixed ? ui::FleetsHooks::Box::warning : ui::FleetsHooks::Box::notice));
        CHECK(orders.size() == (fixed ? 0U : 1U));
        // The player may choose again.
        CHECK(screen.state().mode == (fixed ? ui::FleetsMode::relocate_all : ui::FleetsMode::orders));
        if (fixed) {
            screen.handle(star(2));
            CHECK(orders.size() == 1);
            CHECK(boxes.back() == ui::FleetsHooks::Box::notice);
        }
    }
}

TEST_CASE("fleets screen: after a move the place in the list of fleets is kept", "[ui][fleets]") {
    ui::FleetsHooks hooks;
    std::uint64_t revision = 1;
    hooks.revision = [&] { return revision; };
    hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 1}; };
    hooks.order = [&](const sim::Command&) {
        ++revision;
        return sim::CommandResult{};
    };
    // The order puts another icon in front of the moved fleet's.
    hooks.load = [&]() -> std::optional<std::pair<sim::FleetsView, std::shared_ptr<const ui::FleetsArt>>> {
        sim::FleetsView v = order_view();
        std::swap(v.icons[0], v.icons[2]);
        std::swap(v.ships[0], v.ships[2]);
        return std::pair{v, screen_art()};
    };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    screen.handle(press_at(ui::kFleetsAllAt));
    const render::Rect f = ui::fleets_star_field(screen.view(), 2);
    ui::InputEvent e = press_at({f.x, f.y});
    e.pos = {f.x + 2, f.y + 2};
    screen.handle(e);
    screen.tick();
    CHECK(screen.state().icon == 2);  // the ships 5 and 7 again
    CHECK(screen.selected_slots().empty());
}

TEST_CASE("fleets screen: after scrapping with a filter a fleet with ships that pass it is shown (#2207)",
          "[ui][fleets]") {
    const bool original = GENERATE(false, true);
    INFO("original " << original);
    // Fleets: an outpost ship, a warship, a warship.
    const auto before = [] {
        sim::FleetsView v = order_view();
        v.icons[2].owner = 1;
        v.ships = {{ship(4, 0, 1)}, {ship(0, 0, 1)}, {ship(0, 0, 1)}};
        v.ships[0][0].slot = 1;
        v.ships[1][0].slot = 2;
        v.ships[2][0].slot = 3;
        return v;
    };
    ui::FleetsHooks hooks;
    hooks.original_fields = original;
    std::uint64_t revision = 1;
    std::function<ui::Transition(bool)> answer;
    hooks.revision = [&] { return revision; };
    hooks.scrap_facts = [](const std::vector<std::uint16_t>&) { return sim::ScrapFacts{}; };
    hooks.ask = [&](const std::string&, std::function<ui::Transition(bool)> a) {
        answer = std::move(a);
        return ui::Transition::stay();
    };
    hooks.order = [&](const sim::Command&) {
        ++revision;
        return sim::CommandResult{};
    };
    std::int32_t scrapped = -1;  // the fleet of warships the screen shows
    hooks.load = [&]() -> std::optional<std::pair<sim::FleetsView, std::shared_ptr<const ui::FleetsArt>>> {
        sim::FleetsView v = before();
        v.icons.erase(v.icons.begin() + scrapped);
        v.ships.erase(v.ships.begin() + scrapped);
        return std::pair{v, screen_art()};
    };
    ui::FleetsScreen screen(before(), screen_art(), hooks);
    screen.set_filters(false, true);
    screen.handle(press_at(ui::kFleetsNextAt));
    scrapped = screen.state().icon;
    REQUIRE(scrapped > 0);
    screen.handle(press_at(ui::kFleetsAllAt));
    screen.handle(press_at(ui::kFleetsScrapAt));
    REQUIRE(answer);
    answer(true);
    screen.tick();
    CHECK(screen.state().icon == (original ? 0 : 1));  // the remaining warship is icon 1 now
}

TEST_CASE("fleets screen: after a move the Remake does not stay at a fleet its filters hide (#2207)", "[ui][fleets]") {
    const bool original = GENERATE(false, true);
    INFO("original " << original);
    ui::FleetsHooks hooks;
    hooks.original_fields = original;
    std::uint64_t revision = 1;
    hooks.revision = [&] { return revision; };
    hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 1}; };
    hooks.order = [&](const sim::Command&) {
        ++revision;
        return sim::CommandResult{};
    };
    // The order leaves a fleet of support ships at the place of the moved one in the list.
    hooks.load = [&]() -> std::optional<std::pair<sim::FleetsView, std::shared_ptr<const ui::FleetsArt>>> {
        sim::FleetsView v = order_view();
        v.ships[0] = {ship(4, 0, 1)};
        v.ships[0][0].slot = 9;
        return std::pair{v, screen_art()};
    };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    screen.set_filters(false, true);
    screen.handle(press_at(ui::kFleetsAllAt));
    const render::Rect f = ui::fleets_star_field(screen.view(), 2);
    ui::InputEvent e = press_at({f.x, f.y});
    e.pos = {f.x + 2, f.y + 2};
    screen.handle(e);
    screen.tick();
    CHECK(screen.state().icon == (original ? 0 : 1));
}

TEST_CASE("fleets: the blinking icon and the lines step once a timer tick, 18.2 a second (#277)", "[ui][fleets]") {
    ui::FleetsScreen screen(order_view(), screen_art());
    for (int t = 0; t < 600; ++t) {  // ten seconds of the screen clock
        screen.tick();
    }
    CHECK(screen.state().line_phase == 182 % 8);
    CHECK(screen.state().flash_frame == 182 % ui::kFleetsSmallFrames);
}

TEST_CASE("fleets screen: after a rename the marks stay, after another change they go (#280)", "[ui][fleets]") {
    ui::FleetsHooks hooks;
    std::uint64_t revision = 1;
    std::function<void(sim::FleetsView&)> change = [](sim::FleetsView&) {};
    hooks.revision = [&] { return revision; };
    hooks.load = [&]() -> std::optional<std::pair<sim::FleetsView, std::shared_ptr<const ui::FleetsArt>>> {
        sim::FleetsView v = order_view();
        change(v);
        return std::pair{v, screen_art()};
    };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    screen.handle(press_at(ui::kFleetsAllAt));
    REQUIRE(screen.selected_slots() == std::vector<std::uint16_t>{5, 7});
    change = [](sim::FleetsView& v) { v.ships[0][0].name = "renamed"; };
    ++revision;
    screen.tick();
    CHECK(screen.state().icon == 0);
    CHECK(screen.selected_slots() == std::vector<std::uint16_t>{5, 7});  // the rename keeps the marks
    CHECK(screen.view().ships[0][0].name == "renamed");
    change = [](sim::FleetsView& v) { v.ships[0][0].hits = 3; };  // a damaged ship is not a rename
    ++revision;
    screen.tick();
    CHECK(screen.selected_slots().empty());
}

TEST_CASE("fleets screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][fleets][speed]") {
    speed_test::check_screen_speed([] { return std::make_unique<ui::FleetsScreen>(order_view(), screen_art()); });
}

TEST_CASE("fleets screen: a star of the small map takes the pointer on 12 x 13 pixels, a fleet's icon lies over it",
          "[ui][fleets]") {
    // The field tables of the running original (#972): from 6 left of and 6 above the star's middle on.
    sim::FleetsView view = order_view();
    sim::PlanetsMapStar close = view.stars[1];
    close.x = static_cast<std::uint16_t>(close.x + 10);  // 4 pixels beside star 1
    view.stars.push_back(close);
    view.star_facts.resize(view.stars.size());
    const render::Rect field = ui::fleets_star_field(view, 1);
    CHECK(field.w == 12);
    CHECK(field.h == 13);
    const render::Point middle = ui::fleets_star_at(view, 1);
    CHECK(field.x == middle.x - 6);
    CHECK(field.y == middle.y - 6);
    for (const bool original : {true, false}) {
        CAPTURE(original);
        ui::FleetsHooks hooks;
        hooks.original_fields = original;
        ui::FleetsScreen screen(view, screen_art(), hooks);
        const auto scan = [&](render::Point at) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_move;
            e.pos = at;
            screen.handle(e);
            return screen.state().hover_star;
        };
        CHECK(scan({field.x, field.y + 12}) == 1);
        // The middle of the star beside it lies in the field of star 1: the original's table has that one first, the
        // Remake takes the nearer one.
        CHECK(scan({middle.x + 4, middle.y + 2}) == (original ? 1 : 3));
        // The fleet at star 1 has its icon at the upper right of the star, inside the star's field.
        const render::Point over{middle.x + 2, middle.y - 4};
        REQUIRE(field.contains(over));
        CHECK(scan(over) == -1);
        CHECK(screen.state().hover_icon == 0);
        CHECK(scan({field.x - 1, field.y + 12}) == -1);  // beside the field: what was scanned last stays
        CHECK(screen.state().hover_icon == 0);
    }
}

TEST_CASE("fleets screen: ships are marked and sent to a star with keys alone in the Remake (#1441)",
          "[ui][fleets][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<sim::Command> orders;
        std::vector<std::uint16_t> windows;
        ui::FleetsHooks hooks;
        hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) { return sim::MovePlan{.ok = true}; };
        hooks.order = [&](const sim::Command& c) {
            orders.push_back(c);
            return sim::CommandResult{};
        };
        hooks.ship_window = [&](std::uint16_t ship) {
            windows.push_back(ship);
            return ui::Transition::stay();
        };
        auto made = std::make_unique<ui::FleetsScreen>(order_view(), screen_art(), hooks);
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        if (classic) {
            walk.press({Key::tab, Key::down, Key::space, Key::home});
            walk.explain();
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(screen.selected_slots().empty());
            CHECK(windows.empty());
            continue;
        }
        const std::size_t before = screen.mark_fields().places.size();
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.press({Key::down, Key::right, Key::enter});
        CHECK(screen.selected_slots() == std::vector<std::uint16_t>{7});
        walk.explain();
        CHECK(windows == std::vector<std::uint16_t>{7});
        // Now the stars are places instead of the fleets, each with a spot of its own.
        const auto fields = screen.mark_fields();
        CHECK(fields.places.size() == before - screen.view().icons.size() + screen.view().stars.size());
        CHECK(openmoo2::test::arrows_reach_all(fields));
        for (std::size_t s = 0; s < screen.view().stars.size(); ++s) {
            orders.clear();
            const auto at = screen.mark_fields().named(static_cast<std::int64_t>(s));
            REQUIRE(at);
            walk.choose(*at);
            REQUIRE(orders.size() == 1);
            const auto* move = std::get_if<sim::MoveShips>(&orders.front().order);
            REQUIRE(move != nullptr);
            CHECK(move->star == s);
        }
    }
}

TEST_CASE("fleets screen: a foreign fleet is shown with keys alone, and an own one again (#2564)",
          "[ui][fleets][mark]") {
    sim::FleetsView view = order_view();
    view.icons.push_back(view.icons[2]);  // another fleet at the same place: the mouse finds only the upper one
    view.ships.push_back(view.ships[2]);
    const auto art = screen_art();
    auto made = std::make_unique<ui::FleetsScreen>(view, art);
    const auto& screen = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    const auto place_of = [&](std::size_t fleet) {
        const auto places = screen.mark_fields().places;
        const auto at = std::ranges::find(places, ui::fleets_icon_field(view, *art, fleet));
        REQUIRE(at != places.end());
        return static_cast<std::size_t>(at - places.begin());
    };
    REQUIRE(screen.state().icon == 0);
    CHECK(std::ranges::count(screen.mark_fields().places, ui::fleets_icon_field(view, *art, 2)) == 1);
    walk.choose(place_of(2));
    CHECK(screen.state().icon == 2);
    CHECK(walk.stack.marked_place() == ui::fleets_icon_field(view, *art, 2));  // the light stays with the fleet
    CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
    walk.choose(place_of(1));
    CHECK(screen.state().icon == 1);
    // The mouse takes the light away: the next Enter only brings it back.
    walk.go_to(place_of(2));
    walk.point({5, 5});
    walk.press({ui::Key::enter});
    CHECK(screen.state().icon == 1);
    walk.press({ui::Key::enter});
    CHECK(screen.state().icon == 2);
}

// Every place of a fleet is found by a click on its middle, and every fleet a click can find has one.
TEST_CASE("fleets screen: in a late game with hundreds of fleets each one has its own place, quickly (#2564)",
          "[ui][fleets][mark]") {
    sim::FleetsView view = map_view();
    view.stars.clear();
    for (int s = 0; s < 72; ++s) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(10 + (s * 137) % 740);
        star.y = static_cast<std::uint16_t>(10 + (s * 89) % 560);
        view.stars.push_back(star);
    }
    view.star_facts.resize(view.stars.size());
    constexpr std::array kSpots{sim::FleetSpot::star_primary, sim::FleetSpot::star_second, sim::FleetSpot::star_third,
                                sim::FleetSpot::star_ordered};
    for (int n = 0; n < 600; ++n) {
        view.icons.push_back(icon(static_cast<std::uint8_t>(n % 8), kSpots.at(static_cast<std::size_t>(n) % 4),
                                  static_cast<std::uint16_t>((n / 4) % 72)));
        view.ships.push_back({ship(0, 0, 1)});
    }
    const auto art = screen_art();
    const ui::FleetsScreen screen(view, art);
    std::vector<render::Rect> fields;
    for (std::size_t i = 0; i < view.icons.size(); ++i) {
        fields.push_back(ui::fleets_icon_field(view, *art, i));
    }
    const auto found = [&](render::Point at) {
        return std::ranges::find_if(fields, [at](const render::Rect& r) { return r.contains(at); }) - fields.begin();
    };
    std::set<std::ptrdiff_t> reachable;
    for (const render::Rect& r : fields) {
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                reachable.insert(found({x, y}));
            }
        }
    }
    const auto begun = std::chrono::steady_clock::now();
    constexpr int kTimes = 20;
    ui::MarkFields marks;
    for (int n = 0; n < kTimes; ++n) {
        marks = screen.mark_fields();
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
    std::printf("fleets screen: places of %zu fleets, %zu to be found: %.2f ms\n", view.icons.size(), reachable.size(),
                ms / kTimes);
    constexpr std::int64_t kFleets = std::int64_t{2} << 32;  // the names of the fleets begin there
    std::set<std::ptrdiff_t> named;
    for (std::size_t p = 0; p < marks.places.size(); ++p) {
        if (marks.names[p] >= kFleets) {
            const render::Rect& r = marks.places[p];
            const auto fleet = static_cast<std::ptrdiff_t>(marks.names[p] - kFleets);
            REQUIRE(found({r.x + r.w / 2, r.y + r.h / 2}) == fleet);
            named.insert(fleet);
        }
    }
    CHECK(named == reachable);
    CHECK(reachable.size() > 72);
}

TEST_CASE("fleets screen: a large fleet scrolls under the mark row by row (#1441)", "[ui][fleets][mark]") {
    using ui::Key;
    sim::FleetsView view = order_view();
    view.ships[0].clear();
    for (std::uint16_t i = 0; i < 50; ++i) {
        view.ships[0].push_back(ship(0, 0, 1));
        view.ships[0].back().slot = static_cast<std::uint16_t>(100 + i);
    }
    auto made = std::make_unique<ui::FleetsScreen>(view, screen_art());
    const auto& screen = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.press({Key::tab});
    const std::int32_t columns = screen.layout().columns;
    for (std::int32_t row = 0; row * columns < 50; ++row) {
        CHECK(screen.state().hover_ship == row * columns);
        walk.press({Key::down});
    }
    walk.go_to(0);
    walk.press({Key::home, Key::page_down});
    CHECK(screen.state().first_row > 0);
    CHECK(screen.state().hover_ship == screen.state().first_row * columns);
}

TEST_CASE("lost press: fleets screen (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::FleetsScreen>([] { return std::make_unique<ui::FleetsScreen>(order_view(), screen_art()); },
                                        {.shows = [](const ui::Screen& s) {
                                            const ui::FleetsState& state =
                                                dynamic_cast<const ui::FleetsScreen&>(s).state();
                                            std::string out = std::to_string(state.first_row);
                                            for (const bool marked : state.selected) {
                                                out += marked ? 'x' : '.';
                                            }
                                            return out;
                                        }});
}

TEST_CASE("fleets screen: the question about the officer of a scrapped ship, repaired and as the original asks (#1613)",
          "[ui][fleets][language]") {
    // The question a language with this sentence gets.
    const auto question = [](const std::string& sentence, bool repaired) {
        auto art = std::make_shared<ui::FleetsArt>(icon_art());
        auto h = std::make_shared<formats::StringTable>();
        h->strings.assign(400, "text");
        h->strings[0x7E] = sentence;
        auto e = std::make_shared<formats::StringTable>();
        e->strings.assign(900, "Rank");
        art->texts.h = h;
        art->texts.e = e;
        sim::FleetsView view = order_view();
        sim::FleetsShip& ship = view.ships.front().front();
        ship.name = "Ship";
        ship.details = sim::ShipDetails{};
        ship.details->officer_name = "Name";
        ui::FleetsHooks hooks;
        hooks.fix_values_in_sentences = repaired;
        hooks.scrap_facts = [slot = ship.slot](const std::vector<std::uint16_t>&) {
            sim::ScrapFacts f;
            f.at_own_colony = true;
            f.officers_on.push_back(slot);
            return f;
        };
        std::string asked;
        hooks.ask = [&asked](const std::string& text, std::function<ui::Transition(bool)>) {
            asked = text;
            return ui::Transition::stay();
        };
        ui::FleetsScreen screen(std::move(view), std::move(art), hooks);
        screen.handle(press_at(ui::fleets_cell_at(0)));
        screen.handle(press_at(ui::kFleetsScrapAt));
        return asked;
    };
    CHECK(question("send %s %s of %s", true) == "send Rank Name of Ship");
    CHECK(question("send %s %s of %s", false) == "send Ship Rank Name of ");
    for (const bool repaired : {false, true}) {
        CHECK(question("without %s, %s waits", repaired) == "without Ship, Rank Name waits");
    }
}

// Classic orders the end in any case, as the original does; the Remake only where there is one.
TEST_CASE("fleets screen: a right click on a star without a relocation ends none in the Remake", "[ui][fleets]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    ui::FleetsHooks hooks;
    std::vector<std::string> orders;
    std::vector<std::string> told;
    hooks.names_unknown_star = original;
    hooks.order = [&](const sim::Command& c) {
        orders.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    hooks.box = [&](ui::FleetsHooks::Box, const std::string& text) {
        told.push_back(text);
        return ui::Transition::stay();
    };
    ui::FleetsScreen screen(order_view(), screen_art(), hooks);
    screen.handle(press_at(ui::kFleetsRelocateAt));
    REQUIRE(screen.state().mode == ui::FleetsMode::relocate);
    const render::Rect f = ui::fleets_star_field(screen.view(), 2);
    ui::InputEvent right = press_at({f.x, f.y});
    right.pos = {f.x + 2, f.y + 2};
    right.button = ui::MouseButton::right;
    screen.handle(right);
    CHECK(orders.size() == (original ? 1U : 0U));
    CHECK(told.size() == orders.size());
}

namespace {
struct Under final : ui::Screen {
    [[nodiscard]] std::string_view name() const noexcept override { return "under"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    void draw(ui::Surface& s) override { s.fill(0); }
};

void send(ui::ScreenStack& stack, ui::InputEvent::Type type, render::Point at,
          ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {at.x + 4, at.y + 4};
    e.button = button;
    stack.handle(e);
}

void click_on(ui::ScreenStack& stack, render::Point at) {
    send(stack, ui::InputEvent::Type::mouse_down, at);
    send(stack, ui::InputEvent::Type::mouse_up, at);
}
}  // namespace

TEST_CASE("fleets screen: the first star of a relocation is given back by a second click", "[ui][fleets]") {
    ui::FleetsHooks hooks;
    std::vector<std::string> orders;
    hooks.names_unknown_star = false;  // Remake
    hooks.order = [&](const sim::Command& c) {
        orders.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    hooks.relocation_start = [](int) { return sim::RelocationIssue::none; };
    hooks.relocation_goal = [](int, int, std::string&) { return sim::RelocationIssue::none; };
    auto owned = std::make_unique<ui::FleetsScreen>(order_view(), screen_art(), hooks);
    const ui::FleetsScreen& screen = *owned;
    const render::Rect a = ui::fleets_star_field(screen.view(), 1);
    const render::Rect b = ui::fleets_star_field(screen.view(), 2);
    ui::ScreenStack stack;
    stack.push(std::move(owned));
    click_on(stack, ui::kFleetsRelocateAt);
    REQUIRE(screen.state().mode == ui::FleetsMode::relocate);
    click_on(stack, {a.x - 2, a.y - 2});
    REQUIRE(screen.state().relocate_from == 1);
    click_on(stack, {a.x - 2, a.y - 2});
    CHECK(screen.state().relocate_from == -1);
    click_on(stack, {b.x - 2, b.y - 2});
    CHECK(screen.state().relocate_from == 2);
    CHECK(orders.empty());
}

TEST_CASE("fleets screen: a right button that went down first does not end the marking", "[ui][fleets]") {
    auto art = std::make_shared<ui::FleetsArt>(*screen_art());
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {60, 24};
    art->pressed.at(10) = picture;  // RETURN: without its picture it is no button
    ui::ScreenStack stack;
    stack.push(std::make_unique<Under>());
    stack.push(std::make_unique<ui::FleetsScreen>(order_view(), art, ui::FleetsHooks{}));
    using Type = ui::InputEvent::Type;
    const render::Point ground{ui::kFleetsMapBox.x + 1, ui::kFleetsMapBox.y + 160};
    send(stack, Type::mouse_down, ground, ui::MouseButton::right);
    send(stack, Type::mouse_down, ui::fleets_cell_at(0));
    send(stack, Type::mouse_up, ground, ui::MouseButton::right);
    send(stack, Type::mouse_move, ui::kFleetsReturnAt);
    send(stack, Type::mouse_up, ui::kFleetsReturnAt);
    CHECK(stack.size() == 2);
}

// docs/re/input-fields.md: the field under the pointer counts wherever the button went down, as far as measured.
TEST_CASE("fleets screen: in Classic a press that marks a ship still clicks SCRAP on release", "[ui][fleets]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    ui::FleetsHooks hooks;
    int questions = 0;
    hooks.scrap_facts = [](const std::vector<std::uint16_t>&) {
        sim::ScrapFacts f;
        f.at_own_colony = true;
        f.value = 10;
        return f;
    };
    hooks.ask = [&](const std::string&, std::function<ui::Transition(bool)>) {
        ++questions;
        return ui::Transition::stay();
    };
    auto art = std::make_shared<ui::FleetsArt>(*screen_art());
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {60, 24};
    art->pressed.at(6) = picture;  // SCRAP: without its picture it is no button
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::make_unique<ui::FleetsScreen>(order_view(), art, hooks));
    send(stack, ui::InputEvent::Type::mouse_down, ui::fleets_cell_at(0));
    send(stack, ui::InputEvent::Type::mouse_move, ui::kFleetsScrapAt);
    send(stack, ui::InputEvent::Type::mouse_up, ui::kFleetsScrapAt);
    CHECK(questions == (original ? 1 : 0));
}

TEST_CASE("fleets screen: with no range left the Remake names no distance of 0 (#2067)", "[ui][fleets]") {
    const auto art = screen_art();
    sim::FleetsView view = order_view();
    view.stars[0].black_hole = false;
    sim::MovePlan plan;
    plan.ok = false;
    plan.out_of_range = true;
    ui::FleetsTexts texts = art->texts;
    std::vector<std::string> lines(0x140, "other");
    lines[0x71] = "no range";
    lines[0xEB] = "%d parsecs";
    texts.h = std::make_shared<formats::StringTable>(formats::StringTable{.strings = lines});
    for (const bool original : {true, false}) {
        view.star_facts[0].explored = false;
        plan.range_gap = 0;
        CHECK(ui::fleets_trip_words(texts, view, 0, plan, original) == (original ? "0 parsecs" : "no range"));
        plan.range_gap = 5;
        CHECK(ui::fleets_trip_words(texts, view, 0, plan, original) == "5 parsecs");
        view.star_facts[0].explored = true;
        plan.range_gap = 0;
        CHECK(ui::fleets_trip_words(texts, view, 0, plan, original) == "other");
    }
}

// Seen in the original on 2026-12-29 (#2437): the small map at the release, also from a ship that the press has marked.
TEST_CASE("fleets screen: Classic's small map counts when the button is let go", "[ui][fleets][classic][clicks]") {
    const auto open = [](ui::ScreenStack& stack) {
        auto made = std::make_unique<ui::FleetsScreen>(order_view(), screen_art());
        const ui::FleetsScreen& s = *made;
        stack.push(std::move(made));
        return [&s] { return std::to_string(s.state().icon); };
    };
    const render::Rect foreign = ui::fleets_icon_field(order_view(), *screen_art(), 2);
    const render::Point ground{ui::kFleetsMapBox.x + 2, ui::kFleetsMapBox.y + 170};
    test::counts_at_release("fleet", open, {foreign.x + 1, foreign.y + 1}, ground);
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        std::vector<std::string> orders;
        ui::FleetsHooks hooks;
        hooks.plan = [](const std::vector<std::uint16_t>&, std::size_t) {
            return std::optional{sim::MovePlan{.ok = true, .eta = 2}};
        };
        hooks.order = [&](const sim::Command& c) {
            orders.push_back(sim::to_text(c));
            return sim::CommandResult{};
        };
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        sim::FleetsView view = order_view();
        for (auto& star : view.stars) {
            star.black_hole = false;
        }
        stack.push(std::make_unique<ui::FleetsScreen>(view, screen_art(), hooks));
        const render::Rect star = ui::fleets_star_field(view, 2);
        send(stack, ui::InputEvent::Type::mouse_down, ui::fleets_cell_at(0));
        CHECK(orders.empty());
        test::mouse_part(stack, test::MouseType::mouse_move, {star.x + 2, star.y + 2});
        test::mouse_part(stack, test::MouseType::mouse_up, {star.x + 2, star.y + 2});
        CHECK(orders.size() == (classic ? 1U : 0U));
    }
}

// By the kind of its field; not looked at (#2437).
TEST_CASE("fleets screen: Classic's bar takes a held button", "[ui][fleets][classic][clicks]") {
    sim::FleetsView view = map_view();
    view.icons = {icon(1, sim::FleetSpot::star_primary, 0)};
    view.ships.assign(1, std::vector<sim::FleetsShip>(49, ship(0, 0, 1)));
    test::bar_takes_hold("bar",
                         [&view](ui::ScreenStack& stack) {
                             auto made = std::make_unique<ui::FleetsScreen>(view, screen_art());
                             const ui::FleetsScreen& s = *made;
                             stack.push(std::move(made));
                             return [&s] { return std::to_string(s.state().first_row); };
                         },
                         {5, 475}, {ui::kFleetsBarField.x + 5, ui::kFleetsBarField.y + 200});
}
