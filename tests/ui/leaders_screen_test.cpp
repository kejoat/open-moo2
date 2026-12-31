// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders screen without game data: the page keys and tabs, the panel under the pointer and leaving the screen
// (docs/re/leaders-screen.md). Data-gated comparison with captures: leaders_screen_data_test.cpp.
#include "openmoo2/ui/leaders_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/leader_notice_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Made-up leaders of both kinds, and the screen on them.
sim::LeadersView two_leaders() {
    sim::LeadersView view;
    for (std::size_t kind = 0; kind < 2; ++kind) {
        for (std::size_t i = 0; i < 2 + kind; ++i) {
            sim::LeaderRow row;
            row.record = static_cast<std::uint8_t>(10 * kind + i);
            view.rows[kind].push_back(row);
        }
    }
    return view;
}

// Input events for the screen under test.
ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    e.button = ui::MouseButton::left;
    return e;
}

ui::LeadersScreen make_screen() {
    return ui::LeadersScreen(two_leaders(), std::make_shared<ui::LeadersArt>());
}

}  // namespace

TEST_CASE("leaders screen: opens on the colony page and the keys s and c switch the page", "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    CHECK(screen.state().page == 1);
    screen.handle(key('s'));
    CHECK(screen.state().page == 0);
    screen.handle(key('c'));
    CHECK(screen.state().page == 1);
}

TEST_CASE("leaders screen: the page shown last is kept only for who asks for it (#291)", "[ui][leaders]") {
    const auto kept = std::make_shared<std::size_t>(1);
    ui::LeadersScreen first = make_screen();
    first.keep_page(kept);
    CHECK(first.state().page == 1);
    first.handle(key('s'));
    CHECK(*kept == 0);
    ui::LeadersScreen second = make_screen();
    CHECK(second.state().page == 1);  // the Remake's way
    second.keep_page(kept);
    CHECK(second.state().page == 0);
}

TEST_CASE("leaders screen: the pointer on a panel scans it, only listed leaders have a panel", "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();  // the colony page lists three leaders
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 60));
    CHECK(screen.state().hover == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 34 + 109 * 2 + 5));
    CHECK(screen.state().hover == 2);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 34 + 109 * 3 + 5));  // the fourth panel is empty
    CHECK(screen.state().hover == -1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 400, 60));  // right of the panels
    CHECK(screen.state().hover == -1);
    screen.handle(key('s'));
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 34 + 109 * 2 + 5));  // the officer page lists two
    CHECK(screen.state().hover == -1);
}

TEST_CASE(
    "leaders screen: Escape leaves (Enter does nothing, as in the original), the tabs have mouse fields of their own",
    "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
    ui::InputEvent enter = escape;
    enter.key = ui::Key::enter;
    CHECK(screen.handle(enter).kind == ui::Transition::Kind::stay);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 155, 20));  // a little beside the ship tab's picture
    CHECK(screen.state().page == 1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 156, 11));
    CHECK(screen.state().page == 0);
}

TEST_CASE("leaders screen: drawing without pictures or fonts leaves a black screen and does not fail",
          "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    ui::Surface surface;
    screen.draw(surface);
    CHECK(surface.pixels().at({100, 100}) == 0);
}

TEST_CASE("leaders screen: the flash of the chosen star's box steps up and down every fifth pass", "[ui][leaders]") {
    ui::LeadersState s;
    CHECK(s.flash == 2);
    const auto after = [&](int passes) {
        for (int i = 0; i < passes; ++i) {
            ui::leaders_advance_flash(s);
        }
        return s.flash;
    };
    CHECK(after(4) == 2);   // nothing changes before the fifth pass
    CHECK(after(1) == 3);   // pass 5
    CHECK(after(5) == 4);   // pass 10
    CHECK(after(10) == 6);  // pass 20
    CHECK(after(5) == 5);   // pass 25: the direction turns round and the value steps back at once
    CHECK(after(20) == 1);  // pass 45
    CHECK(after(5) == 2);   // pass 50: turns again, the cycle repeats
    CHECK(s.flash_dir == 1);
    CHECK(s.flash_incr == 0);
}

TEST_CASE("leaders screen: the pointer on a star scans it, a click on a colony star shows its system and chooses it",
          "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    view.map_scale = 15;
    for (std::int32_t k = 0; k < 3; ++k) {
        sim::LeadersStar star;
        star.map.x = static_cast<std::uint16_t>(100 + 200 * k);
        star.map.y = 100;
        view.stars.push_back(star);
    }
    view.has_colony = {true, false, true};
    view.capital_star = 0;
    ui::LeadersScreen screen(view, std::make_shared<ui::LeadersArt>());
    openmoo2::test::walk_held(screen);
    CHECK(screen.state().star == 0);
    CHECK(screen.state().chosen == 0);
    CHECK(screen.state().scanned == -1);
    const auto centre = [](std::int32_t x, std::int32_t y) {
        return render::Point{306 + (x * 1000 / 15) * 10 / (0x7B890 / 318), 235 + (y * 1000 / 15) * 10 / (400000 / 169)};
    };
    const render::Point second = centre(300, 100);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, second.x, second.y));
    CHECK(screen.state().scanned == 1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 10, 10));  // the scan stays when the pointer leaves
    CHECK(screen.state().scanned == 1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, second.x, second.y));  // no colony there: nothing shown
    CHECK(screen.state().star == 0);
    const render::Point third = centre(500, 100);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, third.x, third.y));
    CHECK(screen.state().star == 2);
    CHECK(screen.state().chosen == 2);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, third.x, third.y));  // the chosen star again: not chosen
    CHECK(screen.state().star == 2);
    CHECK(screen.state().chosen == -1);
}

TEST_CASE("leaders screen: the arrows go round the stars with a colony and choose them", "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    view.stars.resize(4);
    view.has_colony = {true, false, true, false};
    view.capital_star = 0;
    ui::LeadersScreen screen(view, std::make_shared<ui::LeadersArt>());
    screen.handle(key('.'));
    CHECK(screen.state().star == 2);
    CHECK(screen.state().chosen == 2);
    screen.handle(key('.'));  // round the end
    CHECK(screen.state().star == 0);
    screen.handle(key(','));
    CHECK(screen.state().star == 2);
    screen.open_at_star(0);
    CHECK(screen.state().chosen == 0);
}

TEST_CASE("leaders screen: without a host the buttons do nothing and leaving sends no order", "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    for (const char c : {'h', 'p', 'd'}) {
        screen.handle(key(c));
        CHECK(screen.state().mode == ui::LeadersMode::none);
    }
    CHECK(screen.steps().empty());
}

TEST_CASE("leaders screen: after a rename the ship list shows the new name, page and star stay", "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    sim::FleetsShip ship;
    ship.name = "OLD";
    view.fleets.ships.push_back({ship});
    ui::LeadersScreen screen(view, std::make_shared<ui::LeadersArt>());
    screen.refresh();  // without a host nothing happens
    CHECK(screen.view().fleets.ships.at(0).at(0).name == "OLD");

    std::size_t steps = 99;
    bool possible = true;
    ui::LeadersHost host;
    host.preview = [&](const std::vector<sim::LeaderStep>& done) -> std::optional<sim::LeadersView> {
        steps = done.size();
        if (!possible) {
            return std::nullopt;
        }
        view.fleets.ships.at(0).at(0).name = "NEW";
        return view;
    };
    screen.set_host(std::move(host));
    screen.handle(key('s'));
    const auto page = screen.state().page;
    screen.show_star(3);
    screen.refresh();
    CHECK(steps == 0);
    CHECK(screen.view().fleets.ships.at(0).at(0).name == "NEW");
    CHECK(screen.state().page == page);
    CHECK(screen.state().star == 3);
    CHECK(screen.steps().empty());

    possible = false;  // the host could not build it: the list stays as it is
    screen.refresh();
    CHECK(screen.view().fleets.ships.at(0).at(0).name == "NEW");
}

TEST_CASE("leaders screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][leaders][speed]") {
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::LeadersScreen>(two_leaders(), std::make_shared<ui::LeadersArt>()); });
}

TEST_CASE(
    "leader offer after a turn: Escape and Enter do nothing before the answer, only Enter or a click closes after "
    "it",
    "[ui][leaders]") {
    // Verified in the original (2026-12-20): R rejects, H hires, Escape / Enter / space do nothing; after the
    // answer Enter closes and Escape does not.
    const auto key_of = [](ui::Key k, char c = 0) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = c;
        return e;
    };
    int answers = 0;
    bool hired = true;
    const ui::LeaderNoticeScreen level(nullptr, sim::LeaderRow{}, "", "");
    CHECK(level.click_sound({320, 240}) == ui::ClickSound::none);  // recorded in the original (#1402)
    ui::LeaderOfferScreen screen(nullptr, sim::LeaderRow{}, 1, ui::LeaderOfferMode::after_turn, 100, "", [&](bool h) {
        ++answers;
        hired = h;
    });
    openmoo2::test::walk_held(screen);
    CHECK(screen.handle(key_of(ui::Key::escape)).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(key_of(ui::Key::enter)).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(key_of(ui::Key::space)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state() == ui::LeaderOfferState::question);
    CHECK(screen.handle(key_of(ui::Key::character, 'r')).kind == ui::Transition::Kind::stay);
    CHECK(screen.state() == ui::LeaderOfferState::rejected);
    CHECK(screen.handle(key_of(ui::Key::escape)).kind == ui::Transition::Kind::stay);
    CHECK(answers == 0);
    CHECK(screen.handle(key_of(ui::Key::enter)).kind == ui::Transition::Kind::pop);
    CHECK(answers == 1);
    CHECK_FALSE(hired);
}

TEST_CASE("leader offer after a turn: in the Remake Escape closes the answer, not the question (#2834)",
          "[ui][leaders]") {
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    for (const bool remake : {true, false}) {
        for (const char letter : {'r', 'h'}) {
            CAPTURE(remake, letter);
            std::vector<bool> answers;
            ui::LeaderOfferScreen screen(nullptr, sim::LeaderRow{}, 1, ui::LeaderOfferMode::after_turn, 100, "",
                                         [&](bool hire) { answers.push_back(hire); });
            screen.set_escape_closes(remake);
            CHECK(screen.handle(escape).kind == ui::Transition::Kind::stay);
            ui::InputEvent key = escape;
            key.key = ui::Key::character;
            key.character = letter;
            CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
            CHECK(answers.empty());
            CHECK(screen.handle(escape).kind == (remake ? ui::Transition::Kind::pop : ui::Transition::Kind::stay));
            CHECK(answers == (remake ? std::vector<bool>{letter == 'h'} : std::vector<bool>{}));
        }
    }
}

TEST_CASE("leader question of the leaders screen: Escape leaves it open", "[ui][leaders]") {
    // Verified in the original (2026-12-23, #235): the question stays until HIRE or REJECT.
    int answers = 0;
    ui::LeaderOfferScreen screen(nullptr, sim::LeaderRow{}, 1, ui::LeaderOfferMode::leaders_screen, 100, "",
                                 [&](bool) { ++answers; });
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::escape;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    CHECK(answers == 0);
    e.key = ui::Key::character;
    e.character = 'r';
    CHECK(screen.handle(e).kind == ui::Transition::Kind::pop);
    CHECK(answers == 1);
}

TEST_CASE("leaders screen: it opens on a star with a colony and tells which system it shows", "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    view.has_colony = {true, false, false, true};
    view.capital_star = 1;  // the capital is lost: the next star with a colony, round the end of the list
    CHECK(ui::leaders_initial_state(view).star == 3);
    CHECK(ui::leaders_initial_state(view).chosen == 3);
    view.has_colony = {true, false, false, false};
    CHECK(ui::leaders_initial_state(view).star == 0);
    view.has_colony = {true, false, false, true};
    view.capital_star = 0;
    ui::LeadersScreen screen(view, std::make_shared<ui::LeadersArt>());
    std::vector<std::int16_t> shown;
    screen.open_at_star(2);
    CHECK(screen.state().star == 2);
    CHECK(screen.state().chosen == -1);  // no colony there: nobody can be sent
    ui::LeadersHost host;
    host.star_shown = [&shown](std::int16_t star) { shown.push_back(star); };
    screen.set_host(std::move(host));
    CHECK(shown == std::vector<std::int16_t>{2});
    screen.open_at_star(3);
    CHECK(screen.state().chosen == 3);
}

// Seen in the original (2026-12-24): the text of the last scanned body stays when the pointer goes elsewhere.
TEST_CASE("leaders screen: what was scanned in the system display stays until something else is (#235)",
          "[ui][leaders]") {
    auto art = std::make_shared<ui::LeadersArt>();
    auto system = std::make_shared<ui::StarSystemPopupArt>();
    system->layout = ui::PopupLayout::leaders;
    ui::PopupPlanet planet;
    planet.corner = {60, 100};
    planet.dim = 22;
    system->planets.push_back(planet);
    ui::PopupPlanet belt;
    belt.kind = 1;
    belt.orbit = 2;
    system->planets.push_back(belt);
    art->systems[3] = system;
    ui::LeadersScreen screen(two_leaders(), art);
    screen.show_star(3);
    using Type = ui::InputEvent::Type;
    const auto scanned = [&screen] { return screen.state().system_hover.planet; };
    CHECK_FALSE(scanned());
    const std::int32_t x = ui::kLeadersSystemOrigin.x + 70;
    const std::int32_t y = ui::kLeadersSystemOrigin.y + 110;
    (void)screen.handle(mouse(Type::mouse_move, x, y));
    CHECK(scanned() == 0);
    (void)screen.handle(mouse(Type::mouse_move, 330, 440));
    CHECK(scanned() == 0);
    (void)screen.handle(mouse(Type::mouse_move, 562, 107));  // on the belt's picture
    CHECK(scanned() == 1);
    (void)screen.handle(mouse(Type::mouse_move, x, y));
    screen.set_original(true);
    (void)screen.handle(mouse(Type::mouse_move, 562, 107));  // Classic looks for the belt elsewhere
    CHECK(scanned() == 0);
    (void)screen.handle(mouse(Type::mouse_move, 570, 152));
    CHECK(scanned() == 1);
}

// Seen in the original (2026-12-24): a system is drawn once without its planets after it was loaded.
TEST_CASE("leaders screen: only Classic shows another star without planets for one pass (#235)", "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    view.stars.resize(4);
    view.has_colony = {true, false, false, true};
    view.capital_star = 0;
    for (const bool classic : {false, true}) {
        ui::LeadersScreen screen(view, std::make_shared<ui::LeadersArt>());
        screen.set_original(classic);
        screen.end_first_pass();
        (void)screen.handle(key('.'));
        CHECK(screen.state().star == 3);
        CHECK(screen.state().first_pass == classic);
        for (int k = 0; k < 60; ++k) {
            (void)screen.tick();
        }
        CHECK_FALSE(screen.state().first_pass);
    }
}

// The star box's system without an own colony is only looked at, also after a look at the other page (#696).
TEST_CASE("leaders screen: a star without an own colony is not chosen by turning the pages", "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    view.has_colony = {true, false, false, true};
    view.capital_star = 0;
    ui::LeadersScreen screen(view, std::make_shared<ui::LeadersArt>());
    screen.open_at_star(2);
    REQUIRE(screen.state().chosen == -1);
    screen.handle(key('s'));
    screen.handle(key('c'));
    CHECK(screen.state().star == 2);
    CHECK(screen.state().chosen == -1);
    screen.open_at_star(3);
    screen.handle(key('s'));
    screen.handle(key('c'));
    CHECK(screen.state().chosen == 3);
}

TEST_CASE("leaders screen: a star of the small map takes the pointer on 12 x 13 pixels, a fleet's icon lies over it",
          "[ui][leaders]") {
    sim::LeadersView view = two_leaders();
    view.map_scale = 15;
    view.fleets.map_scale = 15;
    for (std::int32_t k = 0; k < 2; ++k) {
        sim::LeadersStar star;
        star.map.x = static_cast<std::uint16_t>(100 + 200 * k);
        star.map.y = 100;
        view.stars.push_back(star);
        view.fleets.stars.push_back(star.map);
    }
    view.has_colony = {true, true};
    view.capital_star = 0;
    sim::FleetSight fleet;
    fleet.spot = sim::FleetSpot::star_primary;
    fleet.star = 1;
    view.fleets.icons = {fleet};
    view.fleets.ships.resize(1);
    auto fleets = std::make_shared<ui::FleetsArt>();
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {11, 10};
    for (auto& frames : fleets->small_icons) {
        frames[0] = picture;
    }
    auto art = std::make_shared<ui::LeadersArt>();
    art->fleets = fleets;
    ui::LeadersScreen screen(view, art);
    openmoo2::test::walk_held(screen);
    // Read from the original's table: the field of a star at (445, 269) is x 439..450, y 263..275.
    const render::Point star = ui::leaders_star_at(view, 1, ui::LeadersLayout{});
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, star.x - 6, star.y + 6));
    CHECK(screen.state().scanned == 1);
    // The icon of the fleet covers a corner of the field: there the line under the map tells the fleet, on both pages.
    const render::Point icon = ui::fleets_icon_at(view.fleets, *fleets, 0, ui::kLeaderFleetMap);
    const render::Point over{icon.x + 1, icon.y + 8};
    REQUIRE(render::Rect{star.x - 6, star.y - 6, 12, 13}.contains(over));
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, over.x, over.y));
    CHECK(screen.state().scanned == -1);
    CHECK(screen.state().scanned_icon == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, over.x, over.y));  // the colony page only names it
    CHECK(screen.state().star == 0);
    CHECK(screen.state().chosen == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, star.x - 6, star.y + 6));
    CHECK(screen.state().star == 1);
    CHECK(screen.state().scanned == 1);
    CHECK(screen.state().scanned_icon == -1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, over.x, over.y));
    screen.handle(key('s'));  // another page forgets what was scanned
    CHECK(screen.state().scanned_icon == -1);
}

TEST_CASE("leaders screen: pages and stars with keys alone in the Remake (#1441)", "[ui][leaders][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        sim::LeadersView view = two_leaders();
        view.map_scale = 15;
        for (std::int32_t k = 0; k < 3; ++k) {
            sim::LeadersStar star;
            star.map.x = static_cast<std::uint16_t>(100 + 200 * k);
            star.map.y = 100;
            view.stars.push_back(star);
        }
        view.has_colony = {true, false, true};
        view.capital_star = 0;
        auto made = std::make_unique<ui::LeadersScreen>(view, std::make_shared<ui::LeadersArt>());
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        const auto fields = screen.mark_fields();
        if (classic) {
            walk.press({Key::tab, Key::down, Key::space, Key::home});
            walk.explain();
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(screen.state().star == 0);
            CHECK(screen.state().page == 1);
            continue;
        }
        CHECK(openmoo2::test::arrows_reach_all(fields));
        // The stars with an own colony, by their list: here only the second one is another star.
        for (std::size_t p = 0; p < fields.places.size() && screen.state().star != 2; ++p) {
            if (fields.names[p] >= 0) {
                walk.choose(p);
            }
        }
        CHECK(screen.state().star == 2);
        CHECK(screen.state().chosen == 2);
        // The tab of the ship officers.
        for (std::size_t p = 0; p < fields.places.size() && screen.state().page == 1; ++p) {
            if (fields.names[p] < 0 && fields.places[p].y < 40) {
                walk.choose(p);
            }
        }
        CHECK(screen.state().page == 0);
        CHECK(walk.stack.marked_place());
    }
}

TEST_CASE("lost press: leaders screen (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::LeadersScreen>(
        [] { return std::make_unique<ui::LeadersScreen>(two_leaders(), std::make_shared<ui::LeadersArt>()); });
}

// Seen in the original (2026-12-27, #1560): Enter clicks the button under the pointer; the answered offer closes with a
// click, Enter, N and Y.
TEST_CASE("leader offer: Classic's keys", "[ui][leaders][classic]") {
    using ui::Key;
    for (const char close : {'n', 'y'}) {
        int answers = 0;
        auto made = std::make_unique<ui::LeaderOfferScreen>(
            nullptr, sim::LeaderRow{}, 1, ui::LeaderOfferMode::after_turn, 100, "", [&](bool) { ++answers; });
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), true);
        walk.point({300, 100});
        walk.press_quickly(Key::enter);  // beside the buttons
        walk.press_quickly(Key::escape);
        CHECK(screen.state() == ui::LeaderOfferState::question);
        walk.point({420, 346});  // HIRE
        walk.press_quickly(Key::enter);
        CHECK(screen.state() == ui::LeaderOfferState::hired);
        walk.letter('x');
        walk.press_quickly(Key::escape);
        walk.press_quickly(Key::space);
        CHECK(answers == 0);
        walk.letter(close);
        CHECK(answers == 1);
        CHECK(walk.stack.finished());
    }
}

// Seen in the original (2026-12-29, #2349): from Average on the box after a turn closes with HIRE or REJECT, on Tutor
// and Easy it stays with the answer until a click. The Remake always shows the answer.
TEST_CASE("leader offer: Classic closes the box with the answer from Average on", "[ui][leaders][classic]") {
    CHECK(ui::leader_answer_stays(true, 0));
    CHECK(ui::leader_answer_stays(true, 1));
    for (int difficulty = 2; difficulty <= 4; ++difficulty) {
        CHECK_FALSE(ui::leader_answer_stays(true, difficulty));
        CHECK(ui::leader_answer_stays(false, difficulty));
    }
    for (const bool stays : {true, false}) {
        for (const auto& [at, hires] : {std::pair{render::Point{400, 345}, true}, {render::Point{257, 346}, false}}) {
            CAPTURE(stays, hires);
            std::vector<bool> answers;
            ui::LeaderOfferScreen screen(nullptr, sim::LeaderRow{}, 1, ui::LeaderOfferMode::after_turn, 100, "",
                                         [&](bool hire) { answers.push_back(hire); });
            screen.set_shows_answer(stays);
            ui::InputEvent click;
            click.type = ui::InputEvent::Type::mouse_down;
            click.pos = at;
            CHECK(screen.handle(click).kind == (stays ? ui::Transition::Kind::stay : ui::Transition::Kind::pop));
            if (stays) {
                CHECK(answers.empty());
                CHECK(screen.handle(click).kind == ui::Transition::Kind::pop);
            }
            CHECK(answers == std::vector<bool>{hires});
        }
    }
}
