// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When a click is heard (#1827): Classic when the button is let go, for what lies under the pointer then, as in the
// original; the Remake at the press. A made-up window, no game data.
#include "openmoo2/app/click_sounds.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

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
    ui::Transition handle(const ui::InputEvent& event) override {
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
    ClickSound send(Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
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

TEST_CASE("click sounds: a click that has closed a box sounds as the box, not as what lies below (#1827)",
          "[app][audio]") {
    Play play(true);
    play.stack.push(std::make_unique<Window>("box", true));
    CHECK(play.send(Type::mouse_down, kOnButton) == ClickSound::none);
    REQUIRE(play.stack.top()->name() == "window");
    CHECK(play.send(Type::mouse_up, kOnButton) == ClickSound::field);
    CHECK(play.send(Type::mouse_up, kOnButton) == ClickSound::none);  // a release without its press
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
