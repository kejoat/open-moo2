// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of a new game before a campaign (#994): what the campaign has set does not react, what is open goes round
// the allowed values only, and without a campaign everything is as before. Made-up pictures, no game data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/campaign_note.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

InputEvent event(InputEvent::Type type, render::Point at, MouseButton button = MouseButton::left) {
    InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    return e;
}
InputEvent press(Key key, char c = 0) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = key;
    e.character = c;
    return e;
}
InputEvent down(render::Point at) {
    return event(InputEvent::Type::mouse_down, at);
}
render::Point option_at(sim::OptionKind kind) {
    const render::Point at = kOptionPictureAt[static_cast<std::size_t>(kind)];
    return {at.x + 10, at.y + 10};
}

// A page with pictures of nothing and a help box.
std::shared_ptr<const NewGameOptionsArt> page_art() {
    auto art = std::make_shared<NewGameOptionsArt>();
    for (auto& row : art->switches) {
        row.fill(std::make_shared<render::Sprite>());
    }
    for (auto& row : art->buttons) {
        row.fill(std::make_shared<render::Sprite>());
    }
    art->help = std::make_shared<HelpBoxArt>();
    return art;
}

}  // namespace

TEST_CASE("campaign windows: the page of the options goes round the open values only", "[ui][campaign]") {
    std::vector<sim::NewGameSettings> accepted;
    NewGameOptionsScreen page(page_art(), [&](const sim::NewGameSettings& s) {
        accepted.push_back(s);
        return Transition::stay();
    });
    sim::NewGameSettings start;
    start.galaxy_size = 0;
    start.players = 10;
    page.set_settings(start);
    OptionLimits limits;
    limits.values[static_cast<std::size_t>(sim::OptionKind::galaxy_size)] = {0, 2};
    limits.values[static_cast<std::size_t>(sim::OptionKind::players)] = {6, 8, 10, 0};
    limits.switches = {false, true, false};
    page.limit(limits);
    const auto now = [&] { return page.state().settings; };

    // The smallest galaxy holds eight: ten come back with the larger one.
    page.handle(down(option_at(sim::OptionKind::galaxy_size)));
    CHECK(now().galaxy_size == 2);
    CHECK(now().players == 10);
    page.handle(down(option_at(sim::OptionKind::galaxy_size)));
    CHECK(now().galaxy_size == 0);
    CHECK(now().players == 8);
    page.handle(down(option_at(sim::OptionKind::galaxy_size)));
    CHECK(now().players == 10);
    // By click and by wheel, with the number by lot at the end.
    page.handle(down(option_at(sim::OptionKind::players)));
    CHECK(now().random_players);
    CHECK(page.tooltip(option_at(sim::OptionKind::players)).find("6, 8, 10, ?") != std::string::npos);
    page.handle(down(option_at(sim::OptionKind::players)));
    CHECK(now().players == 6);
    InputEvent wheel = event(InputEvent::Type::mouse_wheel, option_at(sim::OptionKind::players));
    wheel.wheel = 1;
    page.handle(wheel);
    CHECK(now().players == 8);

    // What is set: a box, for both buttons of the mouse, and no change.
    const sim::NewGameSettings before = now();
    for (const MouseButton button : {MouseButton::left, MouseButton::right}) {
        const auto box =
            page.handle(event(InputEvent::Type::mouse_down, option_at(sim::OptionKind::difficulty), button));
        CHECK(box.kind == Transition::Kind::push);
    }
    const auto own = page.help().own;
    const auto explained = [&](render::Point at) {
        return std::ranges::any_of(own, [&](const render::Rect& r) { return r.contains(at); });
    };
    CHECK(explained(option_at(sim::OptionKind::difficulty)));
    CHECK_FALSE(explained(option_at(sim::OptionKind::galaxy_size)));
    const auto help =
        page.handle(event(InputEvent::Type::mouse_down, option_at(sim::OptionKind::players), MouseButton::right));
    CHECK(help.kind == Transition::Kind::push);
    CHECK(now() == before);
    const render::Point battles{kOptionSwitchAt[0].x + 5, kOptionSwitchAt[0].y + 5};
    CHECK(page.handle(down(battles)).kind == Transition::Kind::push);
    CHECK(now() == before);
    CHECK(page.tooltip(battles) == "Set by the campaign");
    const auto held = page.held_buttons();
    CHECK(std::ranges::none_of(held, [&](const HeldButton& b) { return b.field.contains(battles); }));
    page.handle(down({kOptionSwitchAt[1].x + 5, kOptionSwitchAt[1].y + 5}));
    CHECK(now().random_events != before.random_events);
    page.handle(down({470, 402}));
    REQUIRE(accepted.size() == 1);
    CHECK(accepted[0] == now());

    // A number by lot between two, without a choice.
    limits.values[static_cast<std::size_t>(sim::OptionKind::players)].clear();
    limits.drawn = {3, 6};
    limits.language = Language::german;
    page.limit(limits);
    CHECK(page.tooltip(option_at(sim::OptionKind::players)).starts_with("3 bis 6 Reiche"));
    CHECK(page.tooltip(battles) == "Von der Kampagne festgelegt");
    CHECK(page.handle(press(Key::escape)).kind == Transition::Kind::pop);  // CANCEL's key here, too (#1418)
}

// The number of empires is random: the plate names what the campaign allows, not the number clicked last or drawn.
TEST_CASE("campaign windows: the plate of a random number shows the limits of the campaign (#2636)", "[ui][campaign]") {
    constexpr auto kPlayers = static_cast<std::size_t>(sim::OptionKind::players);
    NewGameOptionsScreen page(page_art(), nullptr);
    sim::NewGameSettings start;
    start.galaxy_size = 1;
    start.players = 4;
    page.set_settings(start);
    OptionLimits limits;
    limits.values[kPlayers] = {3, 4, 5, 0};
    page.limit(limits);
    const std::pair<int, int> three_to_five{3, 5};
    const auto wheel = [&](int by) {
        InputEvent e = event(InputEvent::Type::mouse_wheel, option_at(sim::OptionKind::players));
        e.wheel = by;
        page.handle(e);
    };
    page.handle(down(option_at(sim::OptionKind::players)));
    page.handle(down(option_at(sim::OptionKind::players)));  // after 5
    REQUIRE(page.state().settings.random_players);
    CHECK(page.state().by_lot == three_to_five);
    wheel(1);
    REQUIRE(page.state().settings.players == 3);
    wheel(-1);  // below 3
    REQUIRE(page.state().settings.random_players);
    CHECK(page.state().by_lot == three_to_five);

    // Drawn by the campaign, without a choice.
    start.random_players = true;
    page.set_settings(start);
    limits.values[kPlayers].clear();
    limits.drawn = {3, 6};
    page.limit(limits);
    CHECK(page.state().by_lot == std::pair<int, int>{3, 6});
    // Only what fits into the galaxy is drawn: the smallest one holds eight.
    start.galaxy_size = 0;
    page.set_settings(start);
    limits.drawn = {3, 10};
    page.limit(limits);
    CHECK(page.state().by_lot == std::pair<int, int>{3, 8});
    CHECK(page.tooltip(option_at(sim::OptionKind::players)).starts_with("3 to 8 empires"));
    // Another first map may be smaller than the one the page shows: the campaign says for how many there is room.
    start.galaxy_size = 3;
    page.set_settings(start);
    int room = 6;
    limits.room = [&room](const sim::NewGameSettings&) { return room; };
    page.limit(limits);
    CHECK(page.state().by_lot == std::pair<int, int>{3, 6});
    page.follow([] { return std::pair{Language::english, sim::GalaxyOptions{}}; });
    room = 9;  // other rules
    page.tick();
    CHECK(page.state().by_lot == std::pair<int, int>{3, 9});
}

TEST_CASE("campaign windows: a page without a campaign is the usual one", "[ui][campaign]") {
    NewGameOptionsScreen page(page_art(), nullptr);
    CHECK(page.tooltip(option_at(sim::OptionKind::players)).empty());
    const std::uint8_t before = page.state().settings.difficulty;
    page.handle(down(option_at(sim::OptionKind::difficulty)));
    CHECK(page.state().settings.difficulty == before + 1);
}

TEST_CASE("campaign windows: a race the campaign does not allow cannot be taken", "[ui][campaign]") {
    std::vector<int> chosen;
    auto art = std::make_shared<RaceSelectArt>();
    for (auto& row : art->buttons) {
        row.fill(std::make_shared<render::Sprite>());
    }
    RaceSelectScreen races(art, [&](std::uint8_t race) {
        chosen.push_back(race);
        return Transition::stay();
    });
    std::array<bool, kRaceButtons> closed{};
    closed.fill(true);
    closed[4] = false;
    races.set_closed(closed, {.en = "not here", .de = "nicht hier"});
    for (std::size_t b = 0; b < kRaceButtons; ++b) {
        const render::Point at = race_button_origin(b);
        races.handle(down({at.x + 5, at.y + 5}));
        CHECK(races.state().lit == (b == 4));
    }
    CHECK(chosen == std::vector{4});
    // Without a mouse the mark goes to this one only (#1420).
    const MarkFields marks = races.mark_fields();
    REQUIRE(marks.places.size() == 1);
    const render::Point open = race_button_origin(4);
    CHECK(marks.places[0].contains(render::Point{open.x + 5, open.y + 5}));
}

TEST_CASE("campaign windows: an open row with a value is marked like an open switch (#1693)", "[ui][campaign][rules]") {
    const auto registry = sim::rule_option_registry();
    RulesScreen rules(nullptr, registry, sim::RuleMode::remake, {"opt.galaxy.rare_space_monsters"}, nullptr);
    const auto monsters = [](std::string_view id) {
        return id == "opt.galaxy.no_wormholes" ||
               sim::galaxy_setting_of(id) == sim::galaxy_setting_of("opt.galaxy.more_space_monsters");
    };
    const auto remark = [&](std::string_view id) { return rules.remark(*sim::find_rule_option(registry, id)); };
    const std::string_view row = "opt.galaxy.very_rare_space_monsters", other = "opt.galaxy.very_rare_planets";
    CHECK(remark(row) == "rare");  // no campaign
    rules.set_open(monsters);
    CHECK(remark(row) == "your choice: rare");
    CHECK(remark("opt.galaxy.no_wormholes") == "your choice");
    CHECK(remark(other) == "normal");
    CHECK(remark("opt.combat.black_holes_all_lost") == "original");
    rules.set_open([](std::string_view) { return true; });  // everything is open: nothing to point out
    CHECK(remark(row) == "rare");
}

TEST_CASE("campaign windows: only the open rules can be switched", "[ui][campaign][rules]") {
    const auto registry = sim::rule_option_registry();
    constexpr std::string_view kOpen = "opt.galaxy.no_wormholes";
    const std::vector<std::string> start =
        sim::preset_options(registry, sim::RuleMode::remake, sim::RulePreset::recommended);
    RulesScreen rules(nullptr, registry, sim::RuleMode::remake, start, nullptr);
    rules.set_open([&](std::string_view id) { return id == kOpen; });
    // The list begins at the open one.
    REQUIRE(rules.state().cursor.has_value());
    CHECK(rules.page_rows()[*rules.state().cursor]->id == kOpen);
    rules.handle(press(Key::space));
    CHECK(rules.state().enabled.size() == start.size() + 1);
    for (const sim::RuleOptionDef* def : rules.page_rows()) {
        if (def->id != kOpen) {
            rules.toggle(*def);
            CHECK(rules.state().note == "Set by the campaign");
        }
    }
    CHECK(rules.state().enabled.size() == start.size() + 1);
    // The line at the bottom says it for the marked rule, also without a click (#1094).
    rules.handle(press(Key::down));
    REQUIRE(rules.page_rows()[*rules.state().cursor]->id != kOpen);
    CHECK(rules.bottom_line() == kSetByCampaignHelp.en);
    // A preset takes back only what is open.
    rules.set_preset(sim::RulePreset::none);
    CHECK(rules.state().enabled == start);
    rules.set_preset(sim::RulePreset::recommended);
    CHECK(rules.state().enabled == start);
}

TEST_CASE("campaign list: only the difficulties of the campaign can be chosen", "[ui][campaign]") {
    std::vector<std::size_t> levels;
    CampaignListScreen list(nullptr,
                            {{.title = "A", .levels = {true, false, true}},
                             {.title = "B"},
                             {.title = "C", .levels = {false, false, true}},
                             {.title = "D", .level_later = true}},
                            "nothing", Language::english, [&](std::size_t, std::size_t level) {
                                levels.push_back(level);
                                return Transition::stay();
                            });
    CHECK(list.level() == 2);  // "normal" gives way
    list.handle(press(Key::character, '2'));
    CHECK(list.level() == 2);
    list.handle(press(Key::character, '1'));
    CHECK(list.level() == 0);
    list.handle(press(Key::down));
    CHECK(list.level() == 0);
    list.handle(press(Key::down));
    CHECK(list.level() == 2);
    list.handle(press(Key::down));
    list.handle(press(Key::character, '1'));  // asked for behind the list
    list.handle(press(Key::enter));
    CHECK(levels == std::vector<std::size_t>{2});
}
