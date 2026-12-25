// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window of the generator's settings (#169) and how the Rules window opens it; no game data.
#include "openmoo2/ui/galaxy_settings_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/empire_room.hpp"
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

TEST_CASE("galaxy settings screen: the number of stars has four steps, the shape five (#435, #1083)", "[ui][rules]") {
    Fixture f({"opt.galaxy.double_stars"});  // chosen when it was the only step
    CHECK(sim::galaxy_setting_step(sim::galaxy_settings()[8], f.screen.enabled()) == 2);
    f.screen.handle(click(ui::galaxy_step_rect(8, 3)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.triple_stars"});
    f.screen.handle(click(ui::galaxy_step_rect(8, 1)));
    f.screen.handle(click(ui::galaxy_step_rect(9, 1)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.half_more_stars", "opt.galaxy.wide"});
    f.screen.handle(click(ui::galaxy_step_rect(9, 3)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.half_more_stars", "opt.galaxy.wide_32_9"});
    f.screen.handle(click(ui::galaxy_step_rect(9, 4)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.fit_window", "opt.galaxy.half_more_stars"});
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

TEST_CASE("galaxy settings screen: the number of empires and its end (#647)", "[ui][rules]") {
    Fixture f;
    sim::EmpireRoom kept;
    int asked = 0;
    sim::EmpireRoom wish;
    wish.wanted = 13;
    f.screen.offer_empires(wish, 0, [&](const sim::EmpireRoom& room) {
        kept = room;
        ++asked;
    });
    const auto press = [&](std::size_t arrow) {
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow)));
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow), ui::InputEvent::Type::mouse_up));
    };
    REQUIRE(f.screen.empires());
    CHECK(f.screen.empires()->players() == 8);  // the smallest galaxy
    CHECK(f.screen.empires()->lowered());
    f.screen.handle(click(ui::galaxy_step_rect(8, 1)));  // 1.5 times the stars: the wish has room at once
    CHECK(f.screen.empires()->players() == 13);
    press(1);  // no more than 13
    CHECK(f.screen.empires()->players() == 13);
    press(0);
    CHECK(f.screen.empires()->players() == 12);
    CHECK(f.screen.cursor() == sim::galaxy_settings().size());
    f.press(1);  // Original: the stars go back, the number with them
    CHECK(f.screen.empires()->players() == 8);
    CHECK(f.screen.empires()->wanted == 12);
    f.screen.handle(click(ui::galaxy_step_rect(8, 3)));
    // Keys on the row
    for (int i = 0; i < 20; ++i) {
        f.screen.handle(key(ui::Key::down));
    }
    CHECK(f.screen.cursor() == sim::galaxy_settings().size());
    f.screen.handle(key(ui::Key::left));
    CHECK(f.screen.empires()->players() == 11);
    f.screen.handle(key(ui::Key::right));
    f.screen.handle(key(ui::Key::right));
    f.screen.handle(key(ui::Key::right));
    CHECK(f.screen.empires()->players() == 13);
    CHECK(asked == 0);  // nothing is handed over before ACCEPT
    f.press(2);
    CHECK(asked == 1);
    CHECK(kept.players() == 13);
    CHECK(f.accepted == std::vector<std::string>{"opt.galaxy.triple_stars"});
    // The row stands between the last setting and the help text.
    const render::Rect row = ui::galaxy_row_rect(sim::galaxy_settings().size());
    CHECK(row.y >= ui::galaxy_row_rect(sim::galaxy_settings().size() - 1).y + row.h);
    CHECK(row.y + row.h < 343);
    CHECK(ui::galaxy_arrow_rect(0).x + ui::galaxy_arrow_rect(0).w < ui::galaxy_arrow_rect(1).x);
}

TEST_CASE("galaxy settings screen: a random number of empires below the fewest (#705)", "[ui][rules]") {
    Fixture f;
    sim::EmpireRoom kept;
    sim::EmpireRoom wish;
    wish.wanted = 3;
    f.screen.offer_empires(wish, 1, [&](const sim::EmpireRoom& room) { kept = room; });
    const auto press = [&](std::size_t arrow) {
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow)));
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow), ui::InputEvent::Type::mouse_up));
    };
    press(0);
    CHECK(ui::empire_number(*f.screen.empires()) == "2");
    press(0);
    CHECK(ui::empire_number(*f.screen.empires()) == "?");
    press(0);  // no arrow at this end
    CHECK(f.screen.empires()->random);
    press(1);
    CHECK(ui::empire_number(*f.screen.empires()) == "2");
    press(0);
    f.press(2);
    CHECK(kept.random);
}

TEST_CASE("rules screen: every change of the galaxy moves the number of empires (#647)", "[ui][rules]") {
    const auto reg = sim::rule_option_registry();
    const auto room = std::make_shared<sim::EmpireRoom>();
    room->wanted = 13;
    ui::RulesScreen screen(nullptr, reg, sim::RuleMode::remake, {"opt.galaxy.half_more_stars"},
                           [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    screen.offer_galaxy_settings(room, 0);
    CHECK(room->players() == 13);
    screen.toggle(*sim::find_rule_option(reg, "opt.galaxy.half_more_stars"));
    CHECK(room->players() == 8);
    screen.toggle(*sim::find_rule_option(reg, "opt.galaxy.double_stars"));
    CHECK(room->players() == 13);
    screen.set_preset(sim::RulePreset::none);
    CHECK(room->players() == 8);
    CHECK(room->wanted == 13);
    // Through the galaxy window: BACK keeps everything, ACCEPT takes the stars and the number.
    for (const bool accept : {false, true}) {
        auto opened = screen.handle(key(ui::Key::character, 'g'));
        REQUIRE(opened.kind == ui::Transition::Kind::push);
        auto& window = dynamic_cast<ui::GalaxySettingsScreen&>(*opened.next);
        window.handle(click(ui::galaxy_step_rect(8, 1)));
        for (int i = 0; i < 3; ++i) {
            window.handle(click(ui::galaxy_arrow_rect(0)));
            window.handle(click(ui::galaxy_arrow_rect(0), ui::InputEvent::Type::mouse_up));
        }
        window.handle(key(accept ? ui::Key::enter : ui::Key::escape));
        CHECK(room->players() == (accept ? 10 : 8));
        CHECK(room->wanted == (accept ? 10 : 13));
        CHECK(screen.state().enabled.size() == (accept ? 1U : 0U));
    }
    // Classic never has it.
    const auto none = std::make_shared<sim::EmpireRoom>();
    none->wanted = 13;
    ui::RulesScreen classic(nullptr, reg, sim::RuleMode::classic, {},
                            [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    classic.offer_galaxy_settings(none, 3);
    CHECK(none->most == 8);
}

TEST_CASE("galaxy settings screen: says which shape fits the window, and what 32:9 is like (#1083)", "[ui][rules]") {
    Fixture f({"opt.galaxy.fit_window"});
    CHECK(f.screen.shape_note().empty());  // the settings page: no game is being started
    sim::GalaxyShape now = sim::GalaxyShape::wide_21_9;
    f.screen.follow_window([&now](std::optional<std::uint8_t>) { return now; });
    CHECK(f.screen.shape_note() == "With your window as it is now: 21:9.");
    now = sim::GalaxyShape::wide_32_9;  // the player made the window wider
    CHECK(f.screen.shape_note().starts_with("With your window as it is now: 32:9. 32:9 is a long, narrow galaxy"));
    f.screen.set_step(9, 3);
    CHECK(f.screen.shape_note().starts_with("32:9 is a long, narrow galaxy"));
    f.screen.set_step(9, 2);
    CHECK(f.screen.shape_note().empty());
}

TEST_CASE("galaxy settings screen: the shape for the window follows the number of empires (#1083)", "[ui][rules]") {
    Fixture f({"opt.galaxy.fit_window"});
    f.screen.follow_window(
        [](std::optional<std::uint8_t> empires) { return sim::shape_for_window(1572, 400, 3, empires); });
    sim::EmpireRoom room;
    room.wanted = 8;
    f.screen.offer_empires(room, 3, [](const sim::EmpireRoom&) {});
    CHECK(f.screen.shape_note().starts_with("With your window as it is now: 32:9."));
    const auto press_arrow = [&f](std::size_t arrow) {
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow)));
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow), ui::InputEvent::Type::mouse_up));
    };
    press_arrow(0);  // seven
    REQUIRE(f.screen.empires()->players() == 7);
    CHECK(f.screen.shape_note() == "With your window as it is now: 21:9.");
    press_arrow(1);
    CHECK(f.screen.shape_note().starts_with("With your window as it is now: 32:9."));
    for (int i = 0; i < 3; ++i) {
        press_arrow(0);
    }
    REQUIRE(f.screen.empires()->players() == 5);
    CHECK(f.screen.shape_note() == "With your window as it is now: 21:9.");
    press_arrow(0);
    CHECK(f.screen.shape_note() == "With your window as it is now: 16:9.");
    press_arrow(0);
    CHECK(f.screen.shape_note() == "With your window as it is now: Original.");  // three
    press_arrow(0);
    press_arrow(0);
    REQUIRE(f.screen.empires()->random);  // nobody shall read the number from the shape
    CHECK(f.screen.shape_note() == "With your window as it is now: Original.");
}
