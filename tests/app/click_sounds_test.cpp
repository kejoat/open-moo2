// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When a click is heard (#1827): Classic when the button is let go, for what lies under the pointer then, as in the
// original; the Remake at the press. A made-up window, no game data.
#include "openmoo2/app/click_sounds.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using ui::ClickSound;
using Type = ui::InputEvent::Type;

namespace {

constexpr render::Rect kButton{100, 100, 80, 20};
constexpr render::Point kOnButton{110, 110}, kBeside{400, 400};

// A window with one button; on request any press closes it.
class Window final : public ui::Screen {
public:
    explicit Window(std::string name, bool closes = false) : name_(std::move(name)), closes_(closes) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        if (name_ == "question") {
            return 1;
        }
        return std::nullopt;
    }
    ui::Transition handle(const ui::InputEvent& event) override {
        if (name_ == "ask" && event.type == Type::mouse_down) {
            return ui::Transition::push(std::make_unique<Window>("question"));
        }
        return closes_ && event.type == Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}
    [[nodiscard]] ClickSound click_sound(render::Point at) const override {
        return closes_ ? ClickSound::field : kButton.contains(at) ? ClickSound::button : ClickSound::none;
    }

private:
    std::string name_;
    bool closes_;
};

struct Play {
    ui::ScreenStack stack{};
    app::ClickSounds sounds{};
    bool classic = true;

    explicit Play(bool as_classic, const std::string& name = "window") : classic(as_classic) {
        stack.push(std::make_unique<Window>(name));
    }
    // One event as the program sends it: first its sound, then the screens.
    ClickSound send(Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left, int clicks = 1) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
        e.clicks = clicks;
        const ClickSound heard = sounds.heard(e, stack, classic);
        stack.handle(e);
        return heard;
    }
};

}  // namespace

TEST_CASE("click sounds: Classic sounds when the button is let go, the Remake at the press (#1827)", "[app][audio]") {
    Play classic(true);
    CHECK(classic.send(Type::mouse_down, kOnButton) == ClickSound::none);
    CHECK(classic.send(Type::mouse_up, kOnButton) == ClickSound::button);
    // Pulled off the button nothing happens and nothing sounds; let go on it from beside, it is clicked.
    CHECK(classic.send(Type::mouse_down, kOnButton) == ClickSound::none);
    CHECK(classic.send(Type::mouse_move, kBeside) == ClickSound::none);
    CHECK(classic.send(Type::mouse_up, kBeside) == ClickSound::none);
    CHECK(classic.send(Type::mouse_down, kBeside) == ClickSound::none);
    CHECK(classic.send(Type::mouse_up, kOnButton) == ClickSound::button);

    Play remake(false);
    CHECK(remake.send(Type::mouse_down, kOnButton) == ClickSound::button);
    CHECK(remake.send(Type::mouse_up, kOnButton) == ClickSound::none);
    CHECK(remake.send(Type::mouse_down, kBeside) == ClickSound::none);
    CHECK(remake.send(Type::mouse_up, kOnButton) == ClickSound::none);
}

TEST_CASE("click sounds: an unread window is silent only in the Remake (#2673)", "[app][audio]") {
    for (const bool classic : {false, true}) {
        INFO("Classic " << classic);
        Play play(classic);
        play.stack.set_original_keys([classic] { return classic; });
        play.stack.rest_window();
        CHECK(play.send(Type::mouse_down, kOnButton) == ClickSound::none);
        CHECK(play.send(Type::mouse_up, kOnButton) == (classic ? ClickSound::button : ClickSound::none));
        for (int tick = 0; tick < ui::kMarkRestTicks; ++tick) {
            play.stack.tick();
        }
        CHECK(play.send(Type::mouse_down, kOnButton) == (classic ? ClickSound::none : ClickSound::button));
        CHECK(play.send(Type::mouse_up, kOnButton) == (classic ? ClickSound::button : ClickSound::none));
    }
}

TEST_CASE("click sounds: the second click on a question the first opened (#2673)", "[app][audio]") {
    for (const bool classic : {false, true}) {
        INFO("Classic " << classic);
        Play play(classic, "ask");
        play.stack.set_original_keys([classic] { return classic; });
        CHECK(play.send(Type::mouse_down, kOnButton) == (classic ? ClickSound::none : ClickSound::button));
        CHECK(play.send(Type::mouse_up, kOnButton) == (classic ? ClickSound::button : ClickSound::none));
        REQUIRE(play.stack.top()->name() == "question");
        CHECK(play.send(Type::mouse_down, kOnButton, ui::MouseButton::left, 2) == ClickSound::none);
        CHECK(play.send(Type::mouse_up, kOnButton, ui::MouseButton::left, 2) ==
              (classic ? ClickSound::button : ClickSound::none));
    }
}

TEST_CASE("click sounds: a click that has closed a box sounds as the box, not as what lies below (#1827)",
          "[app][audio]") {
    Play play(true);
    play.stack.push(std::make_unique<Window>("box", true));
    CHECK(play.send(Type::mouse_down, kOnButton) == ClickSound::none);
    REQUIRE(play.stack.top()->name() == "window");
    CHECK(play.send(Type::mouse_up, kOnButton) == ClickSound::field);
    CHECK(play.send(Type::mouse_up, kOnButton) == ClickSound::none);  // a release without its press
}

TEST_CASE("click sounds: a pulled box is let go in silence, whatever lies under the pointer (#1827)", "[app][audio]") {
    // A box that has the mouse for itself while it is pulled, over a window with a button.
    class Pulled final : public ui::Screen {
    public:
        [[nodiscard]] std::string_view name() const noexcept override { return "pulled"; }
        [[nodiscard]] bool holds_map() const noexcept override { return held_; }
        [[nodiscard]] ClickSound click_sound(render::Point at) const override {
            return kButton.contains(at) ? ClickSound::button : ClickSound::none;
        }
        ui::Transition handle(const ui::InputEvent& event) override {
            held_ = event.type == Type::mouse_down || (held_ && event.type != Type::mouse_up);
            return ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}

    private:
        bool held_ = false;
    };
    Play play(true);
    play.stack.push(std::make_unique<Pulled>());
    CHECK(play.send(Type::mouse_down, kBeside) == ClickSound::none);
    REQUIRE(play.stack.box_pulled());
    CHECK(play.send(Type::mouse_up, kOnButton) == ClickSound::none);
    CHECK_FALSE(play.stack.box_pulled());
}

TEST_CASE("click sounds: every window that comes to the top has a number of its own (#1827)", "[app][audio]") {
    Play play(true);
    const auto below = play.stack.window_number();
    play.stack.push(std::make_unique<Window>("box", true));
    const auto box = play.stack.window_number();
    CHECK(box != below);
    CHECK(play.send(Type::mouse_down, kOnButton) == ClickSound::none);
    play.stack.push(std::make_unique<Window>("box", true));  // the next box, perhaps at the place of the first
    CHECK(play.stack.window_number() != box);
    CHECK(play.send(Type::mouse_up, kBeside) == ClickSound::field);  // the click was the first box's
}

TEST_CASE("click sounds: silent are a film, the right button and a press the window has forgotten (#1827)",
          "[app][audio]") {
    for (const bool classic : {true, false}) {
        INFO("Classic " << classic);
        Play film(classic, "video");
        CHECK(film.send(Type::mouse_down, kOnButton) == ClickSound::none);
        CHECK(film.send(Type::mouse_up, kOnButton) == ClickSound::none);
        Play play(classic);
        CHECK(play.send(Type::mouse_down, kOnButton, ui::MouseButton::right) == ClickSound::none);
        CHECK(play.send(Type::mouse_up, kOnButton, ui::MouseButton::right) == ClickSound::none);
    }
    Play play(true);
    CHECK(play.send(Type::mouse_down, kOnButton) == ClickSound::none);
    play.stack.forget_press();
    play.sounds.forget_press();
    CHECK(play.send(Type::mouse_up, kOnButton) == ClickSound::none);
}

TEST_CASE("click sounds: the keys of the GAME menu, its lists and a question as in the original (#1827)",
          "[app][audio]") {
    const auto sound = [](std::string_view screen, char c, bool ctrl = false) {
        ui::InputEvent e;
        e.key = c == '\x1b' ? ui::Key::escape : ui::Key::character;
        e.character = c == '\x1b' ? '\0' : c;
        e.ctrl = ctrl;
        return ui::original_key_sound(screen, e);
    };
    for (const char c : std::string{"slnqoS\x1b"}) {
        INFO(static_cast<int>(c));
        CHECK(sound("game-menu", c) == ClickSound::button);
    }
    CHECK(sound("game-menu", 'x') == ClickSound::none);
    CHECK(sound("game-menu", 's', true) == ClickSound::none);  // no letter with Ctrl
    CHECK(sound("game-menu-list", 'c') == ClickSound::button);
    CHECK(sound("game-menu-list", '\x1b') == ClickSound::field);
    CHECK(sound("confirm-box", 'y') == ClickSound::field);
    for (const char* box :
         {"help-box", "titled-box", "notice-box", "warning-box", "summary-box", "battle-attacked", "combat-report"}) {
        INFO(box);
        CHECK(sound(box, '\x1b') == ClickSound::field);  // one field over the whole screen
    }
    for (const char c : std::string{"+-\x1b"}) {
        CHECK(sound("freighter-box", c) == ClickSound::button);
    }
    CHECK(sound("report", '\x1b') == ClickSound::button);
    CHECK(sound("turn-summary", '\x1b') == ClickSound::none);
    CHECK(sound("a screen nobody has read", 'y') == ClickSound::none);
}
