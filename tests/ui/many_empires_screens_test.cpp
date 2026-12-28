// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Race relations, council and information screen with more empires than the original has places for (#631,
// docs/design/more-empires.md section 4.4): pages of seven, rounds of six voters, names and pages of the statistics.
// Up to eight empires nothing of it shows.
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"

using namespace openmoo2;

namespace {

using Type = ui::InputEvent::Type;

ui::InputEvent press(render::Point at) {
    ui::InputEvent e;
    e.type = Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}
ui::InputEvent press(const render::Rect& r) {
    return press(render::Point{r.x + r.w / 2, r.y + r.h / 2});
}
ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.type = Type::key_down;
    e.key = k;
    return e;
}
ui::InputEvent wheel(int rows) {
    ui::InputEvent e;
    e.type = Type::mouse_wheel;
    e.wheel = rows;
    return e;
}

// The empires 1 .. n, all met.
sim::RacesView others(std::size_t n) {
    sim::RacesView view;
    for (std::size_t k = 0; k < n; ++k) {
        sim::RaceRow row;
        row.empire = static_cast<std::uint8_t>(k + 1);
        row.contact = true;
        view.rows.push_back(row);
    }
    return view;
}

// `voters` empires vote beside the candidates 0 and 1; the human is empire 2, who sits among them.
sim::CouncilView meeting(int voters, int human) {
    sim::CouncilView v;
    v.candidate = {0, 1};
    v.candidate_votes = {5, 3};
    v.human = human;
    for (int k = 0; k < voters; ++k) {
        v.voters.push_back({.empire = 2 + k, .votes = 1, .vote = 1});
    }
    return v;
}

std::shared_ptr<const render::Sprite> picture(std::int32_t w, std::int32_t h) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    return s;
}

// The information screen with that many empires in both lists.
ui::InfoScreen information(ui::InfoPage page, std::size_t empires) {
    sim::InfoView view;
    view.page = static_cast<std::size_t>(page);
    view.graphs = {true, false, false, false};
    view.graph_empires.resize(empires);
    view.stat_empires.resize(empires);
    auto art = std::make_shared<ui::InfoArt>();
    art->more_button = {picture(56, 18), picture(56, 18)};
    return ui::InfoScreen(std::move(view), std::move(art));
}

}  // namespace

TEST_CASE("many empires: race relations have pages of seven only when more are listed", "[ui][races][empires]") {
    CHECK(ui::races_pages(0) == 1);
    CHECK(ui::races_pages(7) == 1);
    CHECK(ui::races_pages(8) == 2);
    CHECK(ui::races_pages(12) == 2);
    // Up to eight empires no key, no wheel and no click on the plate turns anything.
    ui::RacesScreen eight(others(7), std::make_shared<ui::RacesArt>());
    const std::size_t buttons = eight.held_buttons().size();
    for (const ui::InputEvent& e : {key(ui::Key::page_down), key(ui::Key::right), wheel(-1),
                                    press(ui::races_page_button(1)), press(ui::races_page_button(0))}) {
        eight.handle(e);
        CHECK(eight.state().page == 0);
    }
    CHECK(eight.help().own.empty());
    ui::RacesScreen many(others(12), std::make_shared<ui::RacesArt>());
    CHECK(many.held_buttons().size() == buttons + 1);  // back leads nowhere on the first page
    CHECK(many.help().own.size() == 1);
}

TEST_CASE("many empires: every way to turn the page of the race relations", "[ui][races][empires]") {
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {1280, 600}}) {
        ui::RacesScreen screen(others(12), std::make_shared<ui::RacesArt>());
        screen.set_canvas(canvas);
        openmoo2::test::walk_held(screen);
        const ui::RacesPlaces& places = screen.state().places;
        for (const auto& [on, back] :
             {std::pair{key(ui::Key::page_down), key(ui::Key::page_up)},
              std::pair{key(ui::Key::right), key(ui::Key::left)}, std::pair{wheel(-1), wheel(1)},
              std::pair{press(ui::races_page_button(1, places)), press(ui::races_page_button(0, places))}}) {
            screen.handle(on);
            CHECK(screen.state().page == 1);
            screen.handle(on);  // the last one
            CHECK(screen.state().page == 1);
            screen.handle(back);
            CHECK(screen.state().page == 0);
            screen.handle(back);
            CHECK(screen.state().page == 0);
        }
        // The buttons stand on the plate between the values and the four buttons.
        const render::Rect first = ui::races_page_button(0, places);
        const render::Rect last = ui::races_page_button(1, places);
        CHECK(first.x > ui::kRacesButtons[0].x + places.buttons_x() - 4);
        CHECK(first.x + first.w < last.x);
        CHECK(last.x + last.w < canvas.w - 18);
        CHECK(last.y + last.h < ui::kRacesButtons[0].y + places.down());
    }
}

TEST_CASE("many empires: a chosen action and the spies reach the empires of the second page", "[ui][races][empires]") {
    auto art = std::make_shared<ui::RacesArt>();
    for (auto& panel : art->mode_buttons) {
        panel = {{{picture(75, 13), nullptr}, {picture(72, 14), nullptr}, {picture(40, 13), nullptr}}};
    }
    ui::RacesScreen screen(others(12), art);
    std::vector<int> picked;
    screen.set_report_handler([&](const sim::RaceRow& row) {
        picked.push_back(row.empire);
        return ui::Transition::stay();
    });
    std::pair<int, int> spies{-1, -1};
    screen.set_spy_mode_handler([&](std::uint8_t empire, std::uint8_t mode) {
        spies = {int{empire}, int{mode}};
        return true;
    });
    screen.handle(press(ui::kRacesButtons[1]));
    screen.handle(key(ui::Key::page_down));
    REQUIRE(screen.state().mode == ui::RacesMode::report);  // it stays chosen
    screen.handle(press(ui::races_portrait_rect(6)));       // an empty panel: the button goes out, as in the original
    CHECK(picked.empty());
    CHECK(screen.state().mode == ui::RacesMode::none);
    screen.handle(press(ui::kRacesButtons[1]));
    screen.handle(press(ui::races_portrait_rect(4)));
    CHECK(picked == std::vector<int>{12});
    screen.handle(press(render::Point{130, 130}));
    CHECK(spies == std::pair{8, 0});
    // Fewer empires than before: the page still exists.
    screen.set_refresh(
        [sent = false]() mutable { return std::exchange(sent, true) ? std::nullopt : std::optional{others(7)}; });
    screen.tick();
    CHECK(screen.state().page == 0);
}

TEST_CASE("many empires: the council votes in rounds of six, the human in the last", "[ui][council][empires]") {
    CHECK(ui::council_rounds(meeting(0, 0)) == 1);
    CHECK(ui::council_rounds(meeting(6, 0)) == 1);
    CHECK(ui::council_rounds(meeting(7, 0)) == 2);
    CHECK(ui::council_rounds(meeting(11, 0)) == 2);
    for (const int voters : {6, 11}) {
        const sim::CouncilView view = meeting(voters, 0);  // the human is a candidate
        auto art = std::make_shared<ui::CouncilArt>();
        art->text.assign(0x1C - 0x0B + 1, "x");
        art->ceremony_text.assign(ui::kCeremonyMessages, "c");
        sim::CouncilOutcome win;
        win.winner = 0;
        win.ceremony.assign(static_cast<std::size_t>(voters) + 1, 0);
        ui::CouncilScreen screen(view, art, [win](int) { return win; }, [](int, int) { return ui::Transition::pop(); });
        screen.set_remake(true);
        const auto round = [&] { return ui::council_round(view, screen.state()); };
        CHECK(round() == 0);
        screen.handle(key(ui::Key::enter));
        CHECK(round() == 0);
        const std::size_t last = voters > 6 ? 1 : 0;
        for (int k = 0; k < voters; ++k) {
            screen.handle(key(ui::Key::enter));
            REQUIRE(screen.state().stage == ui::CouncilStage::ai_vote);
            CHECK(screen.state().steps.at(screen.state().step).empire == 2 + k);  // all in the original's order
            CHECK(round() == (k < 6 ? 0U : 1U));
        }
        screen.handle(key(ui::Key::enter));  // the other candidate, then the human, the count, the answer
        CHECK(round() == last);
        for (int k = 0; k < 4; ++k) {
            screen.handle(key(ui::Key::enter));
            CHECK(round() == last);
        }
        REQUIRE(screen.state().stage == ui::CouncilStage::answer_menu);
        ui::InputEvent accept = key(ui::Key::character);  // Enter refuses here (#1970)
        accept.character = '1';
        screen.handle(accept);
        for (int figure = 0; figure <= voters; ++figure) {
            REQUIRE(screen.state().stage == ui::CouncilStage::ceremony);
            CHECK(screen.state().ceremony_step == static_cast<std::size_t>(figure));
            CHECK(round() == (figure <= 6 ? 0U : 1U));
            CHECK((screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop) == (figure == voters));
        }
    }
}

TEST_CASE("many empires: a click or a key lights one curve of the graph", "[ui][info][empires]") {
    ui::InfoScreen eight = information(ui::InfoPage::history, 8);
    eight.handle(press(render::Point{250, 70}));
    eight.handle(key(ui::Key::right));
    ui::InputEvent move = press(render::Point{250, 70});
    move.type = Type::mouse_move;
    eight.handle(move);
    CHECK(eight.state().lit == -1);  // up to eight empires the page is the original's
    CHECK(eight.state().pointed == -1);
    ui::InfoScreen nine = information(ui::InfoPage::history, 9);
    nine.handle(move);
    CHECK(nine.state().pointed == 0);
    CHECK(nine.state().lit == -1);
    for (const std::size_t empires : {std::size_t{9}, std::size_t{10}, std::size_t{13}}) {
        for (const std::int32_t width : {640, 854, 1280}) {
            CAPTURE(empires, width);
            ui::InfoScreen screen = information(ui::InfoPage::history, empires);
            screen.set_canvas_width(width);
            openmoo2::test::walk_held(screen);
            // Every name can be hit on the plate, each in a place of its own.
            std::set<int> hit;
            for (std::int32_t y = 62; y < 122; y += 5) {
                for (std::int32_t x = 220; x < width - 30; x += 5) {
                    screen.handle(press(render::Point{x, y}));
                    if (screen.state().lit >= 0) {
                        hit.insert(screen.state().lit);
                        const int lit = screen.state().lit;
                        screen.handle(press(render::Point{x, y}));  // once more: all alike again
                        CHECK(screen.state().lit == -1);
                        CHECK(lit < static_cast<int>(empires));
                    }
                }
            }
            CHECK(hit.size() == empires);
            for (int k = 0; k < static_cast<int>(empires); ++k) {
                screen.handle(key(ui::Key::right));
                CHECK(screen.state().lit == k);
            }
            screen.handle(key(ui::Key::right));
            CHECK(screen.state().lit == -1);
            screen.handle(key(ui::Key::left));
            CHECK(screen.state().lit == static_cast<int>(empires) - 1);
        }
    }
}

TEST_CASE("many empires: the race statistics go through all pages", "[ui][info][empires]") {
    ui::InfoScreen eight = information(ui::InfoPage::races, 8);
    eight.handle(key(ui::Key::page_down));
    eight.handle(wheel(-1));
    CHECK(eight.state().race_page == 0);  // as in the original only the button turns
    ui::InfoScreen screen = information(ui::InfoPage::races, 13);
    openmoo2::test::walk_held(screen);
    for (const std::size_t page : {1U, 2U, 3U, 0U}) {  // four cards on each
        screen.handle(press(render::Point{410, 438}));
        CHECK(screen.state().race_page == page);
    }
    screen.handle(key(ui::Key::page_up));
    CHECK(screen.state().race_page == 3);
    screen.handle(wheel(-1));
    CHECK(screen.state().race_page == 0);
    screen.set_canvas_width(1280);
    screen.handle(key(ui::Key::page_down));
    CHECK(screen.state().race_page == 1);  // eight on each
    screen.handle(key(ui::Key::page_down));
    CHECK(screen.state().race_page == 0);
}
