// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scene of a finished research field and the arrival report without game data: what clicks do and how the scene
// ends (docs/re/breakthrough-scene.md). Comparison with captures: tests/app/turn_windows_data_test.cpp.
#include "openmoo2/ui/science_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "click_parts.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Made-up animations and art of the science screen.
ui::SpriteFrames frames(std::size_t count) {
    return ui::SpriteFrames(count, std::make_shared<const render::Sprite>());
}

std::shared_ptr<const ui::ScienceArt> art(std::size_t apps) {
    auto a = std::make_shared<ui::ScienceArt>();
    a->scientist = frames(35);
    a->room = frames(13);
    a->monitor = frames(15);
    a->monitor_loop = 5;
    for (std::size_t i = 0; i < apps; ++i) {
        ui::ScienceApp app;
        app.frames = frames(30);
        a->apps.push_back(std::move(app));
    }
    return a;
}

// Input events for the screen under test.
ui::InputEvent click() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    return e;
}

// Ticks until the scene ends, at most `most`; -1 = it does not.
int ticks_to_end(ui::ScienceScreen& screen, int most) {
    for (int t = 0; t < most; ++t) {
        if (screen.tick().kind != ui::Transition::Kind::stay) {
            return t;
        }
    }
    return -1;
}

}  // namespace

TEST_CASE("science scene: one application after the other, then the monitor closes", "[ui][reports]") {
    ui::ScienceScreen screen(art(2), true);
    CHECK(screen.click_sound({320, 240}) == ui::ClickSound::none);  // recorded in the original (#1402)
    // A click while the room comes up is lost.
    (void)screen.handle(click());
    CHECK(ticks_to_end(screen, 300) == -1);
    CHECK(screen.app() == 0);
    (void)screen.handle(click());
    CHECK(ticks_to_end(screen, 300) == -1);
    CHECK(screen.app() == 1);
    (void)screen.handle(click());
    const int closing = ticks_to_end(screen, 300);
    CHECK(closing > 40);  // 15 pictures of the monitor at 18.2 a second
    CHECK(closing < 60);
}

TEST_CASE("science scene: without animations the last click ends it at once", "[ui][reports]") {
    ui::ScienceScreen screen(art(1), false);
    CHECK(ticks_to_end(screen, 60) == -1);
    (void)screen.handle(click());
    const int end = ticks_to_end(screen, 60);
    CHECK(end >= 0);
    CHECK(end < 10);
}

TEST_CASE("science scene: without animations the application stands still in its 19th picture (#269)",
          "[ui][reports]") {
    auto a = std::make_shared<ui::ScienceArt>(*art(1));
    const auto dot = [](std::uint8_t colour) {
        render::Sprite s;
        s.size = {1, 1};
        s.coding = render::Sprite::Coding::raw;
        s.bytes = {colour};
        return std::make_shared<const render::Sprite>(std::move(s));
    };
    for (std::size_t f = 0; f < a->apps[0].frames.size(); ++f) {
        a->apps[0].frames[f] = dot(static_cast<std::uint8_t>(100 + f));
    }
    ui::ScienceScreen screen(a, false);
    int seen = 0;
    for (int t = 0; t < 300; ++t) {
        (void)screen.tick();
        ui::Surface surface;
        screen.draw(surface);
        if (const int c = surface.pixels().at({0, 0}); c >= 100) {
            CHECK(c == 118);
            ++seen;
        }
    }
    CHECK(seen > 200);
}

TEST_CASE("science scene: no known application, no scene", "[ui][reports]") {
    ui::ScienceScreen screen(art(0), true);
    CHECK(ticks_to_end(screen, 60) >= 0);
}

TEST_CASE("arrival report: the box of the find goes first, then the report", "[ui][reports]") {
    auto popup = std::make_shared<ui::StarSystemPopupArt>();
    ui::ArrivalReportScreen with_find(popup, std::make_shared<ui::FindBoxArt>(), nullptr);
    CHECK(with_find.handle(click()).kind == ui::Transition::Kind::stay);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(with_find.handle(escape).kind == ui::Transition::Kind::pop);
    ui::ArrivalReportScreen nothing(popup, nullptr, nullptr);
    CHECK(nothing.click_sound({320, 240}) == ui::ClickSound::none);  // recorded in the original (#1402)
    CHECK(nothing.handle(escape).kind == ui::Transition::Kind::pop);
}

// Seen in the original (2026-12-24): any left click closes the report; Escape and a right click anywhere ask about the
// planet drawn last; a find's box ignores Escape.
TEST_CASE("arrival report: every click closes it, Classic's Escape asks about the last planet (#235)",
          "[ui][reports]") {
    auto popup = std::make_shared<ui::StarSystemPopupArt>();
    const auto planet = [&popup](std::uint8_t orbit, std::uint8_t kind) {
        ui::PopupPlanet p;
        p.orbit = orbit;
        p.kind = kind;
        popup->planets.push_back(std::move(p));
    };
    planet(3, 3);
    planet(1, 3);
    planet(2, 1);  // an asteroid field has no field of its own
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    ui::InputEvent beside = click();
    beside.pos = {560, 420};
    ui::InputEvent right = beside;
    right.button = ui::MouseButton::right;
    int asked = -1;
    const auto facts = [&asked](std::uint8_t orbit) {
        asked = orbit;
        return ui::Transition::stay();
    };
    ui::ArrivalReportScreen classic(popup, nullptr, nullptr);
    classic.set_original(true);
    classic.set_planet_facts(facts);
    CHECK(classic.handle(escape).kind == ui::Transition::Kind::stay);
    CHECK(asked == -1);  // Escape does nothing after a turn (#2008)
    CHECK(classic.handle(right).kind == ui::Transition::Kind::stay);
    CHECK(asked == 1);
    CHECK(classic.handle(beside).kind == ui::Transition::Kind::pop);

    ui::ArrivalReportScreen remake(popup, nullptr, nullptr);
    remake.set_planet_facts(facts);
    asked = -1;
    CHECK(remake.handle(right).kind == ui::Transition::Kind::stay);
    CHECK(asked == -1);  // no planet under the pointer
    CHECK(remake.handle(beside).kind == ui::Transition::Kind::pop);
    CHECK(remake.handle(escape).kind == ui::Transition::Kind::pop);

    ui::ArrivalReportScreen find(popup, std::make_shared<ui::FindBoxArt>(), nullptr);
    find.set_original(true);
    CHECK(find.handle(escape).kind == ui::Transition::Kind::stay);
    CHECK(find.handle(escape).kind == ui::Transition::Kind::stay);  // still the box: no facts asked for
    CHECK(asked == -1);
    REQUIRE(find.held_buttons().size() == 1);
    CHECK(find.held_buttons().front().field.contains({0, 0}));
}

TEST_CASE("science scene: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][reports][speed]") {
    speed_test::check_screen_speed([] { return std::make_unique<ui::ScienceScreen>(art(2), true); });
}

// Seen in the original (2026-12-29, #2406): the scene goes on while the button is still held, left or right.
TEST_CASE("science scene: Classic takes the right button, too, at the press", "[ui][reports][classic]") {
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        ui::ScienceScreen screen(art(1), true);
        screen.set_remake_input(remake);
        REQUIRE(ticks_to_end(screen, 200) == -1);  // the scene stands
        ui::InputEvent right = click();
        right.button = ui::MouseButton::right;
        (void)screen.handle(right);
        CHECK((ticks_to_end(screen, 200) >= 0) == !remake);
        if (remake) {
            (void)screen.handle(click());
            CHECK(ticks_to_end(screen, 200) >= 0);
        }
    }
}

// Seen in the original on 2026-12-29 (#2406, #2437): the scene goes on while the button is still held.
TEST_CASE("science scene: a press goes on in Classic, not the release", "[ui][reports][classic][clicks]") {
    for (const auto button : {ui::MouseButton::left, ui::MouseButton::right}) {
        CAPTURE(static_cast<int>(button));
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        auto made = std::make_unique<ui::ScienceScreen>(art(2), true);
        const ui::ScienceScreen& scene = *made;
        stack.push(std::move(made));
        const auto wait = [&stack] {
            for (int t = 0; t < 300; ++t) {
                stack.tick();
            }
        };
        wait();
        REQUIRE(scene.app() == 0);
        test::mouse_part(stack, test::MouseType::mouse_down, {300, 200}, button);
        wait();
        CHECK(scene.app() == 1);
        test::mouse_part(stack, test::MouseType::mouse_up, {300, 200}, button);
        wait();
        REQUIRE_FALSE(stack.empty());
        CHECK(scene.app() == 1);
    }
}

// The box inside the report knows the mode, too (#2437).
TEST_CASE("arrival report: the notice before it closes with Classic's right button only",
          "[ui][reports][classic][clicks]") {
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        auto made =
            std::make_unique<ui::ArrivalReportScreen>(std::make_shared<ui::StarSystemPopupArt>(), nullptr, nullptr);
        made->set_original(classic);
        bool closed = false;
        auto notice = std::make_unique<ui::NoticeBoxScreen>(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
        notice->set_on_close([&closed] { closed = true; });
        made->set_first(std::move(notice));
        stack.push(std::move(made));
        test::mouse_part(stack, test::MouseType::mouse_down, {300, 200}, ui::MouseButton::right);
        CHECK_FALSE(closed);
        test::mouse_part(stack, test::MouseType::mouse_up, {300, 200}, ui::MouseButton::right);
        CHECK(closed == classic);
        CHECK(stack.size() == 1);
    }
}
