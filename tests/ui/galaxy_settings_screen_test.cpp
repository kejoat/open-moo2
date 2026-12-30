// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window of the generator's settings (#169) and how the Rules window opens it; no game data.
#include "openmoo2/ui/galaxy_settings_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "lost_press.hpp"
#include "openmoo2/content/rule_set.hpp"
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

// The row of the setting that has this option as a step.
std::size_t row_of(std::string_view id) {
    const sim::GalaxySetting* const setting = sim::galaxy_setting_of(id);
    REQUIRE(setting != nullptr);
    return static_cast<std::size_t>(setting - sim::galaxy_settings().data());
}
constexpr std::string_view kStars = "opt.galaxy.double_stars", kShape = "opt.galaxy.shape_16_9",
                           kPlanets = "opt.galaxy.more_planets", kMonsters = "opt.galaxy.more_space_monsters",
                           kNoMonsters = "opt.galaxy.no_space_monsters";

// Clicks an arrow of a row: 0 back, 1 on.
render::Rect arrow(std::string_view id, std::size_t direction) {
    return ui::galaxy_row_arrow_rect(row_of(id), direction);
}

// The wheel over a row.
ui::InputEvent wheel(std::string_view id, int rows) {
    ui::InputEvent e = click(ui::galaxy_row_rect(row_of(id)), ui::InputEvent::Type::mouse_wheel);
    e.wheel = rows;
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

TEST_CASE("galaxy settings screen: the arrows step, a click on the row takes the next step", "[ui][rules]") {
    Fixture f({"fix.ui.score_icons"});
    f.screen.handle(click(arrow(kPlanets, 1)));
    f.screen.handle(click(ui::galaxy_value_rect(row_of("opt.galaxy.five_planet_homes"))));
    CHECK(f.screen.enabled() ==
          std::vector<std::string>{"fix.ui.score_icons", "opt.galaxy.more_planets", "opt.galaxy.richer_home_systems"});
    f.screen.handle(click(arrow(kPlanets, 0)));
    f.screen.handle(click(arrow(kPlanets, 0)));
    CHECK(f.screen.enabled() ==
          std::vector<std::string>{"fix.ui.score_icons", "opt.galaxy.fewer_planets", "opt.galaxy.richer_home_systems"});
    f.press(1);  // Original: every setting back, other options stay
    CHECK(f.screen.enabled() == std::vector<std::string>{"fix.ui.score_icons"});
    CHECK_FALSE(f.done);
    f.press(2);
    CHECK(f.done);
}

TEST_CASE("galaxy settings screen: eight numbers of stars, the wheel and a full round (#1693)", "[ui][rules]") {
    Fixture f({"opt.galaxy.double_stars"});  // chosen when it was the only step
    const std::size_t stars = row_of(kStars);
    CHECK(sim::galaxy_setting_step(sim::galaxy_settings()[stars], f.screen.enabled()) == 6);
    f.screen.handle(wheel(kStars, 1));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.triple_stars"});
    f.screen.handle(wheel(kStars, 1));  // the end
    f.screen.handle(click(arrow(kStars, 1)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.triple_stars"});
    CHECK(f.screen.click_sound(click(arrow(kStars, 1)).pos) == ui::ClickSound::none);
    CHECK(f.screen.click_sound(click(arrow(kStars, 0)).pos) == ui::ClickSound::field);
    // A click on the name goes round.
    std::vector<std::string_view> seen;
    for (std::size_t i = 0; i < 8; ++i) {
        f.screen.handle(click({ui::galaxy_row_rect(stars).x, ui::galaxy_row_rect(stars).y, 40, 18}));
        const sim::GalaxySetting& s = sim::galaxy_settings()[stars];
        seen.push_back(s.steps.at(sim::galaxy_setting_shown(s, f.screen.enabled())).name_en);
    }
    CHECK(seen == std::vector<std::string_view>{"0.5", "0.75", "1", "1.25", "1.5", "1.75", "2", "3"});
    f.screen.handle(wheel(kStars, -1));
    f.screen.handle(click(arrow(kShape, 1)));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.double_stars", "opt.galaxy.shape_16_9"});
    f.screen.handle(wheel(kShape, 1));
    f.screen.handle(wheel(kShape, 1));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.double_stars", "opt.galaxy.shape_32_9"});
    // No row reaches into the next one, and the rows end above the help text.
    for (std::size_t row = 0; row <= sim::galaxy_settings().size(); ++row) {
        const render::Rect at = ui::galaxy_row_rect(row), value = ui::galaxy_value_rect(row);
        CHECK(at.y + at.h < ui::galaxy_row_rect(row + 1).y);
        CHECK(at.y + at.h < 343);
        CHECK(ui::galaxy_row_arrow_rect(row, 0).x + ui::galaxy_row_arrow_rect(row, 0).w <= value.x);
        CHECK(value.x + value.w <= ui::galaxy_row_arrow_rect(row, 1).x);
        CHECK(render::intersect(at, ui::galaxy_row_arrow_rect(row, 1)) == ui::galaxy_row_arrow_rect(row, 1));
    }
}

TEST_CASE("galaxy settings screen: without space monsters their row does nothing and keeps its step (#1697)",
          "[ui][rules]") {
    Fixture f({"opt.galaxy.rare_space_monsters"});
    const std::size_t row = row_of(kMonsters);
    const sim::GalaxySetting& setting = sim::galaxy_settings()[row];
    const auto shown = [&] { return setting.steps.at(sim::galaxy_setting_shown(setting, f.screen.enabled())).name_en; };
    CHECK(row == row_of(kNoMonsters) + 1);  // the switch stands right above it
    CHECK(shown() == "rare");
    f.screen.handle(click(ui::galaxy_value_rect(row_of(kNoMonsters))));
    const std::vector<std::string> both{"opt.galaxy.no_space_monsters", "opt.galaxy.rare_space_monsters"};
    CHECK(f.screen.enabled() == both);
    CHECK(shown() == "normal");
    for (const render::Rect& at : {arrow(kMonsters, 0), arrow(kMonsters, 1), ui::galaxy_value_rect(row)}) {
        CHECK(f.screen.click_sound(click(at).pos) == ui::ClickSound::none);
        f.screen.handle(click(at));
    }
    f.screen.handle(wheel(kMonsters, 1));
    CHECK(f.screen.cursor() == row);
    for (const ui::Key pressed : {ui::Key::left, ui::Key::right, ui::Key::space}) {
        f.screen.handle(key(pressed));
    }
    f.screen.set_step(row, 6);
    CHECK(f.screen.enabled() == both);
    f.screen.handle(click(ui::galaxy_value_rect(row_of(kNoMonsters))));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.rare_space_monsters"});
    CHECK(shown() == "rare");
    f.screen.handle(wheel(kMonsters, 1));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.fewer_space_monsters"});
}

TEST_CASE("galaxy settings screen: steps a campaign does not open are left out (#1693)", "[ui][rules]") {
    Fixture f;
    f.screen.set_open(
        [](std::string_view id) { return id != "opt.galaxy.half_stars" && id != "opt.galaxy.three_quarter_stars"; });
    CHECK(f.screen.click_sound(click(arrow(kStars, 0)).pos) == ui::ClickSound::none);
    f.screen.handle(click(arrow(kStars, 0)));
    CHECK(f.screen.enabled().empty());
    for (int i = 0; i < 6; ++i) {
        f.screen.handle(click(ui::galaxy_value_rect(row_of(kStars))));
        CHECK(f.screen.enabled().size() == (i < 5 ? 1U : 0U));
    }
    // The same row of the Rules window, although the option that stands for it is closed.
    ui::RulesScreen rules(nullptr, sim::rule_option_registry(), sim::RuleMode::remake, {},
                          [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    rules.set_open([](std::string_view id) {
        return id != "opt.galaxy.half_stars" && id != "opt.galaxy.three_quarter_stars" &&
               sim::galaxy_setting_of(id) != sim::galaxy_setting_of("opt.galaxy.larger_planets");
    });
    rules.show_page(ui::RulesPage::changes);
    const auto toggle = [&rules](std::size_t row) { rules.toggle(*rules.page_rows()[row]); };
    for (const std::string id :
         {"quarter_more_stars", "half_more_stars", "three_quarters_more_stars", "double_stars"}) {
        toggle(row_of(kStars));
        CHECK(rules.state().enabled == std::vector<std::string>{"opt.galaxy." + id});
        CHECK(rules.state().note.empty());
    }
    toggle(row_of("opt.galaxy.larger_planets"));  // no step of it is open
    CHECK(rules.state().enabled == std::vector<std::string>{"opt.galaxy.double_stars"});
    CHECK_FALSE(rules.state().note.empty());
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
    f.screen.handle(key(ui::Key::space));
    f.screen.handle(key(ui::Key::space));
    CHECK(f.screen.enabled() == std::vector<std::string>{"opt.galaxy.larger_planets"});
    f.screen.handle(key(ui::Key::space));  // after the last step the first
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

TEST_CASE("rules screen: a setting of the galaxy is one row, a click takes the next step (#1693 to #1698)",
          "[ui][rules]") {
    const auto reg = sim::rule_option_registry();
    ui::RulesScreen screen(nullptr, reg, sim::RuleMode::remake, {},
                           [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    screen.show_page(ui::RulesPage::changes);
    // One row for each setting, in the order of the Galaxy window, before the other rules of the galaxy.
    const auto& rows = screen.page_rows();
    REQUIRE(rows.size() > sim::galaxy_settings().size());
    for (std::size_t i = 0; i < sim::galaxy_settings().size(); ++i) {
        CHECK(sim::galaxy_setting_of(rows[i]->id) == &sim::galaxy_settings()[i]);
    }
    CHECK(std::ranges::count_if(rows, [](const auto* d) { return sim::galaxy_setting_of(d->id) != nullptr; }) == 11);
    const auto toggle = [&](std::string_view id) { screen.toggle(*rows[row_of(id)]); };
    toggle(kPlanets);
    CHECK(screen.state().enabled == std::vector<std::string>{"opt.galaxy.more_planets"});
    for (const std::string id : {"lots_of", "abundant", "very_rare", "rare", "fewer"}) {
        toggle(kPlanets);
        CHECK(screen.state().enabled == std::vector<std::string>{"opt.galaxy." + id + "_planets"});
    }
    toggle(kPlanets);
    CHECK(screen.state().enabled.empty());
    // The line at the bottom tells what the chosen step does.
    screen.handle(key(ui::Key::down));
    CHECK(screen.bottom_line() == "How many planets the stars have. Click for the next setting.");
    screen.handle(key(ui::Key::space));
    CHECK(screen.bottom_line() == "Stars have about a third more planets.");
    // No space monsters: the row below it stays as it is and says why (#1697).
    toggle(kMonsters);
    toggle(kNoMonsters);
    const std::vector<std::string> both{"opt.galaxy.more_planets", "opt.galaxy.more_space_monsters",
                                        "opt.galaxy.no_space_monsters"};
    CHECK(screen.state().enabled == both);
    toggle(kMonsters);
    CHECK(screen.state().enabled == both);
    for (std::size_t n = 0; n < row_of(kMonsters); ++n) {
        screen.handle(key(ui::Key::down));
    }
    screen.handle(key(ui::Key::space));
    CHECK(screen.state().enabled == both);
    CHECK(screen.bottom_line().find("\"No space monsters\" is on") == 0);
    CHECK(screen.click_sound(click(ui::rules_line_rect(row_of(kMonsters) + 1)).pos) == ui::ClickSound::none);
    CHECK(screen.click_sound(click(ui::rules_line_rect(row_of(kNoMonsters) + 1)).pos) == ui::ClickSound::field);
    toggle(kNoMonsters);
    toggle(kMonsters);
    CHECK(screen.state().enabled ==
          std::vector<std::string>{"opt.galaxy.lots_of_space_monsters", "opt.galaxy.more_planets"});
    // Classic has none of the rows.
    ui::RulesScreen classic(nullptr, reg, sim::RuleMode::classic, {},
                            [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    CHECK(std::ranges::none_of(classic.page_rows(),
                               [](const auto* d) { return sim::galaxy_setting_of(d->id) != nullptr; }));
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
    f.screen.set_step(row_of(kStars), 4);  // 1.5 times the stars: the wish has room at once
    CHECK(f.screen.empires()->players() == 13);
    press(1);  // no more than 13
    CHECK(f.screen.empires()->players() == 13);
    press(0);
    CHECK(f.screen.empires()->players() == 12);
    CHECK(f.screen.cursor() == sim::galaxy_settings().size());
    f.press(1);  // Original: the stars go back, the number with them
    CHECK(f.screen.empires()->players() == 8);
    CHECK(f.screen.empires()->wanted == 12);
    f.screen.handle(wheel(kStars, -1));
    f.screen.handle(wheel(kStars, -1));  // half the stars: three empires have room (#1693)
    CHECK(f.screen.empires()->players() == 3);
    f.screen.set_step(row_of(kStars), 7);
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

// The window Galaxy ends at the last number and has "?" below 2; the page of the options goes round, so there it stands
// before 2 as well. One sentence serves both.
TEST_CASE("galaxy settings screen: the help says where the random number of empires is (#2639)", "[ui][rules]") {
    Fixture f;
    sim::EmpireRoom wish;
    wish.wanted = 8;
    f.screen.offer_empires(wish, 0, [](const sim::EmpireRoom&) {});  // the smallest galaxy: 8 is the last number
    const auto press = [&](std::size_t arrow) {
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow)));
        f.screen.handle(click(ui::galaxy_arrow_rect(arrow), ui::InputEvent::Type::mouse_up));
    };
    press(1);
    CHECK_FALSE(f.screen.empires()->random);
    CHECK(f.screen.empires()->players() == 8);
    for (int n = 0; n < 7; ++n) {
        press(0);
    }
    CHECK(f.screen.empires()->random);
    sim::EmpireRoom ring;
    ring.wanted = ring.most = 8;
    ring.cycle();
    REQUIRE(ring.random);
    ring.cycle();
    CHECK(ring.players() == 2);
    CHECK(ui::empire_help(ring, Language::english).find("Before 2 comes \"?\"") != std::string::npos);
    CHECK(ui::empire_help(ring, Language::german).find("Vor der 2 kommt \"?\"") != std::string::npos);
}

TEST_CASE("rules screen: every change of the galaxy moves the number of empires (#647)", "[ui][rules]") {
    const auto reg = sim::rule_option_registry();
    const auto room = std::make_shared<sim::EmpireRoom>();
    room->wanted = 13;
    std::vector<std::string> taken;
    ui::RulesScreen screen(nullptr, reg, sim::RuleMode::remake, {"opt.galaxy.half_more_stars"},
                           [&taken](const std::vector<std::string>& ids) {
                               taken = ids;
                               return ui::Transition::pop();
                           });
    screen.offer_galaxy_settings(room, 0);
    CHECK(room->players() == 13);
    const sim::RuleOptionDef& stars = *sim::find_rule_option(reg, "opt.galaxy.half_stars");  // stands for its row
    for (const int most : {13, 13, 13, 3, 6, 8, 10, 13}) {                                   // 1.75, 2, 3, 0.5 ... 1.5
        screen.toggle(stars);
        CHECK(room->players() == most);
    }
    screen.set_preset(sim::RulePreset::none);
    CHECK(room->players() == 8);
    CHECK(room->wanted == 13);
    // Through the galaxy window: BACK drops everything, ACCEPT takes the stars and the number (#1690).
    for (const bool accept : {false, true}) {
        auto opened = screen.handle(key(ui::Key::character, 'g'));
        REQUIRE(opened.kind == ui::Transition::Kind::replace);
        auto& window = dynamic_cast<ui::GalaxySettingsScreen&>(*opened.next);
        window.set_step(row_of(kStars), 4);
        for (int i = 0; i < 3; ++i) {
            window.handle(click(ui::galaxy_arrow_rect(0)));
            window.handle(click(ui::galaxy_arrow_rect(0), ui::InputEvent::Type::mouse_up));
        }
        window.handle(key(accept ? ui::Key::enter : ui::Key::escape));
        CHECK(room->players() == (accept ? 10 : 8));
        CHECK(room->wanted == (accept ? 10 : 13));
        CHECK(taken.size() == (accept ? 1U : 0U));
    }
    // Classic never has it.
    const auto none = std::make_shared<sim::EmpireRoom>();
    none->wanted = 13;
    ui::RulesScreen classic(nullptr, reg, sim::RuleMode::classic, {},
                            [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    classic.offer_galaxy_settings(none, 3);
    CHECK(none->most == 8);
}

namespace {

// The sizes as the program's own tables give them.
sim::DimensionsOf dimensions() {
    const auto rules = content::load_galaxy_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return [table = *rules](std::uint8_t size, const sim::GalaxyOptions& options) {
        return sim::galaxy_dimensions(table, size, options);
    };
}

}  // namespace

TEST_CASE("galaxy settings screen: the number of stars is the one of the galaxy that is made (#1430)", "[ui][rules]") {
    Fixture f({"opt.galaxy.shape_32_9"});
    CHECK(f.screen.stars_words().empty());  // nobody said how large a galaxy is
    CHECK(f.screen.full_note().empty());
    f.screen.follow_dimensions(dimensions());
    CHECK(f.screen.stars_words() == "61 / 110 / 165 / 217 stars");  // the settings: no size is chosen
    CHECK(f.screen.full_note().empty());
    f.screen.offer_empires(sim::EmpireRoom{}, 3, [](const sim::EmpireRoom&) {});
    CHECK(f.screen.stars_words() == "217 stars");
    f.screen.set_step(row_of(kShape), 0);
    CHECK(f.screen.stars_words() == "71 stars");
    f.screen.set_step(row_of(kShape), 1);
    CHECK(f.screen.stars_words() == "102 stars");
    f.screen.set_step(row_of(kShape), 2);
    CHECK(f.screen.stars_words() == "139 stars");
    f.screen.set_step(row_of(kStars), 4);
    CHECK(f.screen.stars_words() == "208 stars");
    CHECK(f.screen.full_note().empty());
    f.screen.set_step(row_of(kStars), 6);
    CHECK(f.screen.stars_words() == "254 of 278 stars");
    CHECK(f.screen.full_note() ==
          "A galaxy holds at most 254 stars. So this one has 254 instead of 278 and is smaller; the distances stay.");
}

TEST_CASE("galaxy settings screen: says how many settled stars the council waits for (#1430)", "[ui][rules]") {
    for (const bool early : {false, true}) {
        std::vector<std::string> rules{"opt.galaxy.shape_32_9"};
        if (early) {
            rules.insert(rules.begin(), "opt.council.as_early_as_usual");
        }
        Fixture f(rules);
        CHECK(f.screen.council_note().empty());  // nobody said how large a galaxy is
        f.screen.follow_dimensions(dimensions());
        CHECK(f.screen.council_note() == (early ? "The council meets as early as with the original's stars."
                                                : "The council meets when half of all stars are settled."));
        f.screen.offer_empires(sim::EmpireRoom{}, 3, [](const sim::EmpireRoom&) {});
        CHECK(f.screen.council_note() == (early ? "The council meets when 35 stars are settled."
                                                : "The council meets when 108 stars are settled."));
        const sim::GalaxySetting* shape = sim::galaxy_setting_of("opt.galaxy.shape_32_9");
        f.screen.set_step(static_cast<std::size_t>(shape - sim::galaxy_settings().data()), 0);
        // The original's number: the same with both.
        CHECK(f.screen.council_note() == "The council meets when 35 stars are settled.");
        for (const bool random : {false, true}) {  // two empires never have one; a secret number is not told
            Fixture two(rules);
            two.screen.follow_dimensions(dimensions());
            two.screen.offer_empires(sim::EmpireRoom{.wanted = 2, .random = random}, 3, [](const sim::EmpireRoom&) {});
            CHECK(two.screen.council_note().empty() == !random);
        }
        f.screen.no_council();  // several people at one computer
        CHECK(f.screen.council_note().empty());
    }
}

TEST_CASE("galaxy settings screen: says what 32:9 is like (#1083)", "[ui][rules]") {
    Fixture f({"opt.galaxy.shape_21_9"});
    CHECK(f.screen.shape_note().empty());
    f.screen.set_step(row_of(kShape), 3);
    CHECK(f.screen.shape_note().starts_with("32:9 is a long galaxy"));
}

TEST_CASE("rules screen: a game with a wide galaxy of before shows its ratio and explains it (#1430, #1698)",
          "[ui][rules]") {
    ui::RulesScreen screen(nullptr, sim::rule_option_registry(), sim::RuleMode::remake, {"opt.galaxy.wide_32_9"},
                           [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    screen.set_running({});
    screen.show_page(ui::RulesPage::changes);
    CHECK(sim::galaxy_setting_shown(sim::galaxy_settings()[row_of(kShape)], screen.state().enabled) == 3);
    for (std::size_t n = 0; n <= row_of(kShape); ++n) {
        screen.handle(key(ui::Key::down));
    }
    CHECK(screen.explained_text().find("the wide galaxy of earlier versions") != std::string::npos);
    screen.handle(key(ui::Key::space));  // made is made
    CHECK(screen.state().enabled == std::vector<std::string>{"opt.galaxy.wide_32_9"});
}

TEST_CASE("galaxy settings screen: the rows go from edge to edge of a wide window (#2464)", "[ui][rules][wide]") {
    const std::size_t rows = sim::galaxy_settings().size() + 1;
    CHECK(ui::galaxy_row_rect(0) == render::Rect{56, 56, 540, 18});  // as before at 640 x 480
    for (const render::Size canvas : {render::Size{640, 480},
                                      {640, 600},
                                      {800, 600},
                                      {854, 480},
                                      {960, 540},
                                      {1280, 540},
                                      {1280, 720},
                                      {1280, 960}}) {
        CAPTURE(canvas.w, canvas.h);
        Fixture f;
        f.screen.set_canvas(canvas);
        CHECK(f.screen.canvas_width() == canvas.w);
        f.screen.offer_empires({.wanted = 5}, 1, {});
        const render::Rect first = ui::galaxy_row_rect(0, canvas), help = ui::galaxy_help_rect(canvas);
        // As far from both edges as the Rules window, and the text as wide as the names and values.
        CHECK(first.x == 56 - std::clamp((canvas.w - 640) / 2, 0, 10));
        CHECK(first.x + first.w == canvas.w - 44);
        CHECK(help.x == first.x + 2);
        CHECK(help.x + help.w == canvas.w - 54);
        for (std::size_t row = 0; row < rows; ++row) {
            const render::Rect at = ui::galaxy_row_rect(row, canvas), value = ui::galaxy_value_rect(row, canvas);
            const render::Rect left = ui::galaxy_row_arrow_rect(row, 0, canvas);
            const render::Rect right = ui::galaxy_row_arrow_rect(row, 1, canvas);
            CHECK(right.x + right.w == at.x + at.w);
            CHECK(left.x + left.w <= value.x);
            CHECK(value.x + value.w <= right.x);
            CHECK(at.y + at.h < (row + 1 < rows ? ui::galaxy_row_rect(row + 1, canvas).y : help.y));
        }
        CHECK(help.y + help.h <= ui::galaxy_button_rect(0, canvas).y);
        // Every part is where it is drawn: arrows, value, the free middle of a row, the empires, the light, Accept.
        f.screen.handle(click(ui::galaxy_row_arrow_rect(row_of(kPlanets), 1, canvas)));
        f.screen.handle(click(ui::galaxy_value_rect(row_of(kStars), canvas)));
        CHECK(f.screen.enabled().size() == 2);
        f.screen.handle(click(ui::galaxy_row_rect(row_of(kShape), canvas)));
        CHECK(f.screen.enabled().size() == 3);
        CHECK(f.screen.mark_fields().chosen == ui::galaxy_row_rect(row_of(kShape), canvas));
        const auto press = [&](render::Rect at) {
            f.screen.handle(click(at));
            f.screen.handle(click(at, ui::InputEvent::Type::mouse_up));
        };
        const auto players = f.screen.empires()->players();
        press(ui::galaxy_arrow_rect(0, canvas));
        CHECK(f.screen.empires()->players() == players - 1);
        press(ui::galaxy_button_rect(2, canvas));
        CHECK(f.done);
    }
    // A window that changes its size takes its buttons along.
    Fixture f;
    f.screen.set_canvas({1280, 720});
    f.screen.set_canvas({640, 480});
    f.press(2);
    CHECK(f.done);
}

TEST_CASE("lost press: settings of the galaxy (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::check<ui::GalaxySettingsScreen>(
        [&] {
            return std::make_unique<ui::GalaxySettingsScreen>(nullptr, std::vector<std::string>{},
                                                              [&acts](const std::vector<std::string>&) {
                                                                  ++acts;
                                                                  return ui::Transition::pop();
                                                              });
        },
        {.acts = [&acts] { return acts; }});
}
