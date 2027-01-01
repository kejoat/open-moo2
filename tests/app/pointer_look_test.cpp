// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the window is told to show at the pointer (#2426, #2440): the kind, the movements and when they begin and end.
#include "../../src/app/src/pointer_look.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"

using namespace openmoo2;
using std::chrono::milliseconds;
using ui::PointerShape;

namespace {

constexpr auto kNormal = static_cast<std::size_t>(PointerShape::normal);
constexpr auto kAttack = static_cast<std::size_t>(PointerShape::attack);
constexpr auto kScan = static_cast<std::size_t>(PointerShape::scan);
constexpr auto kWaiting = static_cast<std::size_t>(PointerShape::waiting);
constexpr int kTarget = 12, kScanShip = 13, kScanNothing = 14, kClock = 15;  // a battle's numbers

struct Look {
    app::PointerLook look;
    ui::PointerSetPtr looks = ui::built_in_pointers(0);
    ui::Surface surface;
    bool moves = true;
    int percent = 100;

    std::optional<app::PointerLook::News> at(int ms, int number, bool battle = false) {
        return look.follow({.looks = looks,
                            .number = number,
                            .battle = battle,
                            .hot = battle && number != 1 ? 12 : 0,
                            .moves = moves,
                            .rows = 480,
                            .rows_shown = 960,
                            .percent = percent,
                            .surface = &surface},
                           milliseconds{ms});
    }
};

}  // namespace

TEST_CASE("pointer look: something new only when there is something new (#2426)", "[app][pointer]") {
    Look l;
    const auto first = l.at(0, 1);
    REQUIRE(first);
    CHECK(first->then.film == l.looks->shapes[kNormal].idle);
    CHECK(first->then.side == 48);  // 24 dots of the game's picture (#2981)
    CHECK_FALSE(first->once.film);
    CHECK(first->since == milliseconds{0});
    CHECK_FALSE(l.at(16, 1));
    CHECK_FALSE(l.at(5000, 1));
    const auto target = l.at(5016, kTarget, true);
    REQUIRE(target);
    CHECK(target->then.film == l.looks->shapes[kAttack].idle);
    CHECK(target->since == milliseconds{0});
    // Over a ship the scanner runs faster.
    CHECK(l.at(5100, kScanNothing, true)->then.film == l.looks->shapes[kScan].idle);
    CHECK(l.at(5200, kScanShip, true)->then.film == l.looks->shapes[kScan].over);
    // Another size goes on where the film is.
    l.percent = 200;
    const auto larger = l.at(5300, kScanShip, true);
    REQUIRE(larger);
    CHECK(larger->then.side == 96);
    CHECK(larger->since == milliseconds{100});
    // Another kind of pointer was shown meanwhile: everything anew.
    CHECK(l.look.leave());
    CHECK_FALSE(l.look.leave());
    CHECK(l.at(5400, kScanShip, true));
}

TEST_CASE("pointer look: a click plays once and changes nothing else (#2440)", "[app][pointer]") {
    Look l;
    REQUIRE(l.at(0, 1));
    l.look.press(ui::MouseButton::left);
    const auto pressed = l.at(1000, 1);
    REQUIRE(pressed);
    CHECK(pressed->once.film == l.looks->shapes[kNormal].click);
    CHECK(pressed->then.film == l.looks->shapes[kNormal].idle);
    CHECK(pressed->once.film->hot == pressed->then.film->hot);
    CHECK(pressed->since == milliseconds{0});
    CHECK_FALSE(l.at(1016, 1));  // the window plays it by itself
    // A second click in the middle begins it again; a right one presses as well.
    l.look.press(ui::MouseButton::right);
    const auto again = l.at(1100, 1);
    REQUIRE(again);
    CHECK(again->once.film);
    CHECK(again->since == milliseconds{0});
    const int length = static_cast<int>(again->once.film->length().count());
    CHECK_FALSE(l.at(1100 + length, 1));  // over: nothing to tell
    // The middle button is no click, and a click on another kind that begins in the same round is not shown.
    l.look.press(ui::MouseButton::middle);
    CHECK_FALSE(l.at(3000, 1));
    l.look.press(ui::MouseButton::left);
    const auto other = l.at(3100, 2);
    REQUIRE(other);
    CHECK_FALSE(other->once.film);
}

// The battle's pointer is the clock from the picture after a shot on: the effect goes on to its end over the wait, and
// everything else that the pointer has to say comes at once.
TEST_CASE("pointer look: a shot is seen although the wait begins (#2440)", "[app][pointer]") {
    Look l;
    REQUIRE(l.at(0, kTarget, true));
    l.look.press(ui::MouseButton::right);  // turns the ship, no shot
    CHECK_FALSE(l.at(10, kTarget, true));
    l.look.press(ui::MouseButton::left);
    const auto shot = l.at(100, kClock, true);
    REQUIRE(shot);
    CHECK(shot->once.film == l.looks->shapes[kAttack].click);
    CHECK(shot->then.film == l.looks->shapes[kWaiting].idle);
    CHECK_FALSE(l.at(116, kClock + 1, true));  // the four pictures of the original's clock are one film here
    SECTION("the wait lasts") {
        CHECK_FALSE(l.at(5000, kClock, true));
        CHECK(l.at(5100, kTarget, true)->then.film == l.looks->shapes[kAttack].idle);
    }
    SECTION("the wait is over before the effect") {
        const auto next = l.at(200, 2, true);
        REQUIRE(next);
        CHECK_FALSE(next->once.film);
        CHECK(next->since == milliseconds{0});
    }
    SECTION("the same target again") {
        const auto next = l.at(200, kTarget, true);
        REQUIRE(next);
        CHECK(next->once.film == l.looks->shapes[kAttack].click);
        CHECK(next->since == milliseconds{100});  // it goes on
        CHECK(next->then.film == l.looks->shapes[kAttack].idle);
    }
}

TEST_CASE("pointer look: turning movement off stops a click at once", "[app][pointer]") {
    for (const bool wait : {false, true}) {
        Look l;
        REQUIRE(l.at(0, 1));
        l.look.press(ui::MouseButton::left);
        const auto click = l.at(10, 1);
        REQUIRE(click);
        REQUIRE(click->once.film);
        REQUIRE(click->once.film->length() > milliseconds{1});
        l.moves = false;
        const auto still = l.at(11, wait ? 7 : 1);
        REQUIRE(still);
        CHECK_FALSE(still->once.film);
        REQUIRE(still->then.film);
        CHECK(still->then.film->pictures.size() == 1);
    }
}

TEST_CASE("pointer look: switched off, every pointer stands still (#2440)", "[app][pointer]") {
    Look l;
    l.moves = false;
    for (const auto& [number, battle] :
         {std::pair{1, false}, {7, false}, {kTarget, true}, {kScanShip, true}, {3, true}}) {
        INFO(number);
        const auto news = l.at(0, number, battle);
        REQUIRE(news);
        CHECK(news->then.film->pictures.size() == 1);
        l.look.press(ui::MouseButton::left);
        CHECK_FALSE(l.at(50, number, battle));
    }
    l.moves = true;  // from the settings, while it is shown
    CHECK(l.at(100, 3, true)->then.film->pictures.size() > 1);
}

TEST_CASE("pointer look: what a set does not have is the original's (#2426)", "[app][pointer]") {
    Look l;
    const auto images = std::make_shared<formats::PaletteEntry>();
    images->cursors[16][0] = 5;  // number 17, a question
    images->cursors[11][0] = 5;  // number 12
    l.surface.set_pointer_images(images);
    const auto question = l.at(0, 17);
    REQUIRE(question);
    CHECK(question->then.film->dots == 24);
    CHECK(question->then.side == 48);  // a word: as large as the game's other letters (#2818)
    CHECK(question->then.film->hot == render::Point{0, 0});
    CHECK_FALSE(l.at(16, 17));
    l.percent = 50;
    CHECK_FALSE(l.at(20, 17));
    l.percent = 200;
    CHECK(l.at(24, 17)->then.side == 96);
    l.percent = 100;
    // The original shows no pointer where something else hangs there.
    CHECK_FALSE(l.at(32, 20)->then.film);
    CHECK_FALSE(l.at(48, 20));
    CHECK_FALSE(l.at(64, 0));
    // The player's own set with one kind only: in a battle the original's middle clicks, at the place of the mouse.
    auto own = std::make_shared<ui::PointerSet>();
    own->shapes[kNormal] = l.looks->shapes[kNormal];
    l.looks = own;
    const auto target = l.at(80, kTarget, true);
    REQUIRE(target);
    CHECK(target->then.film->hot == render::Point{12, 12});
    l.look.press(ui::MouseButton::left);
    CHECK_FALSE(l.at(96, kTarget, true));
    // Without the original's pictures, before a screen has set them.
    l.surface.set_pointer_images(nullptr);
    CHECK_FALSE(l.at(112, kTarget, true)->then.film);
}

TEST_CASE("pointer look: a hint begins below the pointer, a test picture shows it (#2426)", "[app][pointer]") {
    Look l;
    CHECK(l.look.rows_below(480, 960) == 0);
    REQUIRE(l.at(0, kTarget, true));
    CHECK(l.look.rows_below(480, 960) >= 10);
    CHECK(l.look.rows_below(480, 960) <= 12);
    render::Rgba32Image picture{{100, 100}, std::vector<std::uint8_t>(100 * 100 * 4, 7)};
    const std::vector<std::uint8_t> before = picture.bytes;
    l.look.lay_over(picture, {50, 50}, 960, 480, milliseconds{0});  // in the game's own dots
    CHECK(picture.bytes != before);
    // Nothing lies outside its square of 24 dots around the place that clicks.
    for (std::int32_t y = 0; y < 100; ++y) {
        for (std::int32_t x = 0; x < 100; ++x) {
            if (x < 37 || x > 62 || y < 37 || y > 62) {
                REQUIRE(picture.bytes[static_cast<std::size_t>(y * 100 + x) * 4] == 7);
            }
        }
    }
}

TEST_CASE("pointer look: the people of the player, once a game has started (#2426)", "[app][pointer]") {
    app::Session session;
    CHECK_FALSE(app::played_race(session));
    auto game = std::make_shared<save::SaveFile>();
    game->players.resize(2);
    game->players[0].raw[0x25] = 4;
    game->players[1].raw[0x25] = 12;
    session.save = game;
    CHECK_FALSE(app::played_race(session));  // a game that was left still lies there
    session.in_game = true;
    CHECK(app::played_race(session) == 4);
    session.viewer = 1;  // the next one at the same computer
    CHECK(app::played_race(session) == 12);
    session.viewer = 2;
    CHECK_FALSE(app::played_race(session));
}

// The one who ended the turn last stays the viewer while the turn calls another one to a battle or an answer.
TEST_CASE("pointer look: of several people the race of the one the window is for (#2426)", "[app][pointer][hotseat]") {
    const auto game = [](bool two) {
        auto out = std::make_shared<save::SaveFile>();
        out->players.resize(3);
        for (std::size_t i = 0; i < 3; ++i) {
            out->players[i].raw[0x25] = static_cast<std::uint8_t>(4 + i);
            out->players[i].raw[save::kSeatControlOffset] = i == 0 || (two && i == 1) ? save::kHumanControl : 0;
        }
        save::set_game_mode(*out, two ? save::GameMode::hotseat : save::GameMode::single);
        return out;
    };
    app::Session session;
    session.in_game = true;
    session.save = game(true);
    session.viewer = 1;
    CHECK(app::played_race(session) == 5);  // nobody has sat down yet
    session.seats = std::make_shared<app::SeatMemory>();
    session.seats->at_computer = 1;
    CHECK(app::played_race(session) == 5);
    session.seats->window_for = 0;  // his battle, although the other one has ended the turn
    CHECK(app::played_race(session) == 4);
    session.seats->window_for = -1;  // both of them, or a call to the computer
    CHECK(app::played_race(session) == 5);
    session.seats->answering = std::uint16_t{0};  // a talk of two people
    CHECK(app::played_race(session) == 4);
    session.seats->answering = std::uint16_t{7};  // no such empire
    CHECK_FALSE(app::played_race(session));
    session.save = game(false);  // one person alone: always his own
    session.viewer = 0;
    CHECK(app::played_race(session) == 4);
}

// Without a waiting pointer of the player's own the original's clock stands there: handed over once, not 18 times a
// second (#2477).
TEST_CASE("pointer look: the clock of a battle is one film where the set has none (#2426)", "[app][pointer]") {
    Look l;
    const auto images = std::make_shared<formats::PaletteEntry>();
    for (std::size_t n = 0; n < 4; ++n) {
        images->cursors[14 + n][n] = 5;  // numbers 15 to 18
        images->cursors[6 + n][n] = 5;   // 7 to 10: outside a battle the clock, in it the way of a ship
    }
    l.surface.set_pointer_images(images);
    auto own = std::make_shared<ui::PointerSet>();
    own->shapes[kNormal] = l.looks->shapes[kNormal];
    l.looks = own;
    const auto clock = l.at(0, kClock + 2, true);
    REQUIRE(clock);
    REQUIRE(clock->then.film->pictures.size() == 4);
    CHECK(clock->then.film->each == milliseconds{55});
    CHECK(clock->then.film->hot == render::Point{12, 12});
    for (std::size_t n = 0; n < 4; ++n) {
        CHECK(clock->then.film->pictures[n].bytes[n * 4 + 3] == 255);
    }
    for (int tick = 1; tick < 40; ++tick) {
        CHECK_FALSE(l.at(tick * 16, kClock + tick % 4, true));
    }
    // Outside a battle it stands still during a wait, as the original's.
    const auto outside = l.at(1000, 9);
    REQUIRE(outside);
    CHECK(outside->then.film->pictures.size() == 1);
    CHECK(outside->then.film->pictures[0].bytes[2 * 4 + 3] == 255);
    l.moves = false;
    CHECK(l.at(1100, kClock, true)->then.film->pictures.size() == 1);
    CHECK_FALSE(l.at(1116, kClock + 1, true));
}
