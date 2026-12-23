// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tutorial in the program (#306): who is asked, the switch, nothing while it is off. No game data.
#include "openmoo2/app/tutorial_guide.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

using namespace openmoo2;

namespace {

// A screen that has nothing but a name.
class Named final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "main-menu"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

// The tutorial guide with a screen stack and settings.
struct Guide {
    app::Session session;
    ui::ScreenStack stack;
    ComfortSettings settings;
    ComfortSettings stored;
    int kept = 0;
    int step = -1;
    app::TutorialGuide guide{session, stack, settings, stored, true, [this](bool on, int at, bool offered) {
                                 ++kept;
                                 step = at;
                                 stored.comforts.tutorial = settings.comforts.tutorial = on;
                                 stored.tutorial_offered = offered;
                             }};
    Guide() { stack.push(std::make_unique<Named>()); }
};

}  // namespace

TEST_CASE("app: only a start by a person in the Remake offers the tutorial", "[app][tutorial]") {
    const app::Options plain;
    CHECK(app::tutorial_may_offer(plain, false));
    CHECK_FALSE(app::tutorial_may_offer(plain, true));
    app::Options o;
    o.headless = true;
    CHECK_FALSE(app::tutorial_may_offer(o, false));
    o = {};
    o.frames = 3;
    CHECK_FALSE(app::tutorial_may_offer(o, false));
    o = {};
    o.input_script = "script.txt";
    CHECK_FALSE(app::tutorial_may_offer(o, false));
    o = {};
    o.load = "SAVE1.GAM";
    CHECK_FALSE(app::tutorial_may_offer(o, false));
    // A headless test can ask for the offer, but Classic never has it.
    o = {};
    o.headless = true;
    o.tutorial_offer = true;
    CHECK(app::tutorial_may_offer(o, false));
    CHECK_FALSE(app::tutorial_may_offer(o, true));
}

TEST_CASE("app: switched off the tutorial draws nothing and takes nothing", "[app][tutorial]") {
    Guide g;
    g.stored.tutorial_offered = true;
    ui::Surface surface;
    surface.pixels().fill_rect({0, 0, 640, 480}, 7);
    const std::vector<std::uint8_t> before(surface.pixels().pixels().begin(), surface.pixels().pixels().end());
    g.guide.tick();
    g.guide.draw(surface);
    CHECK(std::equal(before.begin(), before.end(), surface.pixels().pixels().begin()));
    CHECK_FALSE(g.guide.layer().shown());
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {100, 300};
    CHECK_FALSE(g.guide.mouse(click));
    ui::InputEvent escape;
    escape.key = ui::Key::escape;
    CHECK_FALSE(g.guide.key(escape));
    CHECK(g.kept == 0);
}

TEST_CASE("app: switching the tutorial on starts at the first step", "[app][tutorial]") {
    Guide g;
    g.stored.tutorial_step = 5;
    g.settings.comforts.tutorial = true;
    g.guide.tick();
    CHECK(g.kept == 1);
    CHECK(g.step == 0);
    CHECK(g.stored.tutorial_offered);
    g.guide.tick();  // no game yet: it stays there
    CHECK(g.kept == 1);
}

TEST_CASE("app: without a game there are no facts", "[app][tutorial]") {
    const app::Session session;
    CHECK_FALSE(app::tutorial_facts(session).in_game);
}
