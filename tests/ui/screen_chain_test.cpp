// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chain of screens of the end of the game (issue #207): stages follow each other, a null stage is skipped, the
// finish step answers after the last one.
#include "openmoo2/ui/screen_chain.hpp"

#include <catch2/catch_test_macros.hpp>

#include "lost_press.hpp"
#include "openmoo2/ui/landing_screen.hpp"

using namespace openmoo2;

namespace {

// Pops on any key; counts draws.
class OneKey final : public ui::Screen {
public:
    OneKey(int id, int* drawn) : id_(id), drawn_(drawn) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "one-key"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::key_down ? ui::Transition::pop() : ui::Transition::stay();
    }
    [[nodiscard]] ui::ClickSound click_sound(render::Point) const override {
        return id_ == 1 ? ui::ClickSound::none : ui::ClickSound::button;
    }
    void draw(ui::Surface&) override { *drawn_ = id_; }

private:
    int id_;
    int* drawn_;
};

// Input events for the screen under test.
ui::InputEvent key() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::space;
    return e;
}

}  // namespace

TEST_CASE("screen chain: stages follow each other, a null stage is skipped, finish answers last", "[ui][chain]") {
    int drawn = 0;
    int finished = 0;
    std::vector<ui::ScreenChain::Stage> stages;
    stages.push_back([&drawn] { return std::make_unique<OneKey>(1, &drawn); });
    stages.push_back([]() -> std::unique_ptr<ui::Screen> { return nullptr; });
    stages.push_back([&drawn] { return std::make_unique<OneKey>(3, &drawn); });
    ui::ScreenChain chain(std::move(stages), [&finished] {
        ++finished;
        return ui::Transition::quit();
    });
    ui::Surface surface;
    chain.draw(surface);
    CHECK(drawn == 1);
    CHECK(chain.name() == "one-key");                          // the music cue follows the running stage
    CHECK(chain.click_sound({0, 0}) == ui::ClickSound::none);  // and so does the sound of a click (#1417)
    CHECK(chain.handle(key()).kind == ui::Transition::Kind::stay);
    chain.draw(surface);
    CHECK(drawn == 3);
    CHECK(chain.click_sound({0, 0}) == ui::ClickSound::button);
    CHECK(chain.stages_started() == 2);
    CHECK(finished == 0);
    CHECK(chain.handle(key()).kind == ui::Transition::Kind::quit);
    CHECK(finished == 1);
}

TEST_CASE("screen chain: without a finish step the chain pops itself; an empty chain pops at the first key",
          "[ui][chain]") {
    int drawn = 0;
    std::vector<ui::ScreenChain::Stage> stages;
    stages.push_back([&drawn] { return std::make_unique<OneKey>(1, &drawn); });
    ui::ScreenChain chain(std::move(stages));
    CHECK(chain.handle(key()).kind == ui::Transition::Kind::pop);
    ui::ScreenChain empty({});
    CHECK(empty.current() == nullptr);
    CHECK(empty.handle(key()).kind == ui::Transition::Kind::pop);
}

TEST_CASE("lost press: chain and landing scene hand it on (#1507)", "[ui][lost-press]") {
    struct Holder final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "holder"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            held = e.type == ui::InputEvent::Type::mouse_down || (held && e.type == ui::InputEvent::Type::mouse_move);
            return ui::Transition::stay();
        }
        void press_lost() override { held = false; }
        [[nodiscard]] bool holds_map() const noexcept override { return held; }
        void draw(ui::Surface& s) override { s.fill(held ? 1 : 2); }
        bool held = false;
    };
    lost_press::check<ui::ScreenChain>([] {
        std::vector<ui::ScreenChain::Stage> stages;
        stages.emplace_back([] { return std::make_unique<Holder>(); });
        auto out = std::make_unique<ui::ScreenChain>(std::move(stages));
        (void)out->tick();
        return out;
    });
    lost_press::check<ui::LandingScreen>([] {
        auto out = std::make_unique<ui::LandingScreen>(std::make_shared<ui::LandingArt>(), ui::LandingTexts{},
                                                       [] { return ui::Transition::push(std::make_unique<Holder>()); });
        (void)out->handle(lost_press::mouse(ui::InputEvent::Type::mouse_down, {320, 300}, ui::MouseButton::left));
        (void)out->handle(lost_press::mouse(ui::InputEvent::Type::mouse_up, {320, 300}, ui::MouseButton::left));
        return out;
    });
}
