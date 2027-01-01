// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The console that calls a human to the computer (docs/design/battle-save.md "Whose map stands behind a window").
#include "openmoo2/ui/hotseat_screens.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galaxy_fixture.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

ui::InputEvent mouse(ui::InputEvent::Type type, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.button = button;
    e.pos = {320, 100};
    return e;
}

// The call after `ticks` ticks on the screen.
std::unique_ptr<ui::Screen> call(int ticks = 0) {
    auto out = std::make_unique<ui::HandOverScreen>(ui::MultiplayerArt{}, "Ann", std::uint8_t{0}, "It is your turn.");
    for (int n = 0; n < ticks; ++n) {
        (void)out->tick();
    }
    return out;
}

// Closes as the end of a battle does: when the button goes down. The call to the next human takes its place.
class ClosesOnPress final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "closes-on-press"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::replace(call()) : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}
};

}  // namespace

TEST_CASE("hotseat: only a click or key of the next human closes the call to the computer (#1168)", "[ui][hotseat]") {
    using Type = ui::InputEvent::Type;
    using Kind = ui::Transition::Kind;
    ui::InputEvent key;
    key.type = Type::key_down;
    key.key = ui::Key::enter;

    // The click that closed the window before: its release comes later, however long the button is held.
    ui::ScreenStack stack;
    stack.push(std::make_unique<ClosesOnPress>());
    stack.handle(mouse(Type::mouse_down));
    REQUIRE(stack.top()->name() == "hand-over");
    for (int n = 0; n < 2 * ui::kCallDeafTicks; ++n) {
        stack.tick();
    }
    stack.handle(mouse(Type::mouse_up));
    CHECK(stack.top()->name() == "hand-over");

    // What was pressed while the turn was calculated arrives before the call was seen.
    const auto fresh = call();
    CHECK(fresh->handle(key).kind == Kind::stay);
    CHECK(fresh->handle(mouse(Type::mouse_down)).kind == Kind::stay);
    CHECK(fresh->handle(mouse(Type::mouse_up)).kind == Kind::stay);
    // Who goes on pressing every half second does not get through.
    for (int n = 0; n < 10; ++n) {
        for (int k = 0; k < 30; ++k) {
            (void)fresh->tick();
        }
        CHECK(fresh->handle(key).kind == Kind::stay);
        CHECK(fresh->handle(mouse(Type::mouse_down)).kind == Kind::stay);
        CHECK(fresh->handle(mouse(Type::mouse_up)).kind == Kind::stay);
    }

    // A whole click of the left button closes it.
    const auto shown = call(ui::kCallDeafTicks);
    CHECK(shown->handle(mouse(Type::mouse_move)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_down, ui::MouseButton::right)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_up, ui::MouseButton::right)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_down)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_up)).kind == Kind::pop);

    // So do Enter, Space and Escape, but no key that means something else.
    const auto answer = [](ui::Key which, char letter = '\0', bool ctrl = false, bool alt = false) {
        ui::InputEvent e;
        e.type = Type::key_down;
        e.key = which;
        e.character = letter;
        e.ctrl = ctrl;
        e.alt = alt;
        return call(ui::kCallDeafTicks)->handle(e).kind;
    };
    for (const ui::Key which : {ui::Key::enter, ui::Key::space, ui::Key::escape}) {
        CHECK(answer(which) == Kind::pop);
        CHECK(answer(which, '\0', true) == Kind::stay);
        CHECK(answer(which, '\0', false, true) == Kind::stay);
    }
    CHECK(answer(ui::Key::other) == Kind::stay);  // Alt, Shift, Ctrl, the volume, Print
    CHECK(answer(ui::Key::other, '\0', false, true) == Kind::stay);
    CHECK(answer(ui::Key::tab, '\0', false, true) == Kind::stay);
    CHECK(answer(ui::Key::character, 't') == Kind::stay);
    CHECK(answer(ui::Key::character, 't', false, true) == Kind::stay);
    ui::InputEvent f5;
    f5.type = Type::key_down;
    f5.key = ui::Key::function;
    f5.number = 5;
    CHECK(call(ui::kCallDeafTicks)->handle(f5).kind == Kind::stay);
}

TEST_CASE("hotseat: the call takes no input for the same time at every animation speed (#1168)", "[ui][hotseat]") {
    using Type = ui::InputEvent::Type;
    for (const int percent : {25, 100, 400}) {
        INFO("animation speed " << percent);
        ui::ScreenStack stack;
        stack.set_animation_speed(percent);
        stack.push(call());
        const auto click_after = [&stack](int ticks) {
            for (int n = 0; n < ticks; ++n) {
                stack.tick();
            }
            stack.handle(mouse(Type::mouse_down));
            stack.handle(mouse(Type::mouse_up));
            return stack.finished();
        };
        CHECK_FALSE(click_after(ui::kCallDeafTicks - 1));
        CHECK(click_after(ui::kCallDeafTicks));
    }
}

TEST_CASE("lost press: call to the computer (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::check<ui::HandOverScreen>(
        [&] {
            auto out = std::make_unique<ui::HandOverScreen>(ui::MultiplayerArt{}, "Ann", std::uint8_t{0},
                                                            "It is your turn.", [&acts] {
                                                                ++acts;
                                                                return ui::Transition::pop();
                                                            });
            for (int n = 0; n < ui::kCallDeafTicks; ++n) {
                (void)out->tick();
            }
            return out;
        },
        {.acts = [&acts] { return acts; }, .shows = lost_press::nothing});
}

TEST_CASE("lost press: the buttons of the console in a network game (#1507, #2766)", "[ui][lost-press][net]") {
    int acts = 0;
    lost_press::check<ui::HandOverScreen>(
        [&] {
            auto out = std::make_unique<ui::HandOverScreen>(ui::MultiplayerArt{}, "", std::uint8_t{0}, "");
            out->watch([] { return ui::Transition::stay(); });
            out->tell([] { return ui::OthersView{}; });
            out->offer(
                std::make_shared<ui::ButtonArt>(),
                [] { return std::vector<ui::ConsoleButton>{{.word = "One"}, {.word = "Two", .enabled = false}}; },
                [&acts](std::size_t button) {
                    CHECK(button == 0);  // a dark one is none
                    ++acts;
                    return ui::Transition::pop();
                });
            for (int n = 0; n < ui::kCallDeafTicks; ++n) {
                (void)out->tick();
            }
            return out;
        },
        {.acts = [&acts] { return acts; }, .shows = lost_press::nothing});
}

TEST_CASE("hotseat: what the program has to say while others play stays on the console, however long (#2489)",
          "[ui][hotseat][net]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-hand-over-words"));
    REQUIRE(files.error().empty());
    ui::Assets assets(files, false);
    // The rows of the picture that the words change: the first and the last one, -1 = none.
    const auto rows = [&](const std::string& words) {
        const auto draw = [&](const std::string& said) {
            ui::HandOverScreen screen(ui::load_hand_over_art(assets), "", std::uint8_t{0}, "");
            screen.watch([] { return ui::Transition::stay(); });
            screen.notice([said] { return said; });
            CHECK(screen.waits_for_others());
            ui::Surface surface;
            screen.draw(surface);
            const auto drawn = surface.pixels().pixels();
            return std::pair{std::vector<std::uint8_t>(drawn.begin(), drawn.end()), surface.width()};
        };
        const auto [empty, width] = draw("");
        const auto [full, same_width] = draw(words);
        REQUIRE(width == same_width);
        std::pair<int, int> out{-1, -1};
        for (std::size_t n = 0; n < full.size(); ++n) {
            if (full[n] != empty[n]) {
                const int row = static_cast<int>(n) / width;
                out = {out.first < 0 ? row : out.first, row};
            }
        }
        return out;
    };
    const auto few = rows("AB AB");
    CHECK(few.first >= 276);
    CHECK(few.second < 276 + 16);
    std::string many;
    for (int n = 0; n < 2000; ++n) {
        many += "AB ";
    }
    const auto all = rows(many);
    CHECK(all.first >= 276);
    CHECK(all.second > few.second);
    CHECK(all.second < 390);  // the lower edge of the console's empty middle
}
