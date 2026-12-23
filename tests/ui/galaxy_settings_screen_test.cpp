// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window of the generator's settings (#169) and how the Rules window opens it; no game data.
#include "openmoo2/ui/galaxy_settings_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/rules_screen.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent click(render::Rect r, ui::InputEvent::Type type = ui::InputEvent::Type::mouse_down) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    return e;
}

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    return e;
}

// The screen and what it reported.
struct Fixture {
    std::vector<std::string> accepted{};
    bool done = false;
    ui::GalaxySettingsScreen screen;
    explicit Fixture(std::vector<std::string> initial = {})
        : screen(nullptr, std::move(initial), [this](const std::vector<std::string>& v) {
              accepted = v;
              done = true;
              return ui::Transition::pop();
          }) {}
    void press(std::size_t button) {
        screen.handle(click(ui::galaxy_button_rect(button)));
        screen.handle(click(ui::galaxy_button_rect(button), ui::InputEvent::Type::mouse_up));
    }
};

}  // namespace

TEST_CASE("galaxy settings screen: clicks choose one step per setting", "[ui][rules]") {
    Fixture f({"fix.ui.score_icons"});
    f.screen.handle(click(ui::galaxy_step_rect(0, 2)));
    f.screen.handle(click(ui::galaxy_step_rect(6, 2)));
    CHECK(f.screen.enabled() ==
          std::vector<std::string>{"fix.ui.score_icons", "opt.galaxy.five_planet_homes", "opt.galaxy.more_planets"});
    f.screen.handle(click(ui::galaxy_step_rect(0, 0)));
    CHECK(f.screen.enabled() ==
          std::vector<std::string>{"fix.ui.score_icons", "opt.galaxy.fewer_planets", "opt.galaxy.five_planet_homes"});
    f.press(1);  // Original: every setting back, other options stay
    CHECK(f.screen.enabled() == std::vector<std::string>{"fix.ui.score_icons"});
    CHECK_FALSE(f.done);
    f.press(2);
    CHECK(f.done);
}

TEST_CASE("galaxy settings screen: the number of stars has four steps, the shape two (#435, #432)", "[ui][rules]") {
    Fixture f({"opt.galaxy.double_stars"});  // chosen when it was the only step
    CHECK(sim::galaxy_setting_step(sim::galaxy_settings()[8], f.screen.enabled()) == 2);
    f.screen.handle(click(ui::galaxy_step_rect(8, 3)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.triple_stars"});
    f.screen.handle(click(ui::galaxy_step_rect(8, 1)));
    f.screen.handle(click(ui::galaxy_step_rect(9, 1)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.half_more_stars", "opt.galaxy.wide"});
    f.screen.handle(click(ui::galaxy_step_rect(9, 2)));  // no third shape
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.half_more_stars", "opt.galaxy.wide"});
    // No step reaches into the next one or out of the frame, and the rows end above the help text.
    for (std::size_t s = 0; s < sim::galaxy_settings().size(); ++s) {
        for (std::size_t k = 0; k + 1 < sim::galaxy_settings()[s].count; ++k) {
            const render::Rect a = ui::galaxy_step_rect(s, k);
            CHECK(a.x + a.w < ui::galaxy_step_rect(s, k + 1).x);
        }
        CHECK(ui::galaxy_row_rect(s).y + ui::galaxy_row_rect(s).h < 343);
    }
}

TEST_CASE("galaxy settings screen: keys", "[ui][rules]") {
    Fixture f;
    f.screen.handle(key(ui::Key::down));
    f.screen.handle(key(ui::Key::right));
    f.screen.handle(key(ui::Key::right));  // stays at the last step
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.larger_planets"});
    f.screen.handle(key(ui::Key::left));
    f.screen.handle(key(ui::Key::left));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.smaller_planets"});
    f.screen.handle(key(ui::Key::home));
    CHECK(f.screen.enabled().empty());
    CHECK(f.screen.handle(key(ui::Key::escape)).kind == ui::Transition::pop().kind);
    CHECK_FALSE(f.done);
}

TEST_CASE("rules screen: the galaxy button is offered to a new Remake game only", "[ui][rules]") {
    const auto make = [](sim::RuleMode mode) {
        return ui::RulesScreen(nullptr, sim::rule_option_registry(), mode, {},
                               [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    };
    auto remake = make(sim::RuleMode::remake);
    CHECK(remake.handle(key(ui::Key::character, 'g')).kind == ui::Transition::stay().kind);
    remake.offer_galaxy_settings();
    CHECK(remake.handle(key(ui::Key::character, 'g')).kind != ui::Transition::stay().kind);
    auto classic = make(sim::RuleMode::classic);
    classic.offer_galaxy_settings();
    CHECK(classic.handle(key(ui::Key::character, 'g')).kind == ui::Transition::stay().kind);
}

TEST_CASE("rules screen: the steps of one setting exclude each other", "[ui][rules]") {
    const auto reg = sim::rule_option_registry();
    ui::RulesScreen screen(nullptr, reg, sim::RuleMode::remake, {},
                           [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    screen.toggle(*sim::find_rule_option(reg, "opt.galaxy.fewer_planets"));
    screen.toggle(*sim::find_rule_option(reg, "opt.galaxy.more_planets"));
    CHECK(screen.state().enabled == std::vector<std::string>{"opt.galaxy.more_planets"});
    CHECK_FALSE(sim::validate_rule_options(reg, sim::RuleMode::remake,
                                           {"opt.galaxy.fewer_planets", "opt.galaxy.more_planets"}));
    CHECK(sim::sanitize_rule_options(reg, sim::RuleMode::remake,
                                     {"opt.galaxy.more_planets", "opt.galaxy.fewer_planets"}) ==
          std::vector<std::string>{"opt.galaxy.fewer_planets"});
}
