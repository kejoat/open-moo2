// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The new-game screens' behaviour with synthetic pictures (the pixel comparison with captures is
// new_game_data_test.cpp): hover, press and release, cycling, accept, cancel, race choice.
#include "openmoo2/ui/new_game_screens.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <set>
#include <vector>

#include "click_parts.hpp"
#include "field_stack.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_room.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/picks_again_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// A one-colour picture.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour = 9) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), colour);
    return s;
}

// Mouse events at a canvas position.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton b = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = b;
    return e;
}

// Input events for the screen under test.
ui::InputEvent click_down(render::Point p) {
    return mouse(ui::InputEvent::Type::mouse_down, p);
}
// Input events for the screen under test.
ui::InputEvent click_up(render::Point p) {
    return mouse(ui::InputEvent::Type::mouse_up, p);
}

// Made-up art of the three new-game screens.
std::shared_ptr<const ui::MainMenuArt> menu_art() {
    auto art = std::make_shared<ui::MainMenuArt>();
    for (auto& row : art->buttons) {
        for (auto& s : row) {
            s = block(153, 22);
        }
    }
    return art;
}

std::shared_ptr<const ui::NewGameOptionsArt> options_art() {
    auto art = std::make_shared<ui::NewGameOptionsArt>();
    for (auto& row : art->switches) {
        for (auto& s : row) {
            s = block(144, 30);
        }
    }
    for (auto& row : art->buttons) {
        for (auto& s : row) {
            s = block(95, 22);
        }
    }
    return art;
}

std::shared_ptr<const ui::RaceSelectArt> race_art() {
    auto art = std::make_shared<ui::RaceSelectArt>();
    for (auto& row : art->buttons) {
        for (auto& s : row) {
            s = block(123, 45);
        }
    }
    return art;
}

}  // namespace

TEST_CASE("main menu: the buttons go to the right edge of a wide canvas", "[ui][newgame][wide]") {
    int started = 0;
    ui::MainMenuScreen menu(menu_art(), [&](ui::MenuButton b) {
        started += b == ui::MenuButton::new_game ? 1 : 0;
        return ui::Transition::stay();
    });
    REQUIRE(menu.wide());
    menu.set_canvas_width(854);
    menu.handle(click_down({450, 220}));
    menu.handle(click_up({450, 220}));
    CHECK(started == 0);
    menu.handle(click_down({450 + 214, 220}));
    menu.handle(click_up({450 + 214, 220}));
    CHECK(started == 1);
    CHECK(menu.help().record_at({450 + 214, 220}) == 647);
    CHECK_FALSE(menu.help().record_at({420, 220}).has_value());
}

TEST_CASE("main menu: only enabled buttons highlight and act, on release over the pressed button", "[ui][newgame]") {
    std::vector<ui::MenuButton> actions;
    ui::MainMenuScreen menu(menu_art(), [&](ui::MenuButton b) {
        actions.push_back(b);
        return b == ui::MenuButton::quit_game ? ui::Transition::quit() : ui::Transition::stay();
    });
    const render::Point new_game{450, 220};   // button 2 (y 217..238)
    const render::Point load_game{450, 200};  // button 1 is greyed out
    menu.handle(mouse(ui::InputEvent::Type::mouse_move, new_game));
    REQUIRE(menu.state().hover.has_value());
    CHECK(*menu.state().hover == ui::MenuButton::new_game);
    menu.handle(mouse(ui::InputEvent::Type::mouse_move, load_game));
    CHECK_FALSE(menu.state().hover.has_value());
    menu.handle(click_down(load_game));
    menu.handle(click_up(load_game));
    CHECK(actions.empty());
    // let go beside the buttons: nothing happens; the button under the pointer counts, wherever the mouse button went
    // down
    menu.handle(click_down(new_game));
    menu.handle(click_up({20, 20}));
    CHECK(actions.empty());
    menu.handle(click_down({20, 20}));
    menu.handle(click_up({450, 245}));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0] == ui::MenuButton::multi_player);
    actions.clear();
    menu.handle(click_down(new_game));
    menu.handle(click_up(new_game));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0] == ui::MenuButton::new_game);
    menu.handle(click_down({450, 290}));
    const auto t = menu.handle(click_up({450, 290}));
    CHECK(t.kind == ui::Transition::Kind::quit);
    // a right click does nothing
    menu.handle(mouse(ui::InputEvent::Type::mouse_down, new_game, ui::MouseButton::right));
    menu.handle(mouse(ui::InputEvent::Type::mouse_up, new_game, ui::MouseButton::right));
    CHECK(actions.size() == 2);
}

TEST_CASE("options screen: a click on a picture cycles its value, the switches toggle", "[ui][newgame]") {
    ui::NewGameOptionsScreen screen(options_art(), nullptr);
    openmoo2::test::walk_held(screen);
    const render::Point difficulty{168, 155};
    screen.handle(click_down(difficulty));
    screen.handle(click_up(difficulty));
    CHECK(screen.state().settings.difficulty == 1);
    for (int i = 0; i < 4; ++i) {
        screen.handle(click_down(difficulty));
        screen.handle(click_up(difficulty));
    }
    CHECK(screen.state().settings.difficulty == 0);  // five clicks: a full circle
    const render::Point players{168, 300};
    for (int i = 0; i < 4; ++i) {
        screen.handle(click_down(players));
    }
    CHECK(screen.state().settings.players == 2);
    screen.handle(click_down({410, 280}));
    CHECK(screen.state().settings.tactical_combat);
    screen.handle(click_down({410, 315}));
    CHECK_FALSE(screen.state().settings.random_events);
    screen.handle(click_down({410, 350}));
    CHECK_FALSE(screen.state().settings.antarans);
    // right clicks and clicks beside the pictures change nothing
    const auto before = screen.state().settings;
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, difficulty, ui::MouseButton::right));
    screen.handle(click_down({30, 30}));
    CHECK(screen.state().settings == before);
}

TEST_CASE("options screen: without the Remake's offer the players end at 8 in every galaxy (#647)", "[ui][newgame]") {
    ui::NewGameOptionsScreen screen(options_art(), nullptr);  // as Classic opens it
    const render::Point players{168, 300}, size{325, 155};
    for (int i = 0; i < 4; ++i) {
        std::set<int> seen;
        for (int k = 0; k < 7; ++k) {
            screen.handle(click_down(players));
            seen.insert(screen.state().settings.players);
        }
        CHECK(seen == std::set<int>{2, 3, 4, 5, 6, 7, 8});
        screen.handle(click_down(size));
    }
    auto wheel = mouse(ui::InputEvent::Type::mouse_wheel, players, ui::MouseButton::middle);
    wheel.wheel = 1;
    const auto before = screen.state().settings;
    screen.handle(wheel);
    CHECK(screen.state().settings == before);
    CHECK(screen.help().own.empty());
    CHECK(screen.tooltip(players).empty());
}

TEST_CASE("options screen: the Remake offers as many empires as the galaxy holds (#647)", "[ui][newgame]") {
    const auto art = std::make_shared<ui::NewGameOptionsArt>(*options_art());
    art->help = std::make_shared<const ui::HelpBoxArt>();
    std::optional<sim::NewGameSettings> accepted;
    ui::NewGameOptionsScreen screen(art, [&](const sim::NewGameSettings& s) {
        accepted = s;
        return ui::Transition::stay();
    });
    const auto room = std::make_shared<sim::EmpireRoom>();
    screen.offer_more_empires(room, sim::GalaxyOptions{}, Language::english);
    const render::Point players{168, 300}, size{325, 155};
    CHECK(screen.state().settings == sim::NewGameSettings{});  // without a change the original's choice
    CHECK(screen.tooltip(players) ==
          "5 empires, you included. This galaxy has room for 13.\nClick: one more. Mouse wheel: more or fewer.");
    for (int i = 0; i < 8; ++i) {
        screen.handle(click_down(players));
    }
    CHECK(screen.state().settings.players == 13);
    CHECK(screen.tooltip(size).empty());
    // medium, large, huge, small: the smallest galaxy has room for eight, and the window says so
    for (int i = 0; i < 3; ++i) {
        CHECK(screen.state().settings.players == 13);
        screen.handle(click_down(size));
    }
    CHECK(screen.state().settings.galaxy_size == 0);
    CHECK(screen.state().settings.players == 8);
    // Told at the number and where the click was that lowered it; the window itself has no line for it (S95).
    const std::string lowered = "Only 8 empires have room here, so there are now 8 instead of 13.";
    CHECK(screen.tooltip(size) == lowered);
    CHECK(screen.tooltip(players) == lowered + " You are included.\nClick: a random number. Mouse wheel: fewer.");
    CHECK(room->wanted == 13);
    screen.handle(click_down({480, 403}));
    REQUIRE(accepted);
    CHECK(accepted->players == 8);
    screen.handle(click_down(size));  // a galaxy with room again: the wish comes back
    CHECK(screen.state().settings.players == 13);
    CHECK(screen.tooltip(size).empty());
    screen.handle(click_down(players));  // after the last number the random one (#705), then round
    CHECK(screen.state().settings.random_players);
    screen.handle(click_down(players));
    CHECK_FALSE(screen.state().settings.random_players);
    CHECK(screen.state().settings.players == 2);
    // The wheel goes both ways and stops at the ends.
    auto wheel = mouse(ui::InputEvent::Type::mouse_wheel, players, ui::MouseButton::middle);
    wheel.wheel = -1;
    for (int i = 0; i < 3; ++i) {
        screen.handle(wheel);
        CHECK(screen.state().settings.random_players);
    }
    wheel.wheel = 1;
    for (int i = 0; i < 20; ++i) {
        screen.handle(wheel);
    }
    CHECK(screen.state().settings.players == 13);
    // At the end of the smallest galaxy, reached by hand, the window says why it is the end.
    for (int i = 0; i < 3; ++i) {
        screen.handle(click_down(size));
    }
    wheel.wheel = -1;
    screen.handle(wheel);
    CHECK(screen.state().settings.players == 7);
    CHECK(screen.tooltip(players).starts_with("7 empires, you included."));
    screen.handle(click_down(players));
    const std::string end = "8 empires have room here. More stars or a larger galaxy hold more.";
    CHECK(screen.tooltip(players).starts_with(end));
    CHECK(screen.tooltip(size).empty());  // the player chose it himself
    // The right click explains it; the other areas keep the original's help.
    CHECK_FALSE(screen.help().record_at(players).has_value());
    CHECK(screen.help().record_at(size) == 547);
    const auto box = screen.handle(mouse(ui::InputEvent::Type::mouse_down, players, ui::MouseButton::right));
    REQUIRE(box.kind == ui::Transition::Kind::push);
    CHECK(box.next->name() == "help-box");
    CHECK(dynamic_cast<const ui::HelpBoxScreen&>(*box.next).text().starts_with(end));
}

TEST_CASE("options screen: a random number of empires tells the limits, not the number (#705)", "[ui][newgame]") {
    std::optional<sim::NewGameSettings> accepted;
    ui::NewGameOptionsScreen screen(options_art(), [&](const sim::NewGameSettings& s) {
        accepted = s;
        return ui::Transition::stay();
    });
    const auto room = std::make_shared<sim::EmpireRoom>();
    screen.offer_more_empires(room, sim::GalaxyOptions{}, Language::english);
    const render::Point players{168, 300}, size{325, 155};
    for (int i = 0; i < 9; ++i) {
        CHECK_FALSE(screen.state().settings.random_players);
        screen.handle(click_down(players));
    }
    CHECK(screen.state().settings.random_players);
    CHECK(room->random);
    CHECK(screen.tooltip(players) ==
          "A random number: 2 to 13 empires, you included. It stays secret.\n"
          "Click or mouse wheel up: a fixed number again.");
    for (int i = 0; i < 3; ++i) {
        screen.handle(click_down(size));
    }
    CHECK(screen.tooltip(players).starts_with("A random number: 2 to 8 empires"));  // the smallest galaxy
    CHECK(screen.tooltip(size).empty());
    CHECK(ui::empire_help(*room, Language::english).starts_with("From 2 to 8 empires. The number stays secret. "));
    CHECK(ui::OptionTexts{}.value_text(screen.state().settings, sim::OptionKind::players).empty());
    screen.handle(click_down({480, 403}));
    REQUIRE(accepted);
    CHECK(accepted->random_players);
    CHECK(accepted->players == 8);  // the most it can be
}

// Classic is never given the room for empires (open_new_game_options): its number goes round as in the original.
TEST_CASE("options screen: the original offers no random number of empires (#705)", "[ui][newgame][classic]") {
    ui::NewGameOptionsScreen screen(options_art(), nullptr);
    std::vector<int> seen;
    for (int i = 0; i < 8; ++i) {
        screen.handle(click_down({168, 300}));
        CHECK_FALSE(screen.state().settings.random_players);
        seen.push_back(screen.state().settings.players);
    }
    CHECK(seen == std::vector<int>{6, 7, 8, 2, 3, 4, 5, 6});
}

TEST_CASE("options screen: the last choice of stars counts for the room (#647)", "[ui][newgame]") {
    ui::NewGameOptionsScreen screen(options_art(), nullptr);
    const auto room = std::make_shared<sim::EmpireRoom>();
    sim::GalaxyOptions stars;
    stars.stars_percent = 150;
    screen.offer_more_empires(room, stars, Language::german);
    for (int i = 0; i < 3; ++i) {
        screen.handle(click_down({325, 155}));  // the smallest galaxy
    }
    for (int i = 0; i < 8; ++i) {
        screen.handle(click_down({168, 300}));
    }
    CHECK(screen.state().settings.galaxy_size == 0);
    CHECK(screen.state().settings.players == 13);
}

TEST_CASE("options screen: it opens with the choices accepted last (#952)", "[ui][newgame]") {
    sim::NewGameSettings last{.difficulty = 4, .galaxy_size = 0, .galaxy_age = 2, .players = 7, .tech_level = 0};
    last.tactical_combat = true;
    last.antarans = false;
    ui::NewGameOptionsScreen classic(options_art(), nullptr);
    classic.start_with(last);
    CHECK(classic.state().settings == last);
    // Remake: more empires than the galaxy holds are still wished for and come back with a larger one.
    last.players = 13;
    ui::NewGameOptionsScreen remake(options_art(), nullptr);
    remake.start_with(last);
    const auto room = std::make_shared<sim::EmpireRoom>();
    remake.offer_more_empires(room, sim::GalaxyOptions{}, Language::english);
    CHECK(room->wanted == 13);
    CHECK(remake.state().settings.players == 8);
    remake.handle(click_down({325, 155}));
    CHECK(remake.state().settings.players == 13);
}

TEST_CASE("options screen: accept hands over the settings, cancel closes the screen", "[ui][newgame]") {
    std::optional<sim::NewGameSettings> accepted;
    ui::NewGameOptionsScreen screen(options_art(), [&](const sim::NewGameSettings& s) {
        accepted = s;
        return ui::Transition::quit();
    });
    screen.handle(click_down({168, 155}));  // difficulty 1
    const auto t = screen.handle(click_down({480, 403}));
    CHECK(t.kind == ui::Transition::Kind::quit);
    REQUIRE(accepted.has_value());
    CHECK(accepted->difficulty == 1);
    CHECK(screen.handle(click_down({160, 400})).kind == ui::Transition::Kind::pop);
}

TEST_CASE("options screen: Escape is CANCEL, no other key does anything (#1418)", "[ui][newgame]") {
    bool accepted = false;
    ui::NewGameOptionsScreen screen(options_art(), [&](const sim::NewGameSettings&) {
        accepted = true;
        return ui::Transition::quit();
    });
    const sim::NewGameSettings before = screen.state().settings;
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    for (const ui::Key k : {ui::Key::enter, ui::Key::space, ui::Key::tab, ui::Key::down, ui::Key::backspace}) {
        e.key = k;
        CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    }
    e.key = ui::Key::character;
    for (const char c : {'a', 'c'}) {  // the page has no letters
        e.character = c;
        CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    }
    e = {};
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::escape;
    const ui::Transition t = screen.handle(e);
    CHECK(t.kind == ui::Transition::Kind::pop);
    CHECK(t.fade_out);  // as CANCEL
    CHECK_FALSE(t.fade_in);
    CHECK_FALSE(accepted);
    CHECK(screen.state().settings.difficulty == before.difficulty);
    CHECK(screen.state().settings.players == before.players);
}

TEST_CASE("options screen: fields and held pictures as in the original", "[ui][newgame]") {
    const auto art = options_art();
    ui::NewGameOptionsScreen screen(art, nullptr);
    screen.handle(click_down({120, 229}));  // the value's plate cycles like the picture above it
    CHECK(screen.state().settings.difficulty == 1);
    screen.handle(click_down({120, 230}));
    CHECK(screen.state().settings.difficulty == 1);
    const auto shown = [&](render::Point at) {
        const render::Sprite* picture = nullptr;
        for (const ui::HeldButton& b : screen.held_buttons()) {
            if (b.field.contains(at)) {
                picture = b.picture;
            }
        }
        return picture;
    };
    // a held switch shows the value it gets, the buttons their pressed picture
    CHECK(shown({400, 270}) == art->switches[0][screen.state().settings.tactical_combat ? 0 : 1].get());
    CHECK(shown({400, 305}) == art->switches[1][screen.state().settings.random_events ? 0 : 1].get());
    CHECK(shown({480, 403}) == art->buttons[1][1].get());
    CHECK(shown({160, 155}) == nullptr);
}

TEST_CASE("race selection: a held button is dark", "[ui][newgame]") {
    const auto art = race_art();
    const ui::RaceSelectScreen screen(art, nullptr);
    openmoo2::test::walk_held(screen);
    const auto held = screen.held_buttons();
    REQUIRE(held.size() == ui::kRaceButtons);
    CHECK(held[3].field.contains(ui::race_button_origin(3)));
    CHECK(held[3].picture == art->buttons[3][0].get());
    CHECK(ui::RaceSelectScreen(art, nullptr, true).held_buttons().size() == ui::kRaceButtons - 1);
}

TEST_CASE("race selection: opens with the fourth race lit, or with the one the pointer stands on (#1654)",
          "[ui][newgame]") {
    struct Case {
        render::Point clicked;
        std::size_t lit;
    };
    // As seen in the original after a click on ACCEPT: between two buttons, and on the last one. The hand rests.
    for (const Case& c : {Case{{475, 403}, 3}, Case{{500, 403}, 13}}) {
        for (const std::int32_t fades : {0, 100}) {
            CAPTURE(c.clicked.x, fades);
            ui::ScreenStack stack;
            stack.set_fade_speed(fades);
            const ui::RaceSelectScreen* opened = nullptr;
            stack.push(std::make_unique<ui::NewGameOptionsScreen>(options_art(), [&](const sim::NewGameSettings&) {
                auto next = std::make_unique<ui::RaceSelectScreen>(race_art(), nullptr);
                opened = next.get();
                return ui::Transition::replace(std::move(next)).fading(true, true);
            }));
            stack.tick();
            stack.handle(click_down(c.clicked));
            stack.handle(click_up(c.clicked));
            for (int n = 0; n < 200 && (opened == nullptr || stack.fading()); ++n) {
                stack.tick();
            }
            REQUIRE(opened != nullptr);
            stack.tick();
            CHECK(opened->state().highlight == c.lit);
            // Only the first step asks: a hand that goes beside the buttons leaves the light where it is.
            stack.handle(mouse(ui::InputEvent::Type::mouse_move, {410, 140}));
            stack.handle(mouse(ui::InputEvent::Type::mouse_move, {200, 200}));
            stack.tick();
            CHECK(opened->state().highlight == 1);
        }
    }
    CHECK(ui::RaceSelectScreen(race_art(), nullptr).state().highlight == 3);
    // A campaign names the race: it stays lit under a hand that rests on another one, until the hand moves.
    ui::ScreenStack stack;
    auto given = std::make_unique<ui::RaceSelectScreen>(race_art(), nullptr);
    given->set_highlight(5);
    const ui::RaceSelectScreen& screen = *given;
    stack.push(std::make_unique<ui::RaceSelectScreen>(race_art(), nullptr));
    stack.handle(mouse(ui::InputEvent::Type::mouse_move, {410, 140}));
    stack.push(std::move(given));
    stack.tick();
    CHECK(screen.state().highlight == 5);
    stack.handle(mouse(ui::InputEvent::Type::mouse_move, {411, 140}));
    CHECK(screen.state().highlight == 1);
}

TEST_CASE("race selection: the highlight follows the pointer, a click chooses", "[ui][newgame]") {
    std::vector<int> chosen;
    ui::RaceSelectScreen screen(race_art(), [&](std::uint8_t race) {
        chosen.push_back(race);
        return ui::Transition::stay();
    });
    CHECK(screen.state().highlight == ui::kDefaultRaceHighlight);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {410, 140}));  // left column, row 2
    CHECK(screen.state().highlight == 1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {530, 190}));  // right column, row 3
    CHECK(screen.state().highlight == 9);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {200, 200}));  // beside the buttons: stays
    CHECK(screen.state().highlight == 9);
    screen.handle(click_down({200, 200}));
    CHECK(chosen.empty());
    screen.handle(click_down({410, 351}));  // left column, row 6
    screen.handle(click_down({540, 400}));  // right column, row 7: the custom button
    CHECK(chosen == std::vector<int>{5, 13});
    CHECK(ui::race_button_origin(0).x == 351);
    CHECK(ui::race_button_origin(7).x == 477);
    CHECK(ui::race_button_origin(13).y == 378);
}

namespace {

// The screens draw every picture of their art; the loaders always make all of them, so the test makes them too.
std::shared_ptr<const ui::MainMenuArt> drawable_menu_art() {
    auto art = std::make_shared<ui::MainMenuArt>(*menu_art());
    art->backdrop = block(640, 480);
    for (auto& frame : art->title) {
        frame = block(8, 8, 12);
    }
    art->fonts = std::make_shared<render::FontSet>();
    return art;
}

// A key press.
ui::InputEvent key(ui::Key k, char c = 0, bool shift = false) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}

// Font 3 with every glyph 8 pixels wide and no spacing: the width of a name is 8 per character.
std::shared_ptr<const ui::RulerNameArt> ruler_art() {
    auto art = std::make_shared<ui::RulerNameArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(8);
    art->fonts = fonts;
    art->accept = block(98, 28);
    return art;
}

}  // namespace

TEST_CASE("ruler name: typing, backspace, the width limit and accept", "[ui][newgame]") {
    std::vector<std::string> accepted;
    ui::RulerNameScreen screen(ruler_art(), "Ab", [&](const std::string& name) {
        accepted.push_back(name);
        return ui::Transition::quit();
    });
    CHECK(screen.state().name == "Ab");
    screen.handle(key(ui::Key::character, 'c', true));  // shift: upper case
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::character, 'd'));
    CHECK(screen.state().name == "AbC d");
    screen.handle(key(ui::Key::backspace));
    screen.handle(key(ui::Key::backspace));
    CHECK(screen.state().name == "AbC");
    // 8 pixels per character: a character is taken while the width before it is below 103, i.e. up to 13 characters
    for (int i = 0; i < 20; ++i) {
        screen.handle(key(ui::Key::character, 'x'));
    }
    CHECK(screen.state().name.size() == 13);
    CHECK(accepted.empty());
    CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::quit);
    REQUIRE(accepted.size() == 1);
    CHECK(accepted[0].size() == 13);
    // An empty field, or one of blanks only, means the proposed name (#953); blanks at the ends of a name go.
    for (int i = 0; i < 20; ++i) {
        screen.handle(key(ui::Key::backspace));
    }
    screen.handle(key(ui::Key::enter));
    CHECK(accepted.back() == "Ab");
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::enter));
    CHECK(accepted.back() == "Ab");
    screen.handle(key(ui::Key::character, 'a', true));
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::character, 'b', true));
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::enter));
    CHECK(accepted.back() == "A B");
}

TEST_CASE("ruler name: Escape goes back to the races, a right click explains the box (#955)", "[ui][newgame]") {
    ui::RulerNameScreen screen(ruler_art(), "Ab", nullptr);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::stay);
    screen.set_cancel([] { return ui::Transition::pop(); });
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(screen.help().record_at({10, 10}) == ui::help::kNamePrompt);
}

namespace {

// Art of the home star's box: a font of 8 columns a letter, ACCEPT and its pressed picture.
std::shared_ptr<const ui::HomePromptArt> prompt_art() {
    auto art = std::make_shared<ui::HomePromptArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(8);
    art->fonts = fonts;
    art->dialog = block(288, 151);
    art->accept = block(98, 28);
    art->accept_held = block(98, 28, 1);
    art->dialog_palette = formats::PalettePart{.start = 0, .colours = {{0, 0, 0}, {63, 63, 63}}};
    return art;
}

// What the two boxes do with the same events: 1 = the name was taken. `box`: the corner of the box.
template <class Screen>
void check_name_field(Screen& screen, render::Point box, const std::vector<std::string>& taken, bool original) {
    const render::Point on_field{box.x + 60, box.y + 65}, beside{30, 300};
    const auto click = [&screen](render::Point at) {
        screen.handle(click_down(at));
        screen.handle(click_up(at));
    };
    screen.set_original_field(original);
    click(beside);
    screen.handle(key(ui::Key::character, 'x'));
    CHECK(screen.state().name == (original ? "Ab" : "Abx"));
    CHECK(screen.takes_text() == !original);
    CHECK(screen.original_key_use(key(ui::Key::enter)) ==
          (original ? ui::Screen::KeyUse::click : ui::Screen::KeyUse::own));
    CHECK(taken.empty());
    if (original) {
        screen.handle(key(ui::Key::enter));
        CHECK(taken.empty());
        for (int i = 0; i < 3 * ui::kRulerCursorBlinkTicks; ++i) {
            screen.tick();
            CHECK_FALSE(screen.state().cursor_on);
        }
    }
    click(on_field);
    CHECK(taken.size() == (original ? 1U : 0U));
}

}  // namespace

TEST_CASE("name boxes: a click beside the field ends the typing, one on it takes the name, in Classic only (#955)",
          "[ui][newgame]") {
    for (const bool original : {true, false}) {
        CAPTURE(original);
        std::vector<std::string> taken;
        const auto take = [&](const std::string& name) {
            taken.push_back(name);
            return ui::Transition::stay();
        };
        ui::RulerNameScreen ruler(ruler_art(), "Ab", take);
        check_name_field(ruler, ui::kRulerDialogAt, taken, original);
        taken.clear();
        ui::HomeStarPromptScreen star(prompt_art(), "Ab", take);
        check_name_field(star, ui::kHomePromptAt, taken, original);
        // Escape or an empty name keeps the old one; what follows is the owner's, else the prompt closes (#1542).
        for (const bool follows : {false, true}) {
            for (const bool escape : {false, true}) {
                ui::HomeStarPromptScreen kept(prompt_art(), escape ? "Ab" : "", take);
                int after = 0;
                if (follows) {
                    kept.set_name_kept([&after] {
                        ++after;
                        return ui::Transition::stay();
                    });
                }
                const auto end = kept.handle(key(escape ? ui::Key::escape : ui::Key::enter)).kind;
                CHECK(end == (follows ? ui::Transition::Kind::stay : ui::Transition::Kind::pop));
                CHECK(after == (follows ? 1 : 0));
            }
        }
        // A click on the field while the player still types takes the name, too.
        taken.clear();
        ui::RulerNameScreen typing(ruler_art(), "Ab", take);
        typing.set_original_field(original);
        typing.handle(key(ui::Key::character, 'c'));
        typing.handle(click_down({250, 190}));
        typing.handle(click_up({250, 190}));
        CHECK(taken == (original ? std::vector<std::string>{"Abc"} : std::vector<std::string>{}));
        // Backspace as the first key empties the original's field, later it takes one letter.
        ui::HomeStarPromptScreen first(prompt_art(), "Abc", take);
        first.set_original_field(original);
        first.handle(key(ui::Key::backspace));
        CHECK(first.state().name == (original ? "" : "Ab"));
        first.handle(key(ui::Key::character, 'd'));
        first.handle(key(ui::Key::character, 'e'));
        first.handle(key(ui::Key::backspace));
        CHECK(first.state().name == (original ? "d" : "Abd"));
    }
}

TEST_CASE("home star prompt: ACCEPT is lit while it is held, and let go beside it takes nothing (#954)",
          "[ui][newgame]") {
    int taken = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::HomeStarPromptScreen>(prompt_art(), "Ab", [&](const std::string&) {
        ++taken;
        return ui::Transition::pop();
    }));
    const render::Point accept{ui::kHomePromptAcceptAt.x + 20, ui::kHomePromptAcceptAt.y + 10};
    ui::Surface surface;
    formats::Vga6Palette palette{};
    palette[200] = {63, 63, 63};
    surface.set_palette(palette);
    const auto shown = [&] {
        stack.draw(surface);
        return static_cast<int>(surface.pixels().at(accept));
    };
    const int plain = shown();
    stack.handle(click_down(accept));
    CHECK(shown() == 200);  // the pressed picture, in the colours of the screen
    stack.handle(mouse(ui::InputEvent::Type::mouse_move, {400, 400}));
    CHECK(shown() == plain);
    stack.handle(click_up({400, 400}));
    CHECK(taken == 0);
    stack.handle(click_down(accept));
    stack.handle(click_up(accept));
    CHECK(taken == 1);
}

TEST_CASE("home star prompt: Shift + Enter takes no name while the mouse holds ACCEPT (#2687)", "[ui][newgame]") {
    int taken = 0;
    openmoo2::test::KeyWalk walk(
        std::make_unique<ui::HomeStarPromptScreen>(prompt_art(), "Ab", [&](const std::string&) {
            ++taken;
            return ui::Transition::pop();
        }));
    const render::Point accept{ui::kHomePromptAcceptAt.x + 20, ui::kHomePromptAcceptAt.y + 10};
    walk.stack.handle(click_down(accept));
    walk.wait(ui::kMarkRestTicks);
    walk.explain();
    CHECK(taken == 0);
    walk.stack.handle(click_up(accept));
    CHECK(taken == 1);
}

TEST_CASE("home star prompt: an empty name and Escape close it without renaming (issue #181)", "[ui][newgame]") {
    auto art = std::make_shared<ui::HomePromptArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(8);
    art->fonts = fonts;
    art->accept = block(98, 28);
    std::vector<std::string> accepted;
    const auto make = [&](std::string name) {
        return ui::HomeStarPromptScreen(art, std::move(name), [&](const std::string& n) {
            accepted.push_back(n);
            return ui::Transition::pop();
        });
    };
    {  // a typed name is passed on
        auto screen = make("Ab");
        screen.handle(key(ui::Key::character, 'c'));
        CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
        REQUIRE(accepted.size() == 1);
        CHECK(accepted[0] == "Abc");
    }
    {  // empty: closes, nothing accepted (the star keeps its old name)
        auto screen = make("A");
        screen.handle(key(ui::Key::backspace));
        CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
        CHECK(accepted.size() == 1);
    }
    {  // spaces only count as empty
        auto screen = make("A");
        screen.handle(key(ui::Key::backspace));
        screen.handle(key(ui::Key::space));
        screen.handle(key(ui::Key::space));
        CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
        CHECK(accepted.size() == 1);
    }
    {  // Escape: closes, the typed character is discarded
        auto screen = make("Ab");
        screen.handle(key(ui::Key::character, 'x'));
        CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
        CHECK(accepted.size() == 1);
    }
}

TEST_CASE("home star prompt: 14 characters at most, one more while the text before it has 112 pixels",
          "[ui][newgame]") {
    // Both limits seen in the original (docs/re/new-game.md): nine of the widest letter fit, seven of them and three
    // narrow ones; of the narrow ones 14. The star's record holds no more.
    auto art = std::make_shared<ui::HomePromptArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(5);
    fonts->faces[3].advance['w'] = 14;
    art->fonts = fonts;
    art->accept = block(98, 28);
    const auto typed = [&](std::string_view keys) {
        std::string name;
        ui::HomeStarPromptScreen screen(art, "", [&](const std::string& n) {
            name = n;
            return ui::Transition::pop();
        });
        for (const char c : keys) {
            screen.handle(key(ui::Key::character, c));
        }
        screen.handle(key(ui::Key::enter));
        return name;
    };
    CHECK(typed("wwwwwwwwwwww") == "wwwwwwwww");
    CHECK(typed("wwwwwwwjjjjj") == "wwwwwwwjjj");
    CHECK(typed("iiiiiiiiiiiiiiiiiiii") == "iiiiiiiiiiiiii");
}

TEST_CASE("ruler name: the accept button acts on release over it, the cursor blinks", "[ui][newgame]") {
    int accepted = 0;
    ui::RulerNameScreen screen(ruler_art(), "N", [&](const std::string&) {
        ++accepted;
        return ui::Transition::stay();
    });
    screen.handle(click_down({320, 238}));
    screen.handle(click_up({320, 300}));  // released elsewhere
    CHECK(accepted == 0);
    screen.handle(click_down({320, 238}));
    screen.handle(click_up({320, 238}));
    CHECK(accepted == 1);
    screen.handle(click_up({320, 238}));  // no press first
    CHECK(accepted == 1);
    CHECK_FALSE(screen.state().cursor_on);
    for (int i = 0; i < ui::kRulerCursorBlinkTicks; ++i) {
        screen.tick();
    }
    CHECK(screen.state().cursor_on);
    for (int i = 0; i < ui::kRulerCursorBlinkTicks; ++i) {
        screen.tick();
    }
    CHECK_FALSE(screen.state().cursor_on);
}

TEST_CASE("banner screen: a click on a banner picks its colour", "[ui][newgame]") {
    auto art = std::make_shared<ui::BannerArt>();
    art->banners.assign(sim::kBannerCount, block(84, 94));
    std::vector<int> chosen;
    ui::BannerScreen screen(art, [&](std::uint8_t colour) {
        chosen.push_back(colour);
        return ui::Transition::quit();
    });
    screen.handle(click_down({10, 10}));
    screen.handle(click_up({10, 10}));
    CHECK(chosen.empty());
    screen.handle(click_down({400, 300}));  // second row, third banner
    screen.handle(click_up({420, 310}));
    REQUIRE(chosen.size() == 1);
    CHECK(chosen[0] == 6);
    screen.handle(click_down({100, 150}));  // pressed on banner 0, released on banner 1: that one counts
    screen.handle(click_up({230, 150}));
    REQUIRE(chosen.size() == 2);
    CHECK(chosen[1] == 1);
}

namespace {

// A key press.
ui::InputEvent press(ui::Key key, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    e.character = c;
    return e;
}

}  // namespace

TEST_CASE("main menu: the opening shows a picture per timer tick and has two sounds", "[ui][newgame]") {
    ui::MainMenuScreen menu(menu_art(), nullptr);
    CHECK_FALSE(menu.state().opening);  // only when asked for: the first menu of a run
    std::vector<audio::EffectOrder> sounds;
    menu.start_opening([&](const audio::EffectOrder& order) { sounds.push_back(order); });
    REQUIRE(menu.state().opening == 0U);
    CHECK(menu.help().areas.empty());
    int ticks = 0;
    std::size_t last = 0;
    while (menu.state().opening && ticks < 1000) {
        CHECK(*menu.state().opening - last <= 1);
        last = *menu.state().opening;
        CHECK(sounds.size() == (last < ui::kMenuMoveSoundPicture ? 0U : last < ui::kMenuStopSoundPicture ? 1U : 3U));
        menu.tick();
        ++ticks;
    }
    CHECK(last == ui::kMenuOpeningPictures - 1);
    CHECK(ticks >= 160);  // 49 ticks of 54.9 ms = 2.69 seconds
    CHECK(ticks <= 163);
    REQUIRE(sounds.size() == 3);
    CHECK(sounds[0].effect == audio::Effect::menu_monitor_moves);
    CHECK(sounds[1].kind == audio::EffectOrder::Kind::fade);
    CHECK(sounds[2].effect == audio::Effect::menu_monitor_stops);
    CHECK(menu.state().credit_step == -1);  // the credits count from the finished menu
}

TEST_CASE("main menu: what ends the opening", "[ui][newgame]") {
    std::vector<ui::MenuButton> actions;
    ui::MainMenuScreen menu(menu_art(), [&](ui::MenuButton b) {
        actions.push_back(b);
        return ui::Transition::stay();
    });
    std::vector<audio::EffectOrder> sounds;
    menu.start_opening([&](const audio::EffectOrder& order) { sounds.push_back(order); });
    SECTION("a click, wherever it is, without the button under it") {
        menu.handle(click_down({450, 220}));
        CHECK(menu.state().opening);
        menu.handle(click_up({450, 220}));
        CHECK_FALSE(menu.state().opening);
        CHECK(actions.empty());
        CHECK(menu.state().hover == ui::MenuButton::new_game);
        REQUIRE(sounds.size() == 2);
        CHECK(sounds[1].effect == audio::Effect::menu_monitor_stops);
    }
    SECTION("space, Escape and S") {
        const ui::InputEvent key =
            GENERATE(press(ui::Key::space), press(ui::Key::escape), press(ui::Key::character, 's'));
        menu.handle(key);
        CHECK_FALSE(menu.state().opening);
        CHECK(actions.empty());
    }
    SECTION("the letter of a button does what the button does, a grey one only ends it") {
        menu.handle(press(ui::Key::character, 'm'));
        CHECK_FALSE(menu.state().opening);
        CHECK(actions == std::vector{ui::MenuButton::multi_player});
        actions.clear();
        menu.start_opening(nullptr);
        menu.handle(press(ui::Key::character, 'c'));
        CHECK_FALSE(menu.state().opening);
        CHECK(actions.empty());
    }
    SECTION("in the Remake N ends it and starts a new game (#491)") {
        menu.start_opening(nullptr, true);
        menu.handle(press(ui::Key::character, 'n'));
        CHECK_FALSE(menu.state().opening);
        CHECK(actions == std::vector{ui::MenuButton::new_game});
    }
    SECTION("in Classic N, other keys and the moving mouse do nothing") {
        menu.handle(press(ui::Key::character, 'n'));
        menu.handle(press(ui::Key::character, 'x'));
        menu.handle(mouse(ui::InputEvent::Type::mouse_move, {450, 220}));
        CHECK(menu.state().opening);
        CHECK(actions.empty());
    }
}

TEST_CASE("main menu: calm pictures leave the opening out", "[ui][newgame][access]") {
    AccessSettings calm;
    calm.calm = true;
    ui::set_access_look(calm, Language::english);
    ui::MainMenuScreen menu(menu_art(), nullptr);
    menu.start_opening(nullptr);
    CHECK_FALSE(menu.state().opening);
    ui::set_access_look({}, Language::english);
    menu.start_opening(nullptr);
    CHECK(menu.state().opening);
}

TEST_CASE("main menu: the credits begin again after another full screen", "[ui][newgame]") {
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::MainMenuScreen>(menu_art(), nullptr));
    const auto* menu = dynamic_cast<const ui::MainMenuScreen*>(stack.top());
    REQUIRE(menu != nullptr);
    for (int i = 0; i < 400; ++i) {
        stack.tick();
    }
    CHECK(menu->state().credit_step > 0);
    stack.push(std::make_unique<ui::NewGameOptionsScreen>(options_art(), nullptr));
    CHECK(menu->state().credit_step > 0);
    stack.request(ui::Transition::pop());
    REQUIRE(stack.top() == menu);
    CHECK(menu->state().credit_step == -1);
    CHECK(stack.fills_height());
}

TEST_CASE("main menu: under a box the credits rest and begin anew", "[ui][newgame][tutorial]") {
    ui::MainMenuScreen menu(menu_art(), nullptr);
    for (int i = 0; i < 400; ++i) {
        menu.tick();
    }
    CHECK(menu.state().credit_step > 0);
    menu.rest_credits(false);
    CHECK(menu.state().credit_step > 0);
    menu.rest_credits(true);
    CHECK(menu.state().credit_step == -1);
    CHECK_FALSE(menu.state().credits_behind);  // the original's way unless the Remake asks
}

namespace {

// A menu whose picture is colour 1 with a frame of metal (colour 2) from row 445 and a device from row 432 in the
// columns 180 and up; its credits are 57 rows of blocks in both columns. `stars`: two heaps of stars as grey as the
// frame above the rail, one and three columns wide, and a dark pixel in the rail's first row.
std::shared_ptr<const ui::MainMenuArt> credits_art(bool stars = false) {
    const auto painted = [](render::Size size, const auto& colour) {
        auto s = std::make_shared<render::Sprite>();
        s->size = size;
        s->coding = render::Sprite::Coding::raw;
        for (std::int32_t y = 0; y < size.h; ++y) {
            for (std::int32_t x = 0; x < size.w; ++x) {
                s->bytes.push_back(colour(x, y));
            }
        }
        return s;
    };
    auto art = std::make_shared<ui::MainMenuArt>(*menu_art());
    art->base_palette[1] = {6, 0, 0};
    art->base_palette[2] = {20, 20, 18};
    art->base_palette[213] = {40, 24, 8};
    art->base_palette[220] = {60, 40, 10};
    art->backdrop = painted({640, 480}, [stars](std::int32_t x, std::int32_t y) {
        const bool star = stars && y >= 428 && y < 434 && (x == 70 || (x >= 80 && x < 83));
        const bool dark = stars && x == 90 && y == 445;
        return static_cast<std::uint8_t>(!dark && (star || y >= (x >= 180 ? 432 : 445)) ? 2 : 1);
    });
    for (auto& s : art->title) {
        s = painted({1, 1}, [](std::int32_t, std::int32_t) { return std::uint8_t{0}; });
    }
    auto fonts = std::make_shared<render::FontSet>();
    render::FontFace& face = fonts->faces[3];
    face.height = 10;
    face.advance.fill(8);
    for (std::int16_t y = 0; y < 10; ++y) {
        for (std::int16_t x = 0; x < 8; ++x) {
            face.glyphs['A'].push_back({.x = x, .y = y, .slot = static_cast<std::uint8_t>(x < 3 ? x : 1)});
        }
    }
    art->fonts = fonts;
    art->credit_rows.assign(57, {"AAAA", "AAAA"});
    return art;
}

}  // namespace

TEST_CASE("main menu: the Remake shows the number of this program, Classic the original's version (#2642)",
          "[ui][newgame]") {
    CHECK(ui::main_menu_version(false) == "Version 1.31");
    const std::string own{version_string()};  // "OpenMOO2 0.165.0"
    CHECK(ui::main_menu_version(true) == "Version " + own.substr(own.find(' ') + 1));
    CHECK(ui::MainMenuArt{}.version_text == "Version 1.31");
    // The menu draws the text it was given, at the original's place and in its colour.
    auto art = std::make_shared<ui::MainMenuArt>(*credits_art());
    auto fonts = std::make_shared<render::FontSet>();
    render::FontFace& face = fonts->faces[1];
    face.height = 1;
    face.advance.fill(2);
    face.glyphs['A'].push_back({.x = 0, .y = 0, .slot = 0});
    art->fonts = fonts;
    art->version_text = "A";
    ui::Surface shown;
    ui::draw_main_menu(shown, *art, {});
    CHECK(shown.pixels().at({492, 433}) == 208);
    art->version_text.clear();
    ui::draw_main_menu(shown, *art, {});
    CHECK(shown.pixels().at({492, 433}) != 208);
}

TEST_CASE("main menu: the Remake's credits come out from behind the frame and fade at the top", "[ui][newgame]") {
    const auto art = credits_art();
    ui::MainMenuState state;
    state.credits_behind = true;
    ui::Surface bare;
    ui::draw_main_menu(bare, *art, state);
    ui::Surface shown;
    state.credit_step = 0;  // the first row is still hidden
    ui::draw_main_menu(shown, *art, state);
    CHECK(std::ranges::equal(shown.pixels().pixels(), bare.pixels().pixels()));
    bool frame_stays = true;
    bool rail_reached = false;
    bool device_reached = false;
    bool none_above = true;
    for (state.credit_step = 1; state.credit_step < 200; ++state.credit_step) {
        ui::draw_main_menu(shown, *art, state);
        for (std::int32_t x = 60; x < 301; ++x) {
            const std::int32_t top = x >= 180 ? 432 : 445;
            for (std::int32_t y = top; y < 480; ++y) {
                frame_stays = frame_stays && shown.pixels().at({x, y}) == 2;
            }
            none_above = none_above && shown.pixels().at({x, ui::kCreditClip.y1 - 1}) == 1;
        }
        rail_reached = rail_reached || shown.pixels().at({70, 444}) == 220;
        device_reached = device_reached || shown.pixels().at({200, 431}) == 220;
    }
    CHECK(frame_stays);
    CHECK(rail_reached);
    CHECK(device_reached);
    CHECK(none_above);
    // Classic: the same rows, but only down to row 422 and with the original's colours there.
    state.credits_behind = false;
    bool below = false;
    for (state.credit_step = 0; state.credit_step < 200; ++state.credit_step) {
        ui::draw_main_menu(shown, *art, state);
        for (std::int32_t y = 423; y < 445; ++y) {
            below = below || shown.pixels().at({70, y}) != 1;
        }
    }
    CHECK_FALSE(below);
}

TEST_CASE("main menu: stars above the frame cut no holes into the credits (#1848)", "[ui][newgame]") {
    // Wherever the letters are without the stars, they are with them.
    const auto plain = credits_art();
    const auto starry = credits_art(true);
    ui::MainMenuState state;
    state.credits_behind = true;
    ui::Surface without;
    ui::Surface with;
    std::int32_t holes = 0;
    std::int32_t letters = 0;
    bool rail_stays = true;
    for (state.credit_step = 1; state.credit_step < 60; ++state.credit_step) {
        ui::draw_main_menu(without, *plain, state);
        ui::draw_main_menu(with, *starry, state);
        rail_stays = rail_stays && with.pixels().at({90, 445}) == 1;
        for (std::int32_t y = 420; y < 445; ++y) {
            for (std::int32_t x = 66; x < 100; ++x) {
                const std::uint8_t letter = without.pixels().at({x, y});
                letters += letter == 220 ? 1 : 0;
                holes += letter != 1 && with.pixels().at({x, y}) != letter ? 1 : 0;
            }
        }
    }
    CHECK(letters > 1000);
    CHECK(rail_stays);
    CHECK(holes == 0);
}

TEST_CASE("main menu: Classic's credits rise to the title and get darker at both edges (#950)", "[ui][newgame]") {
    const auto art = credits_art();
    ui::MainMenuState state;
    ui::Surface shown;
    // The row whose top is at `top`, seen at a glyph pixel of slots 0, 1 and 2 in the first of its rows in the window.
    const auto colours_at = [&](std::int32_t top) {
        constexpr std::int32_t kRow = 40;  // any row of the roll
        state.credit_step = (ui::kCreditFirstRowTop + ui::kCreditRowPitch * kRow - top) / 2;
        ui::draw_main_menu(shown, *art, state);
        const std::int32_t y = std::max(top, ui::kCreditClip.y1);
        const auto at = [&](std::int32_t x) { return static_cast<int>(shown.pixels().at({x, y})); };
        return std::array<int, 3>{at(ui::kCreditLeftX), at(ui::kCreditLeftX + 1), at(ui::kCreditLeftX + 2)};
    };
    using Slots = std::array<int, 3>;
    CHECK(colours_at(420) == Slots{211, 213, 212});
    CHECK(colours_at(418) == Slots{211, 215, 214});
    CHECK(colours_at(416) == Slots{211, 215, 214});
    CHECK(colours_at(414) == Slots{211, 217, 216});
    CHECK(colours_at(412) == Slots{211, 217, 216});
    CHECK(colours_at(410) == Slots{211, 219, 218});
    CHECK(colours_at(408) == Slots{213, 220, 218});
    CHECK(colours_at(180) == Slots{213, 220, 218});
    CHECK(colours_at(178) == Slots{212, 217, 215});
    CHECK(colours_at(176) == Slots{212, 215, 213});
    CHECK(colours_at(174) == Slots{212, 215, 213});
    CHECK(colours_at(172) == Slots{212, 213, 211});
    CHECK(colours_at(170) == Slots{212, 211, 209});
    // Nothing above the window; the first picture is that of step 1.
    bool above = false;
    for (state.credit_step = 0; state.credit_step < ui::credit_cycle_steps(art->credit_rows.size(), false);
         ++state.credit_step) {
        ui::draw_main_menu(shown, *art, state);
        for (std::int32_t x = ui::kCreditClip.x1; x <= ui::kCreditClip.x2; ++x) {
            above = above || shown.pixels().at({x, ui::kCreditClip.y1 - 1}) != 1;
        }
    }
    CHECK_FALSE(above);
    state.credit_step = 0;
    ui::draw_main_menu(shown, *art, state);
    CHECK(shown.pixels().at({ui::kCreditLeftX + 1, ui::kCreditClip.y2}) == 1);
}

TEST_CASE("main menu: after the last credits the window stays empty until the roll starts again", "[ui][newgame]") {
    const auto art = credits_art();
    ui::MainMenuState state;
    ui::Surface bare;
    ui::draw_main_menu(bare, *art, state);
    ui::Surface shown;
    const auto empty_at = [&](std::int32_t step) {
        state.credit_step = step;
        ui::draw_main_menu(shown, *art, state);
        return std::ranges::equal(shown.pixels().pixels(), bare.pixels().pixels());
    };
    for (const bool behind : {false, true}) {
        CAPTURE(behind);
        state.credits_behind = behind;
        const std::int32_t cycle = ui::credit_cycle_steps(art->credit_rows.size(), behind);
        CHECK_FALSE(empty_at(cycle - 30));  // the last row is under the title
        for (std::int32_t step = cycle - 11; step <= cycle; ++step) {
            CHECK(empty_at(step));
        }
        CHECK_FALSE(empty_at(cycle + 20));
    }
}

TEST_CASE("main menu: it fills the height by its scale, not by rows", "[ui][newgame][tall]") {
    ui::ScreenStack stack;
    stack.set_canvas({854, 540});
    stack.push(std::make_unique<ui::MainMenuScreen>(menu_art(), nullptr));
    CHECK(stack.fills_height());
    CHECK(stack.picture_size() == render::Size{854, 480});
}

TEST_CASE("main menu: an unknown painting keeps the plain wide layout, also in the opening", "[ui][newgame][wide]") {
    ui::MainMenuScreen menu(drawable_menu_art(), nullptr);
    menu.set_canvas_width(854);
    menu.start_opening(nullptr);
    ui::Surface surface;
    surface.set_width(854);
    menu.draw(surface);
    // The made-up monitor is a block at the top left corner of its pictures: it stands 214 columns further right.
    CHECK(surface.pixels().at({214 + 2, 2}) == 12);
    CHECK(surface.pixels().at({2, 2}) == 9);
}

TEST_CASE("main menu: the credit roll starts after 1.8 seconds and steps 6 times a second", "[ui][newgame]") {
    ui::MainMenuScreen menu(menu_art(), nullptr);
    CHECK(menu.state().credit_step == -1);
    for (int i = 0; i < ui::kCreditStartTicks - 1; ++i) {
        menu.tick();
    }
    CHECK(menu.state().credit_step == -1);
    menu.tick();  // tick 107: step 0
    CHECK(menu.state().credit_step == 0);
    for (int i = 0; i < 60; ++i) {
        menu.tick();
    }
    CHECK(menu.state().credit_step == 6);  // a second later: 6.07 steps
    // the roll loops: after the cycle (87.6 seconds) it starts again at step 0
    for (int i = 0; i < 60 * 88; ++i) {
        menu.tick();
    }
    CHECK(menu.state().credit_step >= 0);
    CHECK(menu.state().credit_step < 20);
}

namespace {

// Art of the custom race screen with a font that has widths.
std::shared_ptr<const ui::CustomRaceArt> custom_art() {
    auto art = std::make_shared<ui::CustomRaceArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[4].advance.fill(8);
    art->fonts = fonts;
    art->name_bar = block(378, 40);
    art->buttons = {block(98, 28), block(98, 28)};
    art->pressed_buttons = {block(98, 28), block(98, 28)};
    art->refusals = {"food", "limit", "picks"};
    art->rules.ability_cost.fill(0);
    art->rules.ability_cost[2] = -4;
    art->rules.ability_cost[3] = -4;
    art->rules.ability_cost[4] = -4;
    art->rules.ability_cost[9] = 3;
    return art;
}

// A point inside the box of the given ability.
render::Point ability_at(std::size_t index) {
    for (const ui::CustomOption& o : ui::custom_options()) {
        if (o.kind == ui::CustomOptionKind::ability && o.index == index) {
            return {o.box.x + 2, o.box.y + 2};
        }
    }
    return {0, 0};
}

}  // namespace

TEST_CASE("custom race: refusals open a box that any key closes, the name field edits, C and A act", "[ui][newgame]") {
    int accepted = 0;
    ui::CustomRaceScreen screen(custom_art(), sim::CustomRace{}, [&](const auto&, const std::string&) {
        ++accepted;
        return ui::Transition::quit();
    });
    openmoo2::test::walk_held(screen);
    screen.handle(click_down(ability_at(2)));
    screen.handle(click_down(ability_at(3)));
    CHECK(screen.state().warning.empty());
    // the third penalty goes beyond 10 picks given back: refused, the box shows the state with the click applied
    screen.handle(click_down(ability_at(4)));
    CHECK(screen.state().warning == "limit");
    CHECK(screen.state().race.ability[4]);
    screen.handle(click_down(ability_at(5)));  // closes the box (and does nothing else)
    CHECK(screen.state().warning.empty());
    CHECK_FALSE(screen.state().race.ability[4]);
    CHECK_FALSE(screen.state().race.ability[5]);
    // rock_eater: food clicks are refused afterwards
    screen.handle(click_down(ability_at(9)));
    CHECK(screen.state().race.ability[9]);
    const auto food = ui::custom_options()[3];  // a food group option
    REQUIRE(food.group == 1);
    screen.handle(click_down({food.box.x + 2, food.box.y + 2}));
    CHECK(screen.state().warning == "food");
    screen.handle(key(ui::Key::enter));
    // C clears; the name field edits only after a click on it
    screen.handle(key(ui::Key::character, 'c'));
    CHECK_FALSE(screen.state().race.ability[2]);
    const std::string before = screen.state().name;
    screen.handle(key(ui::Key::character, 'x'));
    CHECK(screen.state().name == before);
    screen.handle(click_down({300, 20}));
    CHECK(screen.state().editing_name);
    for (int i = 0; i < 30; ++i) {
        screen.handle(key(ui::Key::character, 'x'));
    }
    CHECK(screen.state().name.size() == 14);  // as the original (#801); 8 pixels each: 152 allows 19
    screen.handle(key(ui::Key::backspace));
    CHECK(screen.state().name.size() == 13);
    screen.handle(click_down({10, 200}));
    CHECK_FALSE(screen.state().editing_name);
    // A accepts (10 picks left here: allowed, also with any name)
    CHECK(screen.handle(key(ui::Key::character, 'a')).kind == ui::Transition::Kind::quit);
    CHECK(accepted == 1);
    // CLEAR and ACCEPT have a pressed picture and act on the click the screen stack sends when they are let go
    const auto held = screen.held_buttons();
    CHECK(held.size() == ui::custom_options().size() + 3);
    CHECK(held.back().picture != nullptr);
    CHECK(held.back().field.contains(ui::kCustomAcceptAt));
    CHECK(screen.handle(click_down(ui::kCustomAcceptAt)).kind == ui::Transition::Kind::quit);
    CHECK(accepted == 2);
    screen.handle(click_down({131, 20}));  // the bar around the name is not part of its field
    CHECK_FALSE(screen.state().editing_name);
}

// Any click closes a box over the sheet; a right one opened the help of what lies behind it.
TEST_CASE("custom race: a right click on a warning closes it and opens no help (#1326)", "[ui][newgame][help]") {
    ui::ScreenStack stack;
    auto owned = std::make_unique<ui::CustomRaceScreen>(
        custom_art(), sim::CustomRace{}, [](const auto&, const std::string&) { return ui::Transition::stay(); });
    const ui::CustomRaceScreen& screen = *owned;
    for (const std::size_t penalty : {2U, 3U, 4U}) {
        owned->handle(click_down(ability_at(penalty)));
    }
    stack.push(std::move(owned));
    int opened = 0;
    stack.set_help_opener([&opened](std::size_t, ui::HelpLook) -> std::unique_ptr<ui::Screen> {
        ++opened;
        return nullptr;
    });
    ui::InputEvent right = click_down(ability_at(5));
    right.button = ui::MouseButton::right;
    REQUIRE(screen.state().warning == "limit");
    stack.handle(right);
    CHECK(screen.state().warning.empty());
    CHECK(opened == 0);
    stack.handle(right);
    CHECK(opened == 1);
}

// Enlarged, the refusal covers the options and the buttons (#1603).
TEST_CASE("custom race: the click that closes a refusal takes no option", "[ui][newgame][access]") {
    const bool large = GENERATE(false, true);
    const bool original = GENERATE(false, true);
    CAPTURE(large, original);
    ui::set_access_look({.large_boxes = large});
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    auto art = std::make_shared<ui::CustomRaceArt>(*custom_art());
    if (large) {
        art->warning_box = std::make_shared<ui::WarningBoxArt>();
    }
    auto owned = std::make_unique<ui::CustomRaceScreen>(
        art, sim::CustomRace{}, [](const auto&, const std::string&) { return ui::Transition::quit(); });
    const ui::CustomRaceScreen& screen = *owned;
    for (const std::size_t penalty : {2U, 3U, 4U}) {
        owned->handle(click_down(ability_at(penalty)));
    }
    REQUIRE(screen.state().warning == "limit");
    stack.push(std::move(owned));
    const auto click = [&](render::Point at) {
        ui::InputEvent e = click_down(at);
        stack.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    };
    click(ability_at(5));
    CHECK(screen.state().warning.empty());
    CHECK_FALSE(screen.state().race.ability[5]);
    click(ability_at(5));  // the next click counts again
    CHECK(screen.state().race.ability[5]);
    ui::set_access_look({});
}

TEST_CASE("picks again: no help while the introduction or a warning is open (#1326)", "[ui][newgame][help]") {
    auto art = std::make_shared<ui::PicksAgainArt>();
    auto sheet = std::make_shared<ui::CustomRaceArt>(*custom_art());
    sheet->rules.stat_cost[1][1] = 1;  // a food bonus
    art->sheet = sheet;
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    ui::PicksAgainScreen screen(art, sim::CustomRace{}, {});
    CHECK(screen.help().areas.empty());
    screen.handle(key(ui::Key::escape));
    CHECK_FALSE(screen.help().areas.empty());
    screen.handle(click_down(ability_at(9)));  // rock_eater: no food picks beside it
    const auto food = ui::custom_options()[4];
    REQUIRE(food.group == 1);
    screen.handle(click_down({food.box.x + 2, food.box.y + 2}));
    REQUIRE(screen.warning() == "food");
    CHECK(screen.help().areas.empty());
    screen.handle(click_down(ability_at(5)));
    CHECK(screen.warning().empty());
    CHECK_FALSE(screen.help().areas.empty());
}

// Options art with pictures that can be drawn.
std::shared_ptr<const ui::NewGameOptionsArt> drawable_options_art() {
    auto art = std::make_shared<ui::NewGameOptionsArt>(*options_art());
    art->frame = block(640, 480);
    art->backdrop = block(8, 8);
    for (auto& picture : art->pictures) {
        picture = block(8, 8, 5);
    }
    for (auto& row : art->switches) {
        for (auto& s : row) {
            s = block(8, 8, 6);
        }
    }
    art->fonts = std::make_shared<render::FontSet>();
    return art;
}

TEST_CASE("main menu: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][newgame][speed]") {
    speed_test::check_screen_speed([] { return std::make_unique<ui::MainMenuScreen>(drawable_menu_art(), nullptr); });
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::NewGameOptionsScreen>(drawable_options_art(), nullptr); });
}

TEST_CASE("options screen: another language and other stars, chosen with F10, count at once (#912)", "[ui][newgame]") {
    ui::NewGameOptionsScreen screen(options_art(), nullptr);
    std::pair<Language, sim::GalaxyOptions> now{Language::english, {}};
    screen.offer_more_empires(std::make_shared<sim::EmpireRoom>(), now.second, now.first);
    screen.follow([&now] { return now; });
    for (int i = 0; i < 8; ++i) {
        screen.handle(click_down({168, 300}));
    }
    for (int i = 0; i < 3; ++i) {
        screen.handle(click_down({325, 155}));  // the smallest galaxy
    }
    const render::Point size{325, 155};  // the tooltip there tells why the number went down
    CHECK(screen.tooltip(size) == "Only 8 empires have room here, so there are now 8 instead of 13.");
    now.first = Language::german;
    ui::Surface surface;
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {5, 5}));
    CHECK(screen.tooltip(size) == "Hier haben nur 8 Reiche Platz, darum sind es jetzt 8 statt 13.");
    now.second.stars_percent = 150;
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {5, 5}));
    CHECK(screen.state().settings.players == 13);
    CHECK(screen.tooltip(size).empty());
}

TEST_CASE("options screen: fewer stars chosen behind the page count at the next size, too (#1992)", "[ui][newgame]") {
    // The largest galaxy holds thirteen empires with all stars and with half of them, the smallest eight or three.
    for (const bool random : {false, true}) {
        CAPTURE(random);
        sim::NewGameSettings accepted;
        ui::NewGameOptionsScreen screen(options_art(), [&](const sim::NewGameSettings& s) {
            accepted = s;
            return ui::Transition::stay();
        });
        std::pair<Language, sim::GalaxyOptions> now{Language::english, {}};
        const auto room = std::make_shared<sim::EmpireRoom>();
        screen.offer_more_empires(room, now.second, now.first);
        screen.follow([&now] { return now; });
        for (int i = 0; i < 20 && screen.state().settings.galaxy_size != 3; ++i) {
            screen.handle(click_down({325, 155}));
        }
        REQUIRE(screen.state().settings.galaxy_size == 3);
        for (int i = 0;
             i < 20 && (random ? !screen.state().settings.random_players : screen.state().settings.players != 8); ++i) {
            screen.handle(click_down({168, 300}));
        }
        now.second.stars_percent = 50;
        screen.tick();
        for (int i = 0; i < 20 && screen.state().settings.galaxy_size != 0; ++i) {
            screen.handle(click_down({325, 155}));
        }
        REQUIRE(screen.state().settings.galaxy_size == 0);
        CHECK(room->most == 3);
        CHECK(screen.state().settings.players <= 3);
        screen.handle(click_down({480, 403}));  // ACCEPT
        CHECK(accepted.players <= 3);
        CHECK(accepted.random_players == random);
    }
}

TEST_CASE("options screen: a number of empires chosen in the Rules window shows when the page is back",
          "[ui][newgame]") {
    sim::NewGameSettings accepted;
    ui::NewGameOptionsScreen screen(options_art(), [&](const sim::NewGameSettings& s) {
        accepted = s;
        return ui::Transition::stay();
    });
    const auto room = std::make_shared<sim::EmpireRoom>();
    screen.offer_more_empires(room, {}, Language::english);
    screen.follow([] { return std::pair{Language::english, sim::GalaxyOptions{}}; });
    const auto before = screen.state().settings.players;
    screen.tick();
    CHECK(screen.state().settings.players == before);
    room->wanted = before == 3 ? 4 : 3;
    screen.tick();
    CHECK(screen.state().settings.players == room->wanted);
    CHECK_FALSE(screen.state().settings.random_players);
    room->random = true;
    screen.tick();
    CHECK(screen.state().settings.random_players);
    CHECK(screen.state().settings.players == room->most);
}

TEST_CASE("name fields: Ctrl and Backspace empty the field, at any time (#1398)", "[ui][newgame]") {
    ui::InputEvent all = key(ui::Key::backspace);
    all.ctrl = true;
    ui::RulerNameScreen ruler(ruler_art(), "Ab", nullptr);
    ruler.handle(key(ui::Key::character, 'c'));
    ruler.handle(key(ui::Key::character, 'd'));
    ruler.handle(key(ui::Key::backspace));
    REQUIRE(ruler.state().name.size() > 1);
    ruler.handle(all);
    CHECK(ruler.state().name.empty());
    // The home star's name goes the same way through NameField.
    for (const bool original : {true, false}) {
        ui::NameField field;
        field.original = original;
        field.first_key = false;
        std::string name = "abc";
        field.backspace(name, false);
        CHECK(name == "ab");
        field.backspace(name, true);
        CHECK(name.empty());
        field.backspace(name, true);  // nothing left
        CHECK(name.empty());
    }
}

// ---- the text field of the Remake (#1459) ------------------------------------------------------------------------

TEST_CASE("ruler's and star's name: cursor, marking and clipboard in the Remake, none of it in Classic",
          "[ui][newgame][text-edit]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<std::string> taken;
        const auto take = [&](const std::string& name) {
            taken.push_back(name);
            return ui::Transition::stay();
        };
        // `left`: where the first letter stands; the font has 8 pixels a letter.
        const auto check = [&](test::FieldStack& f, auto& screen, render::Point left) {
            screen.set_original_field(classic);
            f.key(ui::Key::left);
            f.type("x");
            CHECK(screen.state().name == (classic ? "Abcx" : "Abxc"));
            f.key(ui::Key::home);
            f.key(ui::Key::right, true);
            f.ctrl('c');
            CHECK(f.clipboard == (classic ? "" : "A"));
            if (classic) {
                f.click({left.x + 1, left.y + 5});                  // takes the name, as in the original
                CHECK(taken == std::vector<std::string>{"Abcxc"});  // and Ctrl + C was a C to the box itself
                return;
            }
            f.clipboard = "„O’B“\n";
            f.ctrl('v');
            CHECK(screen.state().name == "\"O'B\"bxc");
            f.click({left.x + 3 * 8, left.y + 5});
            CHECK(taken.empty());
            f.type("-");
            CHECK(screen.state().name == "\"O'-B\"bxc");
            f.drag({left.x, left.y + 5}, {left.x + 200, left.y + 90});  // ends on nothing, or on ACCEPT: no click there
            CHECK(taken.empty());
            f.key(ui::Key::del);
            CHECK(screen.state().name.empty());
            f.clipboard = std::string(5000, 'w');
            f.ctrl('v');
            CHECK(screen.state().name.size() <= 14);
            f.key(ui::Key::enter);
            CHECK(taken.size() == 1);
        };
        test::FieldStack ruler(classic);
        check(ruler, ruler.open<ui::RulerNameScreen>(ruler_art(), "Abc", take), ui::kRulerNameAt);
        taken.clear();
        test::FieldStack star(classic);
        check(star, star.open<ui::HomeStarPromptScreen>(prompt_art(), "Abc", take), ui::kHomePromptNameAt);
    }
}

TEST_CASE("name of an own race: with calm pictures the cursor does not blink (#1597)", "[ui][newgame][access]") {
    test::FieldStack f(false);
    auto& sheet = f.open<ui::CustomRaceScreen>(custom_art(), sim::CustomRace{}, nullptr);
    f.click({ui::kCustomNameAt.x + 100, ui::kCustomNameField.y + 5});
    REQUIRE(sheet.state().editing_name);
    const auto dark_ticks = [&] {
        int dark = 0;
        for (int i = 0; i < 200; ++i) {
            f.stack.tick();
            dark += sheet.state().cursor_on ? 0 : 1;
        }
        return dark;
    };
    CHECK(dark_ticks() > 0);
    AccessSettings calm;
    calm.calm = true;
    ui::set_access_look(calm, Language::english);
    CHECK(dark_ticks() == 0);
    ui::set_access_look({}, Language::english);
}

TEST_CASE("name of an own race: Enter and Escape end the typing in the Remake, the sheet stays",
          "[ui][newgame][text-edit]") {
    int left = 0;
    int accepted = 0;
    test::FieldStack f(false);
    auto& sheet = f.open<ui::CustomRaceScreen>(custom_art(), sim::CustomRace{}, [&](const auto&, const std::string&) {
        ++accepted;
        return ui::Transition::stay();
    });
    sheet.set_cancel([&] {
        ++left;
        return ui::Transition::stay();
    });
    const std::string before = sheet.state().name;
    const render::Point at{ui::kCustomNameAt.x + 100, ui::kCustomNameField.y + 5};
    f.click(at);
    REQUIRE(sheet.state().editing_name);
    f.ctrl('a');
    f.type("Ab?");
    f.key(ui::Key::left);
    f.type("ca");  // letters that are keys of the sheet
    CHECK(sheet.state().name == "Abca?");
    CHECK(accepted == 0);
    f.key(ui::Key::escape);
    CHECK_FALSE(sheet.state().editing_name);
    CHECK(sheet.state().name == before);
    CHECK(left == 0);
    f.click(at);
    f.type("x");
    f.key(ui::Key::enter);
    CHECK(sheet.state().name == before + "x");
    CHECK(accepted == 0);
    f.key(ui::Key::escape);
    CHECK(left == 1);
}

TEST_CASE("name of an own race: Classic types at the end only", "[ui][newgame][text-edit]") {
    test::FieldStack f(true);
    auto& sheet = f.open<ui::CustomRaceScreen>(custom_art(), sim::CustomRace{},
                                               [](const auto&, const std::string&) { return ui::Transition::stay(); });
    const std::string before = sheet.state().name;
    f.click({300, 20});
    REQUIRE(sheet.state().editing_name);
    f.key(ui::Key::left);
    f.key(ui::Key::home, true);
    f.type("x");
    CHECK(sheet.state().name == before + "x");
    f.clipboard = "yy";
    f.ctrl('v');
    CHECK(sheet.state().name.find("yy") == std::string::npos);
    f.stack.tick();
    CHECK_FALSE(sheet.state().cursor_on);  // the original shows none
}

TEST_CASE("name boxes: a marking ends when another window opens, and a ruler's name fits its save",
          "[ui][newgame][text-edit]") {
    const auto take = [](const std::string&) { return ui::Transition::stay(); };
    {
        test::FieldStack f(false);
        auto& box = f.open<ui::RulerNameScreen>(ruler_art(), "Abc", take);
        const render::Point left{ui::kRulerNameAt.x, ui::kRulerNameAt.y + 5};
        f.lose_release(left, {left.x + 24, left.y});
        f.type("x");
        CHECK(box.state().name == "xAbc");
    }
    {
        test::FieldStack f(false);
        auto& box = f.open<ui::HomeStarPromptScreen>(prompt_art(), "Abc", take);
        const render::Point left{ui::kHomePromptNameAt.x, ui::kHomePromptNameAt.y + 5};
        f.lose_release(left, {left.x + 24, left.y});
        f.type("x");
        CHECK(box.state().name == "xAbc");
    }
    {
        test::FieldStack f(false);
        auto& sheet = f.open<ui::CustomRaceScreen>(
            custom_art(), sim::CustomRace{}, [](const auto&, const std::string&) { return ui::Transition::stay(); });
        const std::string before = sheet.state().name;
        const render::Point left{ui::kCustomNameAt.x, ui::kCustomNameField.y + 5};
        f.lose_release(left, {left.x + 60, left.y});
        f.type("x");
        CHECK(sheet.state().name == "x" + before);
    }
    // Letters one pixel wide: the width would let 103 of them in, the save keeps 19 (#1459).
    auto narrow = std::make_shared<ui::RulerNameArt>(*ruler_art());
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(1);
    narrow->fonts = fonts;
    for (const bool classic : {false, true}) {
        test::FieldStack f(classic);
        auto& box = f.open<ui::RulerNameScreen>(narrow, "", take);
        box.set_original_field(classic);
        f.type(std::string(40, 'i'));
        CHECK(box.state().name.size() == (classic ? 40U : 19U));
    }
}

TEST_CASE("options screen: every choice and ACCEPT with keys alone, Classic knows none (#1420)",
          "[ui][newgame][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::optional<sim::NewGameSettings> accepted;
        auto made = std::make_unique<ui::NewGameOptionsScreen>(options_art(), [&](const sim::NewGameSettings& s) {
            accepted = s;
            return ui::Transition::stay();
        });
        const auto& now = made->state().settings;
        const sim::NewGameSettings before = now;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        if (classic) {
            walk.press({Key::down, Key::enter, Key::space, Key::tab, Key::enter});
            CHECK_FALSE(accepted);
            CHECK(now.difficulty == before.difficulty);
            CHECK(now.tactical_combat == before.tactical_combat);
            continue;
        }
        for (std::size_t k = 0; k < sim::kOptionKinds; ++k) {
            const auto kind = static_cast<sim::OptionKind>(k);
            const auto was = sim::option_index(now, kind);
            walk.choose(k);
            CHECK(sim::option_index(now, kind) != was);
        }
        walk.choose(sim::kOptionKinds);
        CHECK(now.tactical_combat != before.tactical_combat);
        CHECK(now.random_events == before.random_events);
        walk.choose(sim::kOptionKinds + 1);
        CHECK(now.random_events != before.random_events);
        walk.choose(sim::kOptionKinds + 2);
        CHECK(now.antarans != before.antarans);
        CHECK_FALSE(accepted);
        walk.choose(sim::kOptionKinds + 4);
        REQUIRE(accepted);
        CHECK(accepted->antarans == now.antarans);
        walk.choose(sim::kOptionKinds + 3);  // CANCEL
        CHECK((walk.stack.finished() || walk.stack.fading()));
    }
}

TEST_CASE("options screen: the mark begins on ACCEPT (#1420)", "[ui][newgame][mark]") {
    int accepted = 0;
    openmoo2::test::KeyWalk walk(
        std::make_unique<ui::NewGameOptionsScreen>(options_art(), [&](const sim::NewGameSettings&) {
            ++accepted;
            return ui::Transition::stay();
        }));
    walk.press({ui::Key::down, ui::Key::enter});
    CHECK(accepted == 1);
}

TEST_CASE("race selection: a free race with keys alone, taken ones are passed over (#1420)", "[ui][newgame][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<int> chosen;
        auto made = std::make_unique<ui::RaceSelectScreen>(race_art(), [&](std::uint8_t race) {
            chosen.push_back(race);
            return ui::Transition::stay();
        });
        const auto& state = made->state();
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        walk.press({Key::down});
        if (classic) {
            walk.press({Key::enter, Key::down, Key::space});
            CHECK(chosen.empty());
            continue;
        }
        CHECK(state.highlight != ui::kDefaultRaceHighlight);  // that one is lit from the start: the first arrow moves
        walk.press({Key::up});
        CHECK(state.highlight == ui::kDefaultRaceHighlight);
        walk.press({Key::enter});
        CHECK(chosen == std::vector<int>{static_cast<int>(ui::kDefaultRaceHighlight)});
        const std::size_t places = walk.stack.top()->mark_fields().places.size();
        CHECK(places == ui::kRaceButtons);
        chosen.clear();
        for (std::size_t p = 0; p < places; ++p) {
            walk.choose(p);
            CHECK(state.highlight == p);  // its portrait and words
        }
        CHECK(chosen == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13});
    }
}

TEST_CASE("banner screen: only the free banners, with keys alone (#1420)", "[ui][newgame][mark]") {
    auto art = std::make_shared<ui::BannerArt>();
    art->banners.assign(sim::kBannerCount, block(84, 94));
    std::vector<int> chosen;
    auto made = std::make_unique<ui::BannerScreen>(art, [&](std::uint8_t colour) {
        chosen.push_back(colour);
        return ui::Transition::stay();
    });
    ui::BannersTaken taken{};
    taken[0] = taken[5] = true;
    made->set_seat(taken, {});
    openmoo2::test::KeyWalk walk(std::move(made));
    for (std::size_t p = 0; p < sim::kBannerCount - 2; ++p) {
        walk.choose(p);
    }
    CHECK(chosen == std::vector<int>{1, 2, 3, 4, 6, 7});
}

TEST_CASE("custom race: picks, the name and ACCEPT with keys alone (#1420)", "[ui][newgame][mark]") {
    using ui::Key;
    std::string named;
    int accepted = 0;
    auto made = std::make_unique<ui::CustomRaceScreen>(custom_art(), sim::CustomRace{},
                                                       [&](const auto&, const std::string& name) {
                                                           ++accepted;
                                                           named = name;
                                                           return ui::Transition::stay();
                                                       });
    const auto& state = made->state();
    openmoo2::test::KeyWalk walk(std::move(made));
    const auto place_of = [](std::size_t ability) {
        std::size_t n = 0;
        for (const ui::CustomOption& o : ui::custom_options()) {
            if (o.kind == ui::CustomOptionKind::ability && o.index == ability) {
                break;
            }
            ++n;
        }
        return n;
    };
    walk.choose(place_of(2));
    CHECK(state.race.ability[2]);
    walk.choose(place_of(2));
    CHECK_FALSE(state.race.ability[2]);
    walk.choose(place_of(2));
    walk.choose(place_of(3));
    walk.choose(place_of(4));
    REQUIRE(state.warning == "limit");
    CHECK_FALSE(walk.stack.marked_place());
    walk.press({Key::enter});  // closes the box and presses nothing
    CHECK(state.warning.empty());
    CHECK_FALSE(state.race.ability[4]);
    CHECK(walk.stack.top()->marked() == place_of(4));
    // The name: pressed, typed, left with Enter; letters mean C and A again.
    const std::size_t name = ui::custom_options().size();
    walk.choose(name);
    REQUIRE(state.editing_name);
    walk.letter('c');
    walk.press({Key::space});
    walk.letter('a');
    CHECK(state.name == "c a");
    walk.press({Key::enter});
    CHECK_FALSE(state.editing_name);
    CHECK(state.race.ability[2]);
    walk.choose(name + 1);  // CLEAR
    CHECK_FALSE(state.race.ability[2]);
    walk.choose(name + 2);
    CHECK((accepted == 1 || state.warning == "picks"));
    if (accepted == 1) {
        CHECK(named == "c a");
    }
}

TEST_CASE("picks again: chosen and accepted with keys alone in the Remake (#1420)", "[ui][newgame][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::PicksAgainArt>();
        art->sheet = custom_art();
        art->notice = std::make_shared<ui::NoticeBoxArt>();
        int accepted = 0;
        auto made = std::make_unique<ui::PicksAgainScreen>(art, sim::CustomRace{}, [&](const auto&) {
            ++accepted;
            return ui::Transition::stay();
        });
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        CHECK(screen.mark_fields().places.empty());  // the introduction
        walk.press({Key::escape});
        const std::size_t places = screen.mark_fields().places.size();
        CHECK(places == ui::custom_options().size() - 4 + 1);
        const auto lines = screen.mark_fields().lit_rows;  // each line lights up alone and whole
        REQUIRE(lines.size() == places - 1);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            CHECK(screen.mark_fields().row_of(screen.mark_fields().places[i]) == lines[i]);
            for (std::size_t k = 0; k < i; ++k) {
                CHECK(render::intersect(lines[i], lines[k]).empty());
            }
        }
        if (classic) {
            walk.press({Key::down, Key::tab, Key::enter, Key::space});
            CHECK(accepted == 0);
            continue;
        }
        // The first ability with a price: 27 lines of the groups stand before the abilities.
        walk.choose(27 + 9);
        CHECK(screen.state().race().ability[9]);
        walk.choose(27 + 9);
        CHECK_FALSE(screen.state().race().ability[9]);
        walk.choose(places - 1);
        CHECK((accepted == 1 || !screen.warning().empty()));
    }
}

// The mark presses the middle of the field, which is no letter somebody has pointed at.
TEST_CASE("custom race: a long name opened with keys has its cursor at the end (#1420, #1459)",
          "[ui][newgame][mark][text-edit]") {
    test::FieldStack f(false);
    auto art = std::make_shared<ui::CustomRaceArt>(*custom_art());
    auto fonts = std::make_shared<render::FontSet>();
    for (auto& face : fonts->faces) {
        face.advance.fill(8);
    }
    art->fonts = fonts;
    const auto& screen = f.open<ui::CustomRaceScreen>(
        art, sim::CustomRace{}, [](const auto&, const std::string&) { return ui::Transition::stay(); });
    const render::Rect field = ui::kCustomNameField;
    f.click({field.x + 30, field.y + 5});
    REQUIRE(screen.state().editing_name);
    f.type("constellation");
    f.key(ui::Key::enter);
    REQUIRE_FALSE(screen.state().editing_name);
    const std::string before = screen.state().name;
    REQUIRE(before.size() > 10);
    const auto places = screen.mark_fields().places;
    f.key(ui::Key::tab);
    for (std::size_t n = 0; n < places.size() && !(places[f.stack.top()->marked().value()] == field); ++n) {
        f.key(ui::Key::tab);
    }
    REQUIRE(places[f.stack.top()->marked().value()] == field);
    f.key(ui::Key::enter);
    REQUIRE(screen.state().editing_name);
    f.key(ui::Key::backspace);
    CHECK(screen.state().name == before.substr(0, before.size() - 1));
}

TEST_CASE("custom race: Enter and Escape end the typing of the name in Classic and in the Remake (#1420)",
          "[ui][newgame][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        for (const Key end : {Key::enter, Key::escape}) {
            CAPTURE(classic, end == Key::enter);
            sim::CustomRace race;
            race.ability[2] = true;
            auto made = std::make_unique<ui::CustomRaceScreen>(
                custom_art(), race, [](const auto&, const std::string&) { return ui::Transition::stay(); });
            const auto& state = made->state();
            openmoo2::test::KeyWalk walk(std::move(made), classic);
            const auto pointer = [&](ui::InputEvent::Type type, render::Point at) {
                ui::InputEvent e;
                e.type = type;
                e.pos = at;
                e.button = ui::MouseButton::left;
                walk.stack.handle(e);
            };
            const std::string before = state.name;
            const render::Point name{ui::kCustomNameField.x + 40, ui::kCustomNameField.y + 5};
            pointer(ui::InputEvent::Type::mouse_move, name);
            pointer(ui::InputEvent::Type::mouse_down, name);
            pointer(ui::InputEvent::Type::mouse_up, name);
            REQUIRE(state.editing_name);
            walk.letter('x');
            const std::string typed = end == Key::enter ? state.name : before;
            REQUIRE(state.name == before + "x");
            walk.press({end});
            CHECK_FALSE(state.editing_name);
            REQUIRE_FALSE(walk.stack.finished());  // Escape goes back only when nobody types
            walk.letter('z');
            CHECK(state.name == typed);
            CHECK(state.race.ability[2]);
            walk.letter('c');  // a command again, seen in the original
            CHECK_FALSE(state.race.ability[2]);
        }
    }
}

TEST_CASE("lost press: main menu, names, race and picks (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.acts = [&acts] { return acts; }};
    for (const bool opening : {false, true}) {
        lost_press::check<ui::MainMenuScreen>(
            [&] {
                auto out = std::make_unique<ui::MainMenuScreen>(drawable_menu_art(), [&acts](ui::MenuButton) {
                    ++acts;
                    return ui::Transition::stay();
                });
                if (opening) {
                    out->start_opening(nullptr, false);
                }
                return out;
            },
            more);
    }
    // Their made-up letters cannot be drawn; marking letters: tests/ui/text_edit_test.cpp.
    lost_press::More plain = more;
    plain.shows = lost_press::nothing;
    const auto take = [&acts](const std::string&) {
        ++acts;
        return ui::Transition::pop();
    };
    lost_press::check<ui::RulerNameScreen>(
        [&] { return std::make_unique<ui::RulerNameScreen>(ruler_art(), "Ab", take); }, plain);
    lost_press::check<ui::HomeStarPromptScreen>(
        [&] { return std::make_unique<ui::HomeStarPromptScreen>(prompt_art(), "Ab", take); }, plain);
    lost_press::check<ui::CustomRaceScreen>(
        [&] {
            return std::make_unique<ui::CustomRaceScreen>(custom_art(), sim::CustomRace{},
                                                          [&acts](const auto&, const std::string&) {
                                                              ++acts;
                                                              return ui::Transition::pop();
                                                          });
        },
        plain);
    auto again = std::make_shared<ui::PicksAgainArt>();
    again->sheet = custom_art();
    again->notice = std::make_shared<ui::NoticeBoxArt>();
    lost_press::check<ui::PicksAgainScreen>(
        [&] {
            auto out = std::make_unique<ui::PicksAgainScreen>(again, sim::CustomRace{}, [&acts](const auto&) {
                ++acts;
                return ui::Transition::pop();
            });
            (void)out->handle(key(ui::Key::escape));  // the introduction
            return out;
        },
        plain);
}

TEST_CASE("game options: only the Italian original calls the smallest galaxy medium (#1613)",
          "[ui][newgame][language]") {
    auto table = std::make_shared<formats::StringTable>();
    table->strings.assign(600, "other");
    table->strings[480] = "small";
    table->strings[371] = "middlo";
    ui::OptionTexts texts;
    texts.e = table;
    sim::NewGameSettings settings;
    settings.galaxy_size = 0;
    CHECK(texts.value_text(settings, sim::OptionKind::galaxy_size) == "small");
    texts.small_reads_medium = true;
    CHECK(texts.value_text(settings, sim::OptionKind::galaxy_size) == "middla");
    settings.galaxy_size = 1;
    CHECK(texts.value_text(settings, sim::OptionKind::galaxy_size) == "middlo");
}

TEST_CASE("picks again: ACCEPT binds, the introduction only tells", "[ui][newgame]") {
    auto art = std::make_shared<ui::PicksAgainArt>();
    art->sheet = custom_art();
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    ui::PicksAgainScreen screen(art, sim::CustomRace{}, {});
    CHECK_FALSE(screen.binding_question());
    (void)screen.handle(key(ui::Key::escape));
    CHECK(screen.binding_question());
}

namespace {
// The race sheet with its red box open, on a stack in one of the two modes.
struct RefusedRace {
    ui::ScreenStack stack{};
    int accepted = 0;
    const ui::CustomRaceScreen* screen = nullptr;

    explicit RefusedRace(bool classic) {
        stack.set_original_keys([classic] { return classic; });
        auto owned = std::make_unique<ui::CustomRaceScreen>(custom_art(), sim::CustomRace{},
                                                            [this](const auto&, const std::string&) {
                                                                ++accepted;
                                                                return ui::Transition::stay();
                                                            });
        screen = owned.get();
        for (const std::size_t penalty : {2U, 3U, 4U}) {
            owned->handle(click_down(ability_at(penalty)));
        }
        REQUIRE(screen->state().warning == "limit");
        stack.push(std::move(owned));
    }
    void click(render::Point at) {
        ui::InputEvent e = click_down(at);
        stack.handle(e);
        CHECK(screen->state().warning == "limit");  // the box goes when the button is let go
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    }
    [[nodiscard]] bool open() const { return !screen->state().warning.empty(); }
};
}  // namespace

// Looked up in the original (2026-12-28): the box is one field over the whole screen.
TEST_CASE("custom race: the click that closes the refusal does nothing below it (#2054)", "[ui][newgame]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        for (const render::Point below : {ability_at(4), ability_at(5), ui::kCustomAcceptAt, ui::kCustomClearAt}) {
            CAPTURE(below.x, below.y);
            RefusedRace race(classic);
            race.click({below.x + 1, below.y + 1});
            CHECK_FALSE(race.open());
            const auto& picks = race.screen->state().race.ability;
            CHECK((picks[2] && picks[3] && !picks[4] && !picks[5]));
            CHECK(race.accepted == 0);
        }
    }
    RefusedRace by_key(true);  // Enter clicks at the pointer
    ui::InputEvent move = click_down(ability_at(4));
    move.type = ui::InputEvent::Type::mouse_move;
    by_key.stack.handle(move);
    by_key.stack.handle(key(ui::Key::enter));
    CHECK_FALSE(by_key.open());
}

TEST_CASE("custom race: in Classic only Escape, Enter and F1 to F10 close the refusal (#2055)",
          "[ui][newgame][classic]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        const auto closes = [classic](const ui::InputEvent& e) {
            RefusedRace race(classic);
            for (int press = 0; press < 2 && race.open(); ++press) {  // the first one may come too soon in the Remake
                for (int n = 0; n < ui::kMarkRestTicks; ++n) {
                    race.stack.tick();
                }
                race.stack.handle(e);
            }
            return !race.open();
        };
        for (const ui::InputEvent& e :
             {key(ui::Key::character, 'x'), key(ui::Key::character, 'a'), key(ui::Key::space), key(ui::Key::up)}) {
            CHECK(closes(e) == !classic);  // in the Remake any key
        }
        ui::InputEvent f1 = key(ui::Key::function);
        f1.number = 1;
        CHECK(closes(f1));
        CHECK(closes(key(ui::Key::escape)));
    }
    // It sounds as the click on it; ACCEPT below hears no letter.
    const RefusedRace race(true);
    CHECK(race.screen->key_sound(key(ui::Key::escape)) == ui::ClickSound::field);
    CHECK(race.screen->key_sound(key(ui::Key::character, 'a')) == ui::ClickSound::none);
}

TEST_CASE("picks again: in Classic no letter closes its boxes (#2055)", "[ui][newgame][classic]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::PicksAgainArt>();
        auto sheet = std::make_shared<ui::CustomRaceArt>(*custom_art());
        sheet->buttons[1] = std::make_shared<render::Sprite>(render::Sprite{.size = {67, 21}});
        art->sheet = sheet;
        art->notice = std::make_shared<ui::NoticeBoxArt>();
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        auto owned = std::make_unique<ui::PicksAgainScreen>(art, sim::CustomRace{}, nullptr);
        const ui::PicksAgainScreen& screen = *owned;
        stack.push(std::move(owned));
        CHECK(screen.key_sound(key(ui::Key::escape)) == ui::ClickSound::field);
        stack.handle(key(ui::Key::character, 'x'));
        CHECK(screen.help().areas.empty() == classic);  // the introduction is still open
        stack.handle(key(ui::Key::escape));
        CHECK_FALSE(screen.help().areas.empty());
        CHECK(screen.key_sound(key(ui::Key::escape)) == ui::ClickSound::none);
    }
}

// A grey line of the original's main menu has no field (2026-12-28, without a single save).
TEST_CASE("main menu: the keys of grey lines are silent (#2066)", "[ui][newgame][classic]") {
    ui::MainMenuScreen menu(menu_art(), [](ui::MenuButton) { return ui::Transition::stay(); });
    for (const auto& [button, letter] :
         {std::pair{ui::MenuButton::continue_game, 'c'}, {ui::MenuButton::load_game, 'l'}}) {
        CAPTURE(letter);
        CHECK(menu.key_sound(key(ui::Key::character, letter)) == ui::ClickSound::none);
        menu.set_enabled(button, true);
        CHECK(menu.key_sound(key(ui::Key::character, letter)) == ui::ClickSound::field);
    }
    CHECK(menu.key_sound(key(ui::Key::character, 'n')) == ui::ClickSound::field);
}

// The Remake's right button never closed the introduction; Classic's does, when it is let go (#2437).
TEST_CASE("picks again: the introduction closes with Classic's right button only", "[ui][newgame][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    auto art = std::make_shared<ui::PicksAgainArt>();
    art->sheet = custom_art();
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        auto made = std::make_unique<ui::PicksAgainScreen>(art, sim::CustomRace{}, ui::PicksAgainScreen::Accept{});
        const ui::PicksAgainScreen& screen = *made;
        stack.push(std::move(made));
        mouse_part(stack, Type::mouse_down, {300, 200}, ui::MouseButton::right);
        CHECK(screen.help().areas.empty());  // the introduction is open
        mouse_part(stack, Type::mouse_up, {300, 200}, ui::MouseButton::right);
        CHECK(screen.help().areas.empty() == !classic);
    }
}

TEST_CASE("name fields: the mouse reaches the last letters of the longest name in the Remake (#2570)",
          "[ui][newgame][text-edit]") {
    const std::string letters = "abcdefghijklmn";
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<std::string> taken;
        const auto take = [&](const std::string& name) {
            taken.push_back(name);
            return ui::Transition::stay();
        };
        // The cursor goes to the start, then a click behind the last letter and Backspace: that letter is gone.
        const auto check = [&](test::FieldStack& f, auto& screen, const std::string& name, render::Point end) {
            screen.set_original_field(classic);
            f.key(ui::Key::home);
            f.click(end);
            CHECK(taken.empty());  // in Classic a click on the field would take the name, this is beside it
            if (!classic) {
                f.key(ui::Key::backspace);
                CHECK(screen.state().name == name.substr(0, name.size() - 1));
                f.click({end.x - 16, end.y}, 2);  // twice: the whole word
                f.type("z");
                CHECK(screen.state().name == "z");
            }
        };
        const std::string shorter = letters.substr(0, 13);  // 104 pixels, the most the ruler's box takes
        test::FieldStack ruler(classic);
        check(ruler, ruler.open<ui::RulerNameScreen>(ruler_art(), shorter, take), shorter,
              {ui::kRulerNameAt.x + 13 * 8, ui::kRulerNameAt.y + 5});
        test::FieldStack star(classic);
        check(star, star.open<ui::HomeStarPromptScreen>(prompt_art(), letters, take), letters,
              {ui::kHomePromptNameAt.x + 14 * 8, ui::kHomePromptNameAt.y + 5});

        // An own race: 13 letters of 11 pixels.
        auto art = std::make_shared<ui::CustomRaceArt>(*custom_art());
        auto fonts = std::make_shared<render::FontSet>();
        fonts->faces[4].advance.fill(11);
        art->fonts = fonts;
        test::FieldStack f(classic);
        auto& sheet = f.open<ui::CustomRaceScreen>(art, sim::CustomRace{}, nullptr);
        f.click({ui::kCustomNameAt.x + 2, ui::kCustomNameAt.y + 5});
        REQUIRE(sheet.state().editing_name);
        for (int n = 0; n < 20; ++n) {
            f.key(ui::Key::backspace);
        }
        f.type(shorter);
        REQUIRE(sheet.state().name == shorter);
        f.click({ui::kCustomNameAt.x + 13 * 11 - 1, ui::kCustomNameAt.y + 5});
        CHECK(sheet.state().editing_name == !classic);
    }
}
