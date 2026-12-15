// The new-game screens' behaviour with synthetic pictures (the pixel comparison with captures is
// new_game_data_test.cpp): hover, press and release, cycling, accept, cancel, race choice.
#include "openmoo2/ui/new_game_screens.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour = 9) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), colour);
    return s;
}

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton b = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = b;
    return e;
}

ui::InputEvent click_down(render::Point p) {
    return mouse(ui::InputEvent::Type::mouse_down, p);
}
ui::InputEvent click_up(render::Point p) {
    return mouse(ui::InputEvent::Type::mouse_up, p);
}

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
    // pressed on one button, released on another: nothing happens
    menu.handle(click_down(new_game));
    menu.handle(click_up({450, 245}));
    CHECK(actions.empty());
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

TEST_CASE("options screen: accept hands over the settings, cancel closes the screen", "[ui][newgame]") {
    std::optional<sim::NewGameSettings> accepted;
    ui::NewGameOptionsScreen screen(options_art(), [&](const sim::NewGameSettings& s) {
        accepted = s;
        return ui::Transition::quit();
    });
    screen.handle(click_down({168, 155}));  // difficulty 1
    // the button looks pressed while the mouse button is held
    screen.handle(click_down({480, 403}));
    REQUIRE(screen.state().pressed_button.has_value());
    CHECK(*screen.state().pressed_button == 1);
    const auto t = screen.handle(click_up({480, 403}));
    CHECK(t.kind == ui::Transition::Kind::quit);
    REQUIRE(accepted.has_value());
    CHECK(accepted->difficulty == 1);
    CHECK_FALSE(screen.state().pressed_button.has_value());
    // released beside the button: no action
    accepted.reset();
    screen.handle(click_down({480, 403}));
    CHECK(screen.handle(click_up({300, 300})).kind == ui::Transition::Kind::stay);
    CHECK_FALSE(accepted.has_value());
    // cancel pops
    screen.handle(click_down({160, 400}));
    CHECK(screen.handle(click_up({160, 400})).kind == ui::Transition::Kind::pop);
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
