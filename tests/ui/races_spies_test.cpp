// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own spies on the race relations screen without game data (#935, docs/re/diplomacy-screen.md "Spies on
// the way"): taking, carrying and putting down, and which field a click belongs to (#970, "Click fields"). The numbers
// are those seen in the original. Pictures: races_screen_data_test.cpp.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// What the screen asked for, in words: "send FROM TO COUNT", "task EMPIRE MODE", "report EMPIRE".
struct Asked {
    std::vector<std::string> all{};
    bool refuse = false;
    std::vector<std::string> take() { return std::exchange(all, {}); }
};
using Words = std::vector<std::string>;

// Five at empire 1, none at 2, seven at 3, nine at 4, 21 at home: the save the original was tried with.
sim::RacesView with_spies() {
    sim::RacesView view;
    view.spies_home = 21;
    constexpr std::array<std::uint8_t, 4> kSpies{5, 0, 7, 9};
    for (std::uint8_t k = 0; k < 4; ++k) {
        sim::RaceRow row;
        row.empire = static_cast<std::uint8_t>(k + 1);
        row.contact = true;
        row.spies = kSpies.at(k);
        view.rows.push_back(row);
    }
    return view;
}

std::shared_ptr<const render::Sprite> picture(std::int32_t w, std::int32_t h) {
    return std::make_shared<const render::Sprite>(render::Sprite{.size = {w, h}});
}

// The screen with every handler noting what it was asked.
std::unique_ptr<ui::RacesScreen> open(sim::RacesView view, Asked& asked) {
    auto art = std::make_shared<ui::RacesArt>();
    for (auto& panel : art->mode_buttons) {
        panel = {{{picture(75, 13), nullptr}, {picture(72, 14), nullptr}, {picture(40, 13), nullptr}}};
    }
    art->who = picture(24, 24);
    auto screen = std::make_unique<ui::RacesScreen>(std::move(view), art);
    screen->set_spies_handler([&asked](std::uint8_t from, std::uint8_t to, std::uint8_t count) {
        asked.all.push_back("send " + std::to_string(from) + " " + std::to_string(to) + " " + std::to_string(count));
        return !asked.refuse;
    });
    screen->set_spy_mode_handler([&asked](std::uint8_t empire, std::uint8_t mode) {
        asked.all.push_back("task " + std::to_string(empire) + " " + std::to_string(mode));
        return !asked.refuse;
    });
    screen->set_report_handler([&asked](const sim::RaceRow& row) {
        asked.all.push_back("report " + std::to_string(row.empire));
        return ui::Transition::stay();
    });
    return screen;
}

ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y,
                     ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    e.button = button;
    return e;
}

// A click as the original sees it: the pointer is there, the button goes down and up.
ui::Transition click(ui::RacesScreen& screen, std::int32_t x, std::int32_t y) {
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, x, y));
    ui::Transition out = screen.handle(mouse(ui::InputEvent::Type::mouse_down, x, y));
    screen.handle(mouse(ui::InputEvent::Type::mouse_up, x, y));
    return out;
}

// The numbers: at home, then the rows; and how many are carried.
std::array<int, 6> numbers(const ui::RacesScreen& screen) {
    const sim::RacesView& v = screen.view();
    return {int{v.spies_home},    int{v.rows[0].spies}, int{v.rows[1].spies},
            int{v.rows[2].spies}, int{v.rows[3].spies}, screen.state().carried ? screen.state().carried->count : 0};
}

constexpr render::Rect kReport = ui::kRacesButtons[1];

}  // namespace

TEST_CASE("races screen: the rows of spies and what a click on them takes (#935)", "[ui][races]") {
    // The original's tables: icons from x 121 (left) and 333 (right), at home from 332, and its mouse fields.
    CHECK(ui::races_spy_row(0) == render::Rect{121, 98, 187, 25});
    CHECK(ui::races_spy_row(3) == render::Rect{121, 417, 187, 25});
    CHECK(ui::races_spy_row(6) == render::Rect{333, 311, 187, 25});
    CHECK(ui::races_spy_row(ui::kHomeRow) == render::Rect{332, 392, 282, 24});
    CHECK(ui::races_spy_field(0) == render::Rect{121, 92, 188, 32});
    CHECK(ui::races_spy_field(ui::kHomeRow) == render::Rect{328, 386, 286, 30});
    CHECK(ui::spy_icon_step(187, 5) == 28);
    CHECK(ui::spy_icon_step(187, 7) == 26);
    CHECK(ui::spy_icon_step(187, 63) == 2);
    CHECK(ui::spy_icon_step(282, 21) == 12);
    // The icon under the pointer and all to its right.
    const render::Rect row = ui::races_spy_row(0);
    for (const auto& [x, taken] : {std::pair{121, 5}, {148, 5}, {149, 4}, {177, 3}, {233, 1}, {260, 1}, {307, 1}}) {
        CAPTURE(x);
        CHECK(ui::spies_from(row, 5, x) == taken);
    }
    const render::Rect home = ui::races_spy_row(ui::kHomeRow);
    CHECK(ui::spies_from(home, 21, 328) == 21);  // left of the first icon, still in the field
    CHECK(ui::spies_from(home, 21, 350) == 20);
    CHECK(ui::spies_from(home, 21, 492) == 8);
    CHECK(ui::spies_from(home, 30, 492) == 10);
    CHECK(ui::spies_from(home, 0, 400) == 0);
}

TEST_CASE("races screen: spies are taken, carried and put down as in the original (#935)", "[ui][races]") {
    Asked asked;
    const auto screen = open(with_spies(), asked);
    openmoo2::test::walk_held(*screen);
    CHECK(asked.take().empty());
    CHECK(screen->pointer_cursor({0, 0}) == ui::kPointerNormal);
    // Three of the five at empire 1: they are on the pointer, but no order is given yet.
    click(*screen, 177, 108);
    CHECK(numbers(*screen) == std::array{21, 5, 0, 7, 9, 3});
    CHECK(screen->pointer_cursor({0, 0}) == ui::kPointerNone);
    CHECK(screen->drag_from({0, 0}));
    CHECK(asked.take().empty());
    click(*screen, 246, 321);
    CHECK(asked.take() == Words{"send 1 3 3"});
    CHECK(numbers(*screen) == std::array{21, 2, 0, 10, 9, 0});
    // To an empire without any, and home again.
    click(*screen, 350, 405);
    click(*screen, 226, 215);
    CHECK(asked.take() == Words{"send 0 2 20"});
    click(*screen, 124, 432);
    click(*screen, 400, 405);
    CHECK(asked.take() == Words{"send 4 0 9"});
    CHECK(numbers(*screen) == std::array{10, 2, 20, 10, 0, 0});
    // Put down where they were taken: nothing happened. A row without spies gives none.
    click(*screen, 121, 100);
    click(*screen, 300, 100);
    click(*screen, 150, 430);
    CHECK(asked.take().empty());
    CHECK(numbers(*screen) == std::array{10, 2, 20, 10, 0, 0});
}

TEST_CASE("races screen: 63 spies fit in a row, the rest stays on the pointer (#935)", "[ui][races]") {
    Asked asked;
    sim::RacesView view = with_spies();
    view.rows[2].spies = 50;
    view.rows[3].spies = 63;
    const auto screen = open(view, asked);
    click(*screen, 350, 405);
    click(*screen, 250, 325);
    CHECK(asked.take() == Words{"send 0 3 13"});
    CHECK(numbers(*screen) == std::array{8, 5, 0, 63, 63, 7});
    click(*screen, 250, 432);  // a full row takes none
    CHECK(asked.take().empty());
    CHECK(numbers(*screen) == std::array{8, 5, 0, 63, 63, 7});
    click(*screen, 230, 219);
    CHECK(asked.take() == Words{"send 0 2 7"});
    CHECK(numbers(*screen) == std::array{1, 5, 7, 63, 63, 0});
    // An order the game refuses: they are back where they were.
    asked.refuse = true;
    click(*screen, 121, 100);
    click(*screen, 230, 219);
    CHECK(asked.take() == Words{"send 1 2 5"});
    CHECK(numbers(*screen) == std::array{1, 5, 7, 63, 63, 0});
}

TEST_CASE("races screen: the spy button shows a task only when the game takes it (#1502)", "[ui][races]") {
    Asked asked;
    const auto screen = open(with_spies(), asked);
    const std::uint8_t before = screen->view().rows[0].spy_mode;
    REQUIRE(before != 1);
    asked.refuse = true;
    screen->handle(mouse(ui::InputEvent::Type::mouse_move, 200, 130));
    screen->handle(mouse(ui::InputEvent::Type::mouse_down, 200, 130));
    screen->handle(mouse(ui::InputEvent::Type::mouse_move, 201, 130));  // held: not asked again
    screen->handle(mouse(ui::InputEvent::Type::mouse_up, 201, 130));
    CHECK(asked.take() == Words{"task 1 1"});
    CHECK(screen->view().rows[0].spy_mode == before);
    asked.refuse = false;
    click(*screen, 200, 130);
    CHECK(asked.take() == Words{"task 1 1"});
    CHECK(screen->view().rows[0].spy_mode == 1);
}

TEST_CASE("races screen: carried spies go back at every click beside the rows, which does its own work (#935)",
          "[ui][races]") {
    Asked asked;
    const auto screen = open(with_spies(), asked);
    const std::array all{21, 5, 0, 7, 9, 0};
    const auto take = [&] {
        click(*screen, 492, 399);
        REQUIRE(screen->state().carried);
        REQUIRE(screen->state().carried->count == 8);
    };
    for (const render::Point beside : {render::Point{420, 180}, {60, 200}, {200, 60}, {620, 470}}) {
        CAPTURE(beside.x, beside.y);
        take();
        CHECK(click(*screen, beside.x, beside.y).kind == ui::Transition::Kind::stay);
        CHECK(numbers(*screen) == all);
        CHECK(asked.take().empty());
    }
    take();  // a task button: back, and the task is set
    click(*screen, 200, 130);
    CHECK(numbers(*screen) == all);
    CHECK(asked.take() == Words{"task 1 1"});
    take();  // a button at the bottom right: back, and it is lit
    click(*screen, kReport.x + 5, kReport.y + 5);
    CHECK(numbers(*screen) == all);
    CHECK(screen->state().mode == ui::RacesMode::report);
    click(*screen, kReport.x + 5, kReport.y + 5);
    take();  // its key does the same
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::character;
    key.character = 'r';
    screen->handle(key);
    CHECK(numbers(*screen) == all);
    CHECK(screen->state().mode == ui::RacesMode::report);
    screen->handle(key);
    take();  // the right button leaves them on the pointer
    screen->handle(mouse(ui::InputEvent::Type::mouse_down, 246, 321, ui::MouseButton::right));
    CHECK(screen->state().carried);
    // RETURN and Escape leave; nothing was ordered, so they are where they were.
    CHECK(click(*screen, 560, 440).kind == ui::Transition::Kind::pop);
    key.key = ui::Key::escape;
    CHECK(screen->handle(key).kind == ui::Transition::Kind::pop);
    CHECK(asked.take().empty());
}

TEST_CASE("races screen: whose click it is, with and without a lit button and with spies on the pointer (#970)",
          "[ui][races]") {
    Asked asked;
    sim::RacesView view = with_spies();
    view.rows[2].eliminated = true;
    for (std::uint8_t k = 5; k < 8; ++k) {
        view.rows.push_back(view.rows[0]);
        view.rows.back().empire = k;
    }
    // A point on the portrait, the mood bar, the treaty lines, the icons, a task button and the frame of the panels 0
    // and 4; the last one is the field's lower right corner.
    struct Place {
        std::int32_t x, y;
        const char* plain;    // what a click asks for without a lit button
        const char* carried;  // and with eight spies from home on the pointer
    };
    const std::vector<Place> left{{60, 90, "", ""},
                                  {105, 90, "", ""},
                                  {200, 60, "", ""},
                                  {177, 108, "", "send 0 1 8"},
                                  {200, 130, "task 1 1", "task 1 1"},
                                  {319, 137, "", ""}};
    const std::vector<Place> right{{580, 90, "", ""},
                                   {535, 90, "", ""},
                                   {330, 60, "", ""},
                                   {340, 108, "", "send 0 5 8"},
                                   {410, 130, "task 5 1", "task 5 1"},
                                   {639, 138, "", ""}};
    for (const auto& [places, empire] : {std::pair{&left, 1}, {&right, 5}}) {
        for (const Place& p : *places) {
            CAPTURE(p.x, p.y);
            const auto words = [](const char* text) { return *text == '\0' ? Words{} : Words{text}; };
            const auto screen = open(view, asked);
            click(*screen, p.x, p.y);
            CHECK(asked.take() == words(p.plain));
            CHECK(screen->state().carried.has_value() == (p.y == 108));  // only the icons are taken
            const auto carrying = open(view, asked);
            click(*carrying, 492, 399);
            click(*carrying, p.x, p.y);
            CHECK(asked.take() == words(p.carried));
            CHECK_FALSE(carrying->state().carried);
            // With a lit button the whole panel is one field: neither the icons nor the task buttons take the click.
            const auto lit = open(view, asked);
            click(*lit, kReport.x + 5, kReport.y + 5);
            CHECK(lit->pointer_cursor({p.x, p.y}) == ui::kPointerNone);
            click(*lit, p.x, p.y);
            CHECK(asked.take() == Words{"report " + std::to_string(empire)});
            CHECK_FALSE(lit->state().carried);
            CHECK(lit->state().mode == ui::RacesMode::none);
        }
    }
    // One row further there is no field: such a click only puts the button out, as on an empire that is gone.
    for (const render::Point p : {render::Point{200, 138}, {200, 48}, {200, 300}, {492, 399}, {330, 380}}) {
        CAPTURE(p.x, p.y);
        const auto lit = open(view, asked);
        click(*lit, kReport.x + 5, kReport.y + 5);
        click(*lit, p.x, p.y);
        CHECK(asked.take().empty());
        CHECK_FALSE(lit->state().carried);
        CHECK(lit->state().mode == ui::RacesMode::none);
    }
    // The mood word belongs to a field that is not there while a button is lit (x 99..113 and 522..536, 95 rows).
    const auto screen = open(view, asked);
    for (const auto& [at, panel] : {std::pair{render::Point{99, 43}, 0},
                                    {{113, 137}, 0},
                                    {{98, 100}, -1},
                                    {{114, 100}, -1},
                                    {{105, 42}, -1},
                                    {{105, 138}, -1},
                                    {{522, 43}, 4},
                                    {{536, 137}, 4},
                                    {{537, 100}, -1}}) {
        CAPTURE(at.x, at.y);
        screen->handle(mouse(ui::InputEvent::Type::mouse_move, at.x, at.y));
        CHECK(screen->state().hover == panel);
    }
    screen->handle(mouse(ui::InputEvent::Type::mouse_move, 108, 100));
    CHECK(screen->state().hover == 0);
    click(*screen, kReport.x + 5, kReport.y + 5);
    screen->handle(mouse(ui::InputEvent::Type::mouse_move, 108, 100));
    CHECK(screen->state().hover == -1);
    CHECK(screen->held_buttons().size() == 5);  // RETURN and the four, no task button
}

TEST_CASE("races screen: no two fields overlap while no button is lit (#970)", "[ui][races]") {
    Asked asked;
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {1280, 600}}) {
        sim::RacesView view = with_spies();
        for (std::uint8_t k = 5; k < 13; ++k) {
            view.rows.push_back(view.rows[0]);
            view.rows.back().empire = k;
        }
        const auto screen = open(view, asked);
        screen->set_canvas(canvas);
        const ui::RacesPlaces& places = screen->state().places;
        std::vector<render::Rect> fields;
        for (const ui::HeldButton& b : screen->held_buttons()) {
            fields.push_back(b.field);
        }
        for (std::size_t r = 0; r <= ui::kHomeRow; ++r) {
            fields.push_back(ui::races_spy_field(r, places, true));
        }
        fields.push_back(ui::races_page_button(0, places));  // it leads nowhere on the first page: not held
        for (std::size_t a = 0; a < fields.size(); ++a) {
            for (std::size_t b = a + 1; b < fields.size(); ++b) {
                const render::Rect& p = fields[a];
                const render::Rect& q = fields[b];
                CAPTURE(canvas.w, a, b, p.x, p.y, p.w, p.h, q.x, q.y, q.w, q.h);
                CHECK((p.x + p.w <= q.x || q.x + q.w <= p.x || p.y + p.h <= q.y || q.y + q.h <= p.y));
            }
        }
    }
}

TEST_CASE("races screen: carried spies cross to the next page and survive a new view (#935)", "[ui][races][empires]") {
    Asked asked;
    sim::RacesView view = with_spies();
    for (std::uint8_t k = 5; k < 13; ++k) {
        view.rows.push_back(view.rows[1]);
        view.rows.back().empire = k;
    }
    const auto screen = open(view, asked);
    std::optional<sim::RacesView> next;
    screen->set_refresh([&next] { return std::exchange(next, std::nullopt); });
    click(*screen, 121, 100);  // all five at empire 1
    REQUIRE(screen->state().carried->count == 5);
    const render::Rect on = ui::races_page_button(1);
    click(*screen, on.x + 2, on.y + 2);
    CHECK(screen->state().page == 1);
    REQUIRE(screen->state().carried);
    click(*screen, 230, 219);  // the ninth empire of the list
    CHECK(asked.take() == Words{"send 1 9 5"});
    // A new view: they stay while they are still there, else the pointer is empty.
    click(*screen, 230, 219);
    REQUIRE(screen->state().carried->from == 9);
    next = screen->view();
    screen->tick();
    CHECK(screen->state().carried);
    next = view;  // the order was taken back
    screen->tick();
    CHECK_FALSE(screen->state().carried);
    CHECK(screen->view().rows[0].spies == 5);
}

TEST_CASE("races screen: without a handler the spies are shown and stay (#935)", "[ui][races]") {
    ui::RacesScreen screen(with_spies(), std::make_shared<ui::RacesArt>());
    click(screen, 177, 108);
    CHECK_FALSE(screen.state().carried);
    ui::Surface surface;
    screen.draw(surface);
    // The frame round the third icon to the last one, in the colour that swings.
    CHECK(surface.pixels().at({177, 98}) == 255);
    CHECK(surface.pixels().at({260, 122}) == 255);
    CHECK(surface.pixels().at({261, 122}) != 255);
    CHECK(surface.palette()[255] == ui::races_pulse(0));
    // The steps the original's routine makes; the colours seen in its pictures are among them.
    CHECK(ui::races_pulse(9) == formats::Vga6{18, 31, 6});
    CHECK(ui::races_pulse(2) == formats::Vga6{26, 42, 7});
    CHECK(ui::races_pulse(6) == formats::Vga6{34, 52, 9});
    CHECK(ui::races_pulse(12) == ui::races_pulse(0));
}

TEST_CASE(
    "races screen: spies are sent, get their task and reports are asked for with keys alone in the Remake (#1441)",
    "[ui][races][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Asked asked;
        auto made = open(with_spies(), asked);
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        if (classic) {
            walk.press({Key::tab, Key::down, Key::space, Key::home});
            walk.explain();
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(asked.all.empty());
            continue;
        }
        const auto place_at = [&](render::Rect r) {
            const auto places = screen.mark_fields().places;
            const auto it = std::ranges::find_if(
                places, [&](const render::Rect& p) { return r.contains(render::Point{p.x + p.w / 2, p.y + p.h / 2}); });
            REQUIRE(it != places.end());
            return static_cast<std::size_t>(it - places.begin());
        };
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        // The third of the five spies at the first empire: it goes with the two to its right.
        walk.choose(place_at(ui::races_spy_row(0)) + 2);
        REQUIRE(screen.state().carried);
        CHECK(screen.state().carried->count == 3);
        CHECK(ui::races_spy_row(0).contains(render::Point{walk.stack.marked_place()->x, walk.stack.marked_place()->y}));
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.choose(place_at(ui::races_spy_row(1)));
        CHECK_FALSE(screen.state().carried);
        CHECK(asked.take() == Words{"send 1 2 3"});
        // A task: the first button is the first place.
        walk.choose(1);
        CHECK(asked.take() == Words{"task 1 1"});
        // A lit button makes the panels places.
        walk.letter('r');
        walk.choose(place_at(ui::races_lit_field(2)));
        CHECK(asked.take() == Words{"report 3"});
    }
}

TEST_CASE("races screen: Escape puts carried spies back first in the Remake, Classic leaves at once (#2565)",
          "[ui][races][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Asked asked;
        auto made = open(with_spies(), asked);
        auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        click(screen, 177, 108);
        walk.point({300, 200});  // taken with the mouse and carried a way
        REQUIRE(screen.carrying());
        walk.press({ui::Key::escape});
        CHECK(walk.stack.finished() == classic);
        if (!classic) {
            CHECK(numbers(screen) == std::array{21, 5, 0, 7, 9, 0});
            walk.press({ui::Key::escape});
            CHECK(walk.stack.finished());
        }
        CHECK(asked.all.empty());
    }
}

TEST_CASE("races screen: the question at the pointer has the size of the pointer (#2425)", "[ui][races][pointer]") {
    render::Sprite who{.size = {24, 24}};
    who.coding = render::Sprite::Coding::raw;
    who.bytes.assign(24 * 24, 77);
    ui::RacesArt art;
    art.who = std::make_shared<const render::Sprite>(who);
    ui::RacesState state;
    state.mode = ui::RacesMode::report;
    state.pointer = {200, 200};
    for (const int percent : {100, 200}) {
        INFO(percent);
        state.pointer_size = percent;
        ui::Surface surface;
        ui::draw_races(surface, art, with_spies(), state);
        const std::int32_t side = 24 * percent / 100;
        CHECK(surface.pixels().at({200, 200}) == 77);
        CHECK(surface.pixels().at({200 + side - 1, 200 + side - 1}) == 77);
        CHECK(surface.pixels().at({200 + side, 200 + side}) != 77);
    }
    // The stack tells the screen.
    ui::ScreenStack stack;
    auto made = std::make_unique<ui::RacesScreen>(with_spies(), std::make_shared<ui::RacesArt>(art));
    ui::RacesScreen& races = *made;
    stack.push(std::move(made));
    stack.set_pointer_size(200);
    ui::Surface drawn;
    races.draw(drawn);
    CHECK(races.state().pointer_size == 200);
    stack.set_pointer_size(300);
    races.draw_over_held(drawn);
    CHECK(races.state().pointer_size == 300);
}

// Seen in the original on 2026-12-29 (#2437): an empire with a lit button and the spies count at the release.
TEST_CASE("races screen: Classic's empires and spies count when the button is let go", "[ui][races][classic][clicks]") {
    const auto with_mode = [](bool report) {
        return [report](ui::ScreenStack& stack) {
            const auto asked = std::make_shared<Asked>();
            auto made = open(with_spies(), *asked);
            const ui::RacesScreen& s = *made;
            stack.push(std::move(made));
            if (report) {
                const render::Point at{kReport.x + 5, kReport.y + 5};
                openmoo2::test::mouse_part(stack, openmoo2::test::MouseType::mouse_down, at);
                openmoo2::test::mouse_part(stack, openmoo2::test::MouseType::mouse_up, at);
            }
            return [asked, &s] { return std::to_string(asked->all.size()) + (s.state().carried ? " carried" : ""); };
        };
    };
    openmoo2::test::counts_at_release("empire", with_mode(true), {60, 80}, {620, 460});
    openmoo2::test::counts_at_release("spies", with_mode(false), {177, 108}, {620, 460});
}
