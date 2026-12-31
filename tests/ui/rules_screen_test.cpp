// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Rules window behaviour with a synthetic registry (no game data): presets, toggling, pages, stubs, accept/back.
#include "openmoo2/ui/rules_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// Made-up rule options and their registry.
constexpr RuleOptionDef kA{"fix.area.a", RuleOptionKind::fix, true, true, "A", "A-de", "help a", "Hilfe a"};
constexpr RuleOptionDef kB{"fix.area.b", RuleOptionKind::fix, false, true, "B", "B-de", "help b", "Hilfe b"};
constexpr RuleOptionDef kC{"opt.area.c", RuleOptionKind::opt, true, true, "C", "C-de", "help c", "Hilfe c"};
constexpr RuleOptionDef kS{"fix.area.s", RuleOptionKind::fix, true, false, "S", "S-de", "help s", "Hilfe s"};
constexpr std::array<RuleOptionDef, 4> kReg{kA, kB, kS, kC};

// Input events for the screen under test.
ui::InputEvent click(render::Rect r) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    return e;
}

// Input events for the screen under test.
ui::InputEvent release(render::Rect r) {
    ui::InputEvent e = click(r);
    e.type = ui::InputEvent::Type::mouse_up;
    return e;
}

ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.key = k;
    return e;
}

// The rules screen and what it accepted.
struct Fixture {
    std::vector<std::string> accepted{};
    bool accepted_called = false;
    std::unique_ptr<ui::RulesScreen> screen;
    explicit Fixture(RuleMode mode, std::vector<std::string> initial = {}) {
        screen = std::make_unique<ui::RulesScreen>(nullptr, std::span<const RuleOptionDef>{kReg}, mode,
                                                   std::move(initial), [this](const std::vector<std::string>& v) {
                                                       accepted = v;
                                                       accepted_called = true;
                                                       return ui::Transition::stay();
                                                   });
    }
};

}  // namespace

TEST_CASE("rules screen: Classic lists fixes only and applies presets", "[ui][rules]") {
    Fixture f(RuleMode::classic);
    CHECK(f.screen->page_rows().size() == 3);
    f.screen->handle(click(ui::rules_preset_rect(1, RuleMode::classic)));  // All
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    f.screen->handle(click(ui::rules_preset_rect(2, RuleMode::classic)));  // Recommended
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
    f.screen->handle(click(ui::rules_preset_rect(0, RuleMode::classic)));  // None
    CHECK(f.screen->state().enabled.empty());
    // A tab click on the rule changes page does nothing in Classic.
    f.screen->handle(click(ui::rules_page_rect(1, RuleMode::classic)));
    CHECK(f.screen->state().page == ui::RulesPage::fixes);
}

TEST_CASE("rules screen: toggling rows, stubs refuse", "[ui][rules]") {
    Fixture f(RuleMode::classic);
    f.screen->handle(click(ui::rules_line_rect(2)));  // B
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.b"});
    f.screen->handle(click(ui::rules_line_rect(1)));  // A
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    f.screen->handle(click(ui::rules_line_rect(2)));  // B off
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
    f.screen->handle(click(ui::rules_line_rect(3)));  // the stub
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
    CHECK(f.screen->state().note.find("Not yet implemented") != std::string::npos);
}

TEST_CASE("rules screen: Remake has the rule changes page and Tab switches", "[ui][rules]") {
    Fixture f(RuleMode::remake);
    f.screen->handle(click(ui::rules_page_rect(1, RuleMode::remake)));
    CHECK(f.screen->state().page == ui::RulesPage::changes);
    REQUIRE(f.screen->page_rows().size() == 1);
    f.screen->handle(click(ui::rules_line_rect(1)));
    CHECK(f.screen->state().enabled == std::vector<std::string>{"opt.area.c"});
    f.screen->handle(key(ui::Key::tab));
    CHECK(f.screen->state().page == ui::RulesPage::fixes);
    f.screen->handle(click(ui::rules_preset_rect(1, RuleMode::remake)));  // "All" does not exist in Remake: no change
    CHECK(f.screen->state().enabled == std::vector<std::string>{"opt.area.c"});
    f.screen->handle(click(ui::rules_preset_rect(2, RuleMode::remake)));  // Recommended = everything implemented
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a", "fix.area.b", "opt.area.c"});
}

TEST_CASE("rules screen: keys, accept and back", "[ui][rules]") {
    Fixture f(RuleMode::classic, {"fix.area.a"});
    f.screen->handle(key(ui::Key::down));  // first press selects row 0
    f.screen->handle(key(ui::Key::down));  // row 1
    f.screen->handle(key(ui::Key::space));
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    f.screen->handle(key(ui::Key::enter));
    CHECK(f.accepted_called);
    CHECK(f.accepted == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    CHECK(f.screen->handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    // The buttons act when the mouse button is released on them.
    CHECK(f.screen->handle(click(ui::rules_button_rect(0))).kind == ui::Transition::Kind::stay);
    CHECK(f.screen->handle(release(ui::rules_button_rect(0))).kind == ui::Transition::Kind::pop);
    f.accepted_called = false;
    f.screen->handle(click(ui::rules_button_rect(1)));
    CHECK_FALSE(f.accepted_called);
    f.screen->handle(release(ui::rules_button_rect(1)));
    CHECK(f.accepted_called);
}

TEST_CASE("rules screen: Space switches only a rule that is lit (#2558)", "[ui][rules][mark]") {
    Fixture f(RuleMode::remake);
    const auto point = [&f](render::Rect r) {
        ui::InputEvent e = click(r);
        e.type = ui::InputEvent::Type::mouse_move;
        f.screen->handle(e);
    };
    f.screen->handle(key(ui::Key::down));
    REQUIRE(f.screen->state().cursor == 0);
    const std::vector<std::string> before = f.screen->state().enabled;
    for (const render::Rect& beside :
         {ui::rules_preset_rect(2, RuleMode::remake), ui::rules_page_rect(1, RuleMode::remake)}) {
        point(beside);
        CHECK_FALSE(f.screen->mark_fields().chosen);
        f.screen->handle(key(ui::Key::space));
        CHECK(f.screen->state().enabled == before);
    }
    f.screen->handle(key(ui::Key::up));  // an arrow brings the light back
    f.screen->handle(key(ui::Key::space));
    CHECK(f.screen->state().enabled != before);
}

TEST_CASE("rules screen: Classic's Space switches the line of the cursor, wherever the pointer is (#2689)",
          "[ui][rules][classic]") {
    Fixture f(RuleMode::classic);
    f.screen->handle(key(ui::Key::down));
    REQUIRE(f.screen->state().cursor == 0);
    ui::InputEvent e = click(ui::rules_preset_rect(1, RuleMode::classic));
    e.type = ui::InputEvent::Type::mouse_move;
    f.screen->handle(e);
    f.screen->handle(key(ui::Key::space));
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
}

TEST_CASE("rules screen: Shift + Enter on a preset neither accepts nor closes the window (#2557)",
          "[ui][rules][mark]") {
    Fixture f(RuleMode::remake);
    openmoo2::test::KeyWalk walk(std::move(f.screen));
    walk.press({ui::Key::left});
    walk.wait(ui::kMarkRestTicks);
    walk.explain();
    CHECK_FALSE(f.accepted_called);
    CHECK_FALSE(walk.stack.finished());
    walk.press({ui::Key::enter});
    CHECK(f.accepted_called);
}

TEST_CASE("rules screen: the rules of a running game can only be read (#540)", "[ui][rules]") {
    Fixture f(RuleMode::remake, {"fix.area.a"});
    f.screen->offer_galaxy_settings();
    f.screen->set_use(ui::RulesUse::reading);
    const std::vector<std::string> before = f.screen->state().enabled;
    f.screen->handle(click(ui::rules_line_rect(2)));
    CHECK(f.screen->state().note == "A running game keeps its rules.");
    f.screen->handle(click(ui::rules_preset_rect(0, RuleMode::remake)));
    f.screen->handle(key(ui::Key::space));
    ui::InputEvent galaxy = key(ui::Key::character);
    galaxy.character = 'g';
    CHECK(f.screen->handle(galaxy).kind == ui::Transition::Kind::stay);
    CHECK(f.screen->state().enabled == before);
    // The list can still be read: its pages, and Back where it always is; there is no Accept.
    f.screen->handle(click(ui::rules_page_rect(1, RuleMode::remake)));
    CHECK(f.screen->state().page == ui::RulesPage::changes);
    f.screen->handle(click(ui::rules_button_rect(1)));
    CHECK(f.screen->handle(release(ui::rules_button_rect(1))).kind == ui::Transition::Kind::stay);
    CHECK(f.screen->handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
    CHECK_FALSE(f.accepted_called);
    f.screen->set_canvas({640, 540});  // more rows with one button only
    CHECK(f.screen->handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("rules screen: without pictures it draws nothing", "[ui][rules]") {
    Fixture f(RuleMode::remake, {"fix.area.a"});
    ui::Surface s;
    f.screen->draw(s);
    CHECK(s.pixels().at({1, 1}) == 0);
}

namespace {

// A registry of 24 selectable fixes: more lines than the list shows at once.
std::vector<RuleOptionDef> long_registry() {
    static const std::vector<std::string> ids = [] {
        std::vector<std::string> v;
        for (int i = 1; i <= 24; ++i) {
            v.push_back("fix.a.a" + std::to_string(100 + i));
        }
        return v;
    }();
    std::vector<RuleOptionDef> reg;
    for (const std::string& id : ids) {
        reg.push_back({id, RuleOptionKind::fix, true, true, "N", "N-de", "help", "Hilfe"});
    }
    return reg;
}

// A turn of the mouse wheel.
ui::InputEvent wheel(std::int32_t rows) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_wheel;
    e.pos = {300, 200};
    e.button = ui::MouseButton::middle;
    e.wheel = rows;
    return e;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    return e;
}

// The screen on a registry longer than one page.
struct LongFixture {
    std::vector<RuleOptionDef> reg = long_registry();
    std::unique_ptr<ui::RulesScreen> screen;
    LongFixture() {
        screen = std::make_unique<ui::RulesScreen>(
            nullptr, std::span<const RuleOptionDef>{reg}, RuleMode::classic, std::vector<std::string>{},
            [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    }
};

}  // namespace

TEST_CASE("rules screen: the mouse wheel scrolls the list and stops at both ends", "[ui][rules]") {
    LongFixture f;
    REQUIRE(f.screen->page_rows().size() == 24);
    const std::size_t last = 25 - ui::kRulesLinesVisible;  // 24 options and a heading
    const ui::ListScroller& s = f.screen->scroller();
    CHECK(s.first() == 0);
    f.screen->handle(wheel(1));  // up at the top: nothing
    CHECK(s.first() == 0);
    f.screen->handle(wheel(-1));
    CHECK(s.first() == 3);
    f.screen->handle(wheel(-5));
    CHECK(s.first() == last);
    // A click after scrolling hits the option that is shown there (the heading is line 0, so line n shows n - 1).
    f.screen->handle(click(ui::rules_line_rect(0)));
    CHECK(f.screen->state().enabled == std::vector<std::string>{std::string{f.reg[last - 1].id}});
    f.screen->handle(key(ui::Key::home));
    CHECK(s.first() == 0);
    f.screen->handle(key(ui::Key::end));
    CHECK(s.first() == last);
}

TEST_CASE("rules screen: the scroll bar belongs to the list and toggles nothing", "[ui][rules]") {
    LongFixture f;
    const ui::ListScroller& s = f.screen->scroller();
    const render::Rect track = s.track();
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_down, {track.x + 5, track.y + track.h - 2}));
    CHECK(s.first() == 25 - ui::kRulesLinesVisible);
    CHECK(s.dragging());
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_move, {track.x + 5, track.y}));
    CHECK(s.first() == 0);
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_up, {track.x + 5, track.y}));
    CHECK_FALSE(s.dragging());
    CHECK(f.screen->state().enabled.empty());
    CHECK(render::intersect(ui::rules_line_rect(3), ui::rules_scroll_rect({640, 480}, RuleMode::classic)).empty());
}

// The rule texts are written with BC; a player with German data counts MC everywhere else (#1936).
TEST_CASE("rules screen: an explanation counts money in the unit of the player's data", "[ui][rules]") {
    static constexpr std::array<RuleOptionDef, 1> kMoney{
        {{"fix.area.m", RuleOptionKind::fix, true, true, "M", "M-de", "with 65,000 BC", "ab 65.000 BC oder 1 BC"}}};
    for (const std::string_view unit : {"MC", "BC"}) {
        auto art = std::make_shared<ui::ConsoleArt>();
        art->help = std::make_shared<ui::HelpBoxArt>();
        art->money = unit;
        ui::RulesScreen screen(art, kMoney, RuleMode::classic, {}, nullptr, Language::german);
        ui::InputEvent e = click(ui::rules_line_rect(1));
        e.button = ui::MouseButton::right;
        const ui::Transition t = screen.handle(e);
        const auto* help = dynamic_cast<const ui::HelpBoxScreen*>(t.next.get());
        REQUIRE(help != nullptr);
        CHECK(help->text() == std::format("ab 65.000 {0} oder 1 {0}", unit));
    }
}

TEST_CASE("rules screen: headings group the options and take no click", "[ui][rules]") {
    static constexpr std::array<RuleOptionDef, 3> kMixed{{
        {"fix.ai.x", RuleOptionKind::fix, true, true, "X", "X", "x", "x"},
        {"fix.galaxy.y", RuleOptionKind::fix, true, true, "Y", "Y", "y", "y"},
        {"fix.newgame.z", RuleOptionKind::fix, true, true, "Z", "Z", "z", "z"},
    }};
    ui::RulesScreen screen(nullptr, kMixed, RuleMode::remake, {}, nullptr);
    REQUIRE(screen.page_rows().size() == 3);
    CHECK(screen.page_rows()[0]->id == "fix.galaxy.y");  // the groups have an order of their own
    CHECK(screen.page_rows()[2]->id == "fix.ai.x");
    REQUIRE(screen.line_at(0) != nullptr);
    CHECK(screen.line_at(0)->heading);
    CHECK_FALSE(screen.line_at(1)->heading);
    CHECK_FALSE(screen.line_at(2)->heading);
    CHECK(screen.line_at(3)->heading);
    CHECK(screen.line_at(5) == nullptr);
    screen.handle(click(ui::rules_line_rect(0)));
    screen.handle(click(ui::rules_line_rect(3)));
    CHECK(screen.state().enabled.empty());
    CHECK(screen.click_sound({ui::rules_line_rect(0).x + 9, ui::rules_line_rect(0).y + 3}) == ui::ClickSound::none);
    CHECK(screen.click_sound({ui::rules_line_rect(1).x + 9, ui::rules_line_rect(1).y + 3}) == ui::ClickSound::field);
    CHECK(screen.click_sound({ui::rules_button_rect(0).x + 9, ui::rules_button_rect(0).y + 3}) ==
          ui::ClickSound::button);
    // Every option of the built-in table has a group with a title in both languages.
    for (const RuleOptionDef& d : rule_option_registry()) {
        INFO(d.id);
        const ui::Bilingual title = ui::rules_group_title(ui::rules_group(d.id));
        CHECK_FALSE(title.en.empty());
        CHECK_FALSE(title.de.empty());
        CHECK(title.en != "Other");
    }
}

TEST_CASE("rules screen: the right button asks for help on an option and goes back elsewhere", "[ui][rules]") {
    auto art = std::make_shared<ui::ConsoleArt>();
    art->help = std::make_shared<ui::HelpBoxArt>();
    ui::RulesScreen screen(art, kReg, RuleMode::classic, {}, nullptr, Language::german);
    const auto right = [&](render::Rect r) {
        ui::InputEvent e = click(r);
        e.button = ui::MouseButton::right;
        return screen.handle(e);
    };
    ui::Transition t = right(ui::rules_line_rect(1));
    REQUIRE(t.kind == ui::Transition::Kind::push);
    const auto* help = dynamic_cast<const ui::HelpBoxScreen*>(t.next.get());
    REQUIRE(help != nullptr);
    CHECK(help->title() == "A-de");
    CHECK(help->text() == "Hilfe a");
    CHECK(right(ui::rules_preset_rect(2, RuleMode::classic)).kind == ui::Transition::Kind::push);
    CHECK(screen.state().enabled.empty());  // asking changes nothing
    CHECK(right({300, 462, 4, 4}).kind == ui::Transition::Kind::pop);
    // What the guide of a campaign asks before it lets such a click through (#1405).
    CHECK(screen.left_by_right_click({301, 463}));
    const render::Rect line = ui::rules_line_rect(1);
    CHECK_FALSE(screen.left_by_right_click({line.x + line.w / 2, line.y + line.h / 2}));
}

// The page "Classic and Remake" says which mode has the key (#2211).
TEST_CASE("rules screen: E explains the marked rule in the Remake, not in Classic (#2211)", "[ui][rules][classic]") {
    auto art = std::make_shared<ui::ConsoleArt>();
    art->help = std::make_shared<ui::HelpBoxArt>();
    for (const RuleMode mode : {RuleMode::classic, RuleMode::remake}) {
        CAPTURE(mode == RuleMode::remake);
        ui::RulesScreen screen(art, kReg, mode, {}, nullptr, Language::english);
        screen.handle(key(ui::Key::down));
        ui::InputEvent e = key(ui::Key::character);
        e.character = 'e';
        CHECK((screen.handle(e).kind == ui::Transition::Kind::push) == (mode == RuleMode::remake));
    }
}

TEST_CASE("rules screen: a wheel event never toggles a row or leaves the window", "[ui][rules]") {
    Fixture f(RuleMode::classic);
    const auto t = f.screen->handle(wheel(-1));
    CHECK(t.kind == ui::Transition::Kind::stay);
    CHECK(f.screen->state().enabled.empty());
}

TEST_CASE("rules screen: the German window keeps the language and the not-yet-implemented note", "[ui][rules]") {
    Fixture f(RuleMode::classic);
    CHECK(f.screen->language() == Language::english);
    auto de = std::make_unique<ui::RulesScreen>(
        nullptr, std::span<const RuleOptionDef>{kReg}, RuleMode::classic, std::vector<std::string>{},
        [](const std::vector<std::string>&) { return ui::Transition::stay(); }, Language::german);
    CHECK(de->language() == Language::german);
    de->handle(click(ui::rules_line_rect(3)));  // the stub row
    CHECK(de->state().note.find("Noch nicht umgesetzt") != std::string::npos);
}

TEST_CASE("rules screen: more rows show more lines, the buttons stay on the lower rail", "[ui][rules][tall]") {
    // Forty options of one group: 41 lines.
    static const std::vector<std::string> ids = [] {
        std::vector<std::string> out;
        for (int i = 10; i < 50; ++i) {
            out.push_back("fix.area.n" + std::to_string(i));
        }
        return out;
    }();
    std::vector<RuleOptionDef> registry;
    for (const std::string& id : ids) {
        registry.push_back({id, RuleOptionKind::fix, true, true, "N", "N-de", "help", "Hilfe"});
    }
    CHECK(ui::rules_lines_visible(480, RuleMode::classic) == ui::kRulesLinesVisible);
    CHECK(ui::rules_lines_visible(480, RuleMode::remake) == ui::kRulesLinesVisibleRemake);
    for (const auto& [rows, lines] : {std::pair{480, 22}, {525, 25}, {540, 26}, {600, 30}, {720, 37}, {1080, 60}}) {
        CAPTURE(rows);
        const auto visible = static_cast<std::size_t>(lines);
        ui::ScreenStack stack;
        const render::Size canvas{800, rows};
        stack.set_canvas(canvas);
        auto owned =
            std::make_unique<ui::RulesScreen>(nullptr, registry, RuleMode::remake, std::vector<std::string>{},
                                              [](const std::vector<std::string>&) { return ui::Transition::quit(); });
        const ui::RulesScreen& screen = *owned;
        stack.push(std::move(owned));
        REQUIRE(stack.picture_size() == canvas);
        CHECK(screen.scroller().visible() == visible);
        CHECK(screen.scroller().scrolls() == (visible < 41));
        // The list, its bar and the line below them do not overlap.
        const render::Rect last = ui::rules_line_rect(visible - 1, canvas);
        CHECK(last.y + last.h < ui::rules_bottom_line_y(rows));
        const render::Rect bar = ui::rules_scroll_rect(canvas, RuleMode::remake);
        CHECK(bar.y + bar.h <= last.y + last.h);
        CHECK(ui::rules_bottom_line_y(rows) + 14 <= 433 + rows - 480);
        const auto press = [&](render::Rect r) {
            ui::InputEvent e = click(r);
            stack.handle(e);
            e.type = ui::InputEvent::Type::mouse_up;
            stack.handle(e);
        };
        const ui::RulesLine* line = screen.line_at(std::min<std::size_t>(visible, 41) - 1);
        REQUIRE(line != nullptr);
        press(ui::rules_line_rect(std::min<std::size_t>(visible, 41) - 1, canvas));
        CHECK(screen.state().enabled == std::vector<std::string>{ids[line->row]});
        // A page goes on by the lines shown less one; the end shows the last line.
        stack.handle(key(ui::Key::page_down));
        CHECK(screen.scroller().first() == std::min<std::size_t>(visible - 1, visible < 41 ? 41 - visible : 0));
        stack.handle(key(ui::Key::end));
        CHECK(screen.scroller().first() == (visible < 41 ? 41 - visible : 0));
        // A smaller window keeps the list in range.
        stack.set_canvas({800, 1080});
        CHECK(screen.scroller().first() == 0);
        stack.set_canvas(canvas);
        press(ui::rules_button_rect(1, canvas));
        CHECK(stack.finished());
    }
}

TEST_CASE("rules screen: another language, chosen with F10, counts at once, also in its galaxy window (#912)",
          "[ui][rules]") {
    Language now = Language::english;
    ui::RulesScreen rules(
        nullptr, sim::rule_option_registry(), RuleMode::remake, {},
        [](const std::vector<std::string>&) { return ui::Transition::stay(); }, now);
    rules.offer_galaxy_settings();
    rules.follow_language([&now] { return now; });
    now = Language::german;
    ui::InputEvent g;
    g.key = ui::Key::character;
    g.character = 'g';
    const ui::Transition opened = rules.handle(g);
    CHECK(rules.language() == Language::german);
    auto* galaxy = dynamic_cast<ui::GalaxySettingsScreen*>(opened.next.get());
    REQUIRE(galaxy != nullptr);
    now = Language::english;
    ui::InputEvent up;
    up.key = ui::Key::up;
    galaxy->handle(up);
    CHECK(galaxy->language() == Language::english);
}

// The window over an imported save, the one of a campaign and the one of the settings are told nothing (#1296).
TEST_CASE("rules screen: a window that nobody tells follows another language, too (#1296)", "[ui][rules][language]") {
    struct Back {
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::english);
    ui::RulesScreen rules(
        nullptr, sim::rule_option_registry(), RuleMode::remake, {},
        [](const std::vector<std::string>&) { return ui::Transition::stay(); }, Language::english);
    rules.offer_galaxy_settings();
    CHECK(rules.language() == Language::english);
    ui::set_access_look({}, Language::german);
    ui::InputEvent g;
    g.key = ui::Key::character;
    g.character = 'g';
    const ui::Transition opened = rules.handle(g);
    CHECK(rules.language() == Language::german);
    auto* galaxy = dynamic_cast<ui::GalaxySettingsScreen*>(opened.next.get());
    REQUIRE(galaxy != nullptr);
    ui::set_access_look({}, Language::english);
    CHECK(galaxy->language() == Language::english);
}

TEST_CASE("rules screen: the mods of the new game are named at the left (#1671)", "[ui][rules]") {
    Fixture f(RuleMode::remake, {"fix.area.b"});
    CHECK(f.screen->side_notes().empty());
    f.screen->set_mods("Busy Yards 1.0.0");
    CHECK(f.screen->side_notes() == std::vector<std::string>{"Mods: Busy Yards 1.0.0"});
    f.screen->set_mods(std::string(500, 'x'));
    CHECK(f.screen->side_notes().front().size() < 100);
}

TEST_CASE("rules screen: a line tells what is new since the player's own choice until it is on (#1027)",
          "[ui][rules]") {
    Fixture f(RuleMode::remake, {"fix.area.b"});
    CHECK(f.screen->newer_note().empty());
    f.screen->set_newer({"fix.area.a", "opt.area.c"});
    CHECK(f.screen->newer_note() ==
          "2 new entries are off (\"new\" in the list). \"Recommended\" switches them all on.");
    f.screen->toggle(kA);
    CHECK(f.screen->newer_note() == "1 new entry is off (\"new\" in the list). \"Recommended\" switches it on.");
    f.screen->toggle(kA);
    f.screen->set_preset(RulePreset::recommended);
    CHECK(f.screen->newer_note().empty());
    // German, and Accept hands over the choice as it is: nothing new is switched on by itself.
    Language now = Language::german;
    std::vector<std::string> accepted;
    ui::RulesScreen german(
        nullptr, std::span<const RuleOptionDef>{kReg}, RuleMode::remake, {"fix.area.b"},
        [&accepted](const std::vector<std::string>& v) {
            accepted = v;
            return ui::Transition::stay();
        },
        now);
    german.set_newer({"fix.area.a"});
    CHECK(german.newer_note() == "1 neuer Eintrag ist aus (\"neu\" in der Liste). \"Empfohlen\" schaltet ihn ein.");
    german.handle(key(ui::Key::enter));
    CHECK(accepted == std::vector<std::string>{"fix.area.b"});
}

TEST_CASE("rules screen: the note above the mods says that new rules are off, Classic keeps its words (#2838)",
          "[ui][rules][classic]") {
    Fixture remake(RuleMode::remake, {"fix.area.b"});
    remake.screen->set_mods("Busy Yards 1.0.0");
    remake.screen->set_newer({"fix.area.a", "opt.area.c"});
    const std::vector<std::string> notes = remake.screen->side_notes();
    REQUIRE(notes.size() == 2);
    CHECK(notes.front() == remake.screen->newer_note());
    CHECK(notes.front().find("are off") != std::string::npos);
    ui::RulesScreen german(nullptr, std::span<const RuleOptionDef>{kReg}, RuleMode::remake, {"fix.area.b"}, nullptr,
                           Language::german);
    german.set_newer({"fix.area.a", "opt.area.c"});
    CHECK(german.newer_note() == "2 neue Einträge sind aus (\"neu\" in der Liste). \"Empfohlen\" schaltet alle ein.");
    // What a campaign has locked cannot be switched on by "Recommended": it is not promised.
    Fixture locked(RuleMode::remake, {"fix.area.b"});
    locked.screen->set_open([](std::string_view id) { return id != "fix.area.a"; });
    locked.screen->set_newer({"fix.area.a"});
    CHECK(locked.screen->newer_note().empty());
    locked.screen->set_newer({"fix.area.a", "opt.area.c"});
    CHECK(locked.screen->newer_note().starts_with("1 new entry is off"));
    Fixture classic(RuleMode::classic, {});
    classic.screen->set_newer({"fix.area.a"});
    CHECK(classic.screen->newer_note() == "1 entry is new since your last choice. \"Recommended\" switches it on.");
}

TEST_CASE("rules screen: a rule with three ways is one line, a click takes the next way (#756)", "[ui][rules]") {
    std::vector<std::string> accepted;
    ui::RulesScreen screen(nullptr, rule_option_registry(), RuleMode::remake, {},
                           [&accepted](const std::vector<std::string>& v) {
                               accepted = v;
                               return ui::Transition::stay();
                           });
    screen.show_page(ui::RulesPage::changes);
    const std::string all = "opt.combat.black_holes_all_lost", defender = "opt.combat.black_holes_defender_lost";
    const auto listed = [&screen](const std::string& id) {
        return std::ranges::count_if(screen.page_rows(), [&id](const RuleOptionDef* d) { return d->id == id; });
    };
    CHECK(listed(all) == 1);
    CHECK(listed(defender) == 0);
    const RuleOptionDef& line = *find_rule_option(rule_option_registry(), all);
    screen.toggle(line);
    CHECK(screen.state().enabled == std::vector<std::string>{all});
    screen.toggle(line);
    CHECK(screen.state().enabled == std::vector<std::string>{defender});
    screen.handle(key(ui::Key::enter));
    CHECK(accepted == std::vector<std::string>{defender});
    screen.toggle(line);
    CHECK(screen.state().enabled.empty());  // as in the original
}

TEST_CASE("rules screen: Down without a mark goes on from what is in sight, not from the top (#1391)", "[ui][rules]") {
    LongFixture f;
    f.screen->handle(key(ui::Key::end));
    REQUIRE_FALSE(f.screen->state().cursor);
    const std::size_t scrolled = f.screen->scroller().first();
    REQUIRE(scrolled > 1);
    const std::size_t top = f.screen->line_at(0)->row;
    f.screen->handle(key(ui::Key::down));
    CHECK(f.screen->state().cursor == top);
    CHECK(f.screen->scroller().first() == scrolled);
}

TEST_CASE("rules screen: after a page of scrolling Space switches an option in sight (#1387)", "[ui][rules]") {
    LongFixture f;
    f.screen->handle(key(ui::Key::end));
    CHECK_FALSE(f.screen->state().cursor);  // no mark before, none after
    f.screen->handle(key(ui::Key::home));
    f.screen->handle(key(ui::Key::down));
    REQUIRE(f.screen->state().cursor == 0);
    f.screen->handle(key(ui::Key::end));
    const std::size_t shown = f.screen->line_at(0)->row;
    REQUIRE(shown > 0);
    CHECK(f.screen->state().cursor == shown);
    f.screen->handle(key(ui::Key::space));
    CHECK(f.screen->state().enabled == std::vector<std::string>{std::string{f.reg[shown].id}});
    // The scroll bar pulled back to the top.
    for (int n = 0; n < 30; ++n) {
        f.screen->handle(key(ui::Key::down));
    }
    const render::Rect track = f.screen->scroller().track();
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_down, {track.x + 5, track.y + track.h - 2}));
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_move, {track.x + 5, track.y}));
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_up, {track.x + 5, track.y}));
    REQUIRE(f.screen->scroller().first() == 0);
    CHECK(f.screen->state().cursor == f.screen->line_at(ui::kRulesLinesVisible - 1)->row);
}

TEST_CASE("rules screen: the Remake uses the whole width, in two columns where both have room (#1448)",
          "[ui][rules][wide]") {
    // The real rules: many groups, so headings stand everywhere.
    const auto registry = rule_option_registry();
    constexpr std::int32_t kEdge = 48;  // from the frame's edge to the scroll bar
    for (const auto& [canvas, columns] : {std::pair{render::Size{640, 480}, 1U},
                                          {render::Size{800, 600}, 1U},
                                          {render::Size{940, 540}, 1U},
                                          {render::Size{942, 540}, 2U},
                                          {render::Size{960, 540}, 2U},
                                          {render::Size{1260, 540}, 2U},
                                          {render::Size{1280, 720}, 2U}}) {
        CAPTURE(canvas.w, canvas.h);
        ui::ScreenStack stack;
        stack.set_canvas(canvas);
        auto owned =
            std::make_unique<ui::RulesScreen>(nullptr, registry, RuleMode::remake, std::vector<std::string>{}, nullptr);
        ui::RulesScreen& screen = *owned;
        stack.push(std::move(owned));
        REQUIRE(screen.frame_size() == canvas);
        const std::size_t half = ui::rules_lines_visible(canvas.h, RuleMode::remake);
        const std::size_t visible = screen.scroller().visible();
        REQUIRE(ui::rules_list_columns(canvas.w) == columns);
        REQUIRE(visible == columns * half);
        // The places: the presets at the left edge, the bar at the right one, the list between them.
        const render::Rect bar = screen.scroller().bar();
        CHECK(bar.x + bar.w == canvas.w - kEdge);
        const render::Rect preset = ui::rules_preset_rect(0, RuleMode::remake, canvas.w);
        CHECK(preset.x == (canvas.w == 640 ? 58 : 48));
        const render::Rect first = ui::rules_line_rect(0, canvas);
        const render::Rect last = ui::rules_line_rect(visible - 1, canvas);
        CHECK(preset.x + preset.w < first.x);
        CHECK(last.x + last.w <= bar.x);
        CHECK(last.y + last.h < ui::rules_bottom_line_y(canvas.h));
        CHECK(screen.button_places().at(0) == ui::rules_button_rect(0, canvas));
        CHECK(screen.button_places().at(1).x == 484 + (canvas.w - 640) / 2);  // as in the Galaxy window (#1690)
        if (columns == 2) {
            CHECK(ui::rules_line_rect(half, canvas).y == first.y);
            CHECK(ui::rules_line_rect(half, canvas).x >= first.x + first.w);
        }
        // Down goes through every rule, each is seen when it is marked; a click there finds the same one.
        const auto place_of = [&](std::size_t row) {
            std::optional<std::size_t> at;
            for (std::size_t v = 0; v < visible; ++v) {
                if (const ui::RulesLine* line = screen.line_at(v);
                    line != nullptr && !line->heading && line->row == row) {
                    at = v;
                }
            }
            return at;
        };
        const auto no_heading_alone = [&] {
            const ui::RulesLine* const end = columns == 2 ? screen.line_at(half - 1) : nullptr;
            return end == nullptr || !end->heading;
        };
        const std::size_t rules = screen.page_rows().size();
        for (std::size_t row = 0; row < rules; ++row) {
            CAPTURE(row);
            stack.handle(key(ui::Key::down));
            REQUIRE(screen.state().cursor == row);
            const auto at = place_of(row);
            REQUIRE(at);
            CHECK(no_heading_alone());
            const std::string before = screen.bottom_line();
            ui::InputEvent over = click(ui::rules_line_rect(*at, canvas));
            over.type = ui::InputEvent::Type::mouse_move;
            stack.handle(over);
            CHECK(screen.state().cursor == row);
            CHECK(screen.bottom_line() == before);
        }
        for (std::size_t row = rules; row-- > 0;) {
            CAPTURE(row);
            REQUIRE(screen.state().cursor == row);
            CHECK(place_of(row));
            stack.handle(key(ui::Key::up));
        }
        // By pages no line is passed over, down and up.
        std::vector<bool> seen(rules);
        const auto look = [&] {
            for (std::size_t row = 0; row < rules; ++row) {
                seen[row] = seen[row] || place_of(row).has_value();
            }
            CHECK(no_heading_alone());
            CHECK(place_of(*screen.state().cursor));
        };
        const auto by_pages = [&](ui::Key page) {
            seen.assign(rules, false);
            look();
            for (std::size_t n = 0; n < rules; ++n) {
                stack.handle(key(page));
                look();
            }
            CHECK(std::ranges::count(seen, false) == 0);
        };
        by_pages(ui::Key::page_down);
        by_pages(ui::Key::page_up);
        stack.handle(key(ui::Key::end));
        CHECK(place_of(rules - 1));
        // The end is the end of the bar, too; a last place is empty only where a heading has moved.
        const std::size_t bottom = screen.scroller().first();
        ui::InputEvent notch;
        notch.type = ui::InputEvent::Type::mouse_wheel;
        notch.pos = {first.x + 9, first.y + 9};
        notch.wheel = -1;
        stack.handle(notch);
        CHECK(screen.scroller().first() == bottom);
        if (screen.line_at(visible - 1) == nullptr) {
            const render::Rect up = screen.scroller().arrow(0);
            stack.handle(click(up));
            stack.handle(release(up));
            CHECK(screen.scroller().first() + 1 == bottom);
            CHECK_FALSE(place_of(rules - 1));
        }
        // The wheel: line by line, whatever place a heading takes.
        for (std::size_t n = 0; n < rules; ++n) {
            ui::InputEvent wheel;
            wheel.type = ui::InputEvent::Type::mouse_wheel;
            wheel.pos = {first.x + 9, first.y + 9};
            wheel.wheel = 1;
            stack.handle(wheel);
            CHECK(no_heading_alone());
        }
        CHECK(place_of(0));
    }
}

TEST_CASE("rules screen: Left and Right go to the other column (#1448)", "[ui][rules][wide]") {
    const render::Size canvas{960, 540};
    ui::ScreenStack stack;
    stack.set_canvas(canvas);
    auto owned = std::make_unique<ui::RulesScreen>(nullptr, rule_option_registry(), RuleMode::remake,
                                                   std::vector<std::string>{}, nullptr);
    const ui::RulesScreen& screen = *owned;
    stack.push(std::move(owned));
    stack.handle(key(ui::Key::right));
    CHECK_FALSE(screen.state().cursor);  // nothing is marked
    const std::size_t half = ui::rules_lines_visible(canvas.h, RuleMode::remake);
    std::size_t line = 0;
    for (std::size_t n = 0; n < 5; ++n) {
        stack.handle(key(ui::Key::down));
    }
    while (screen.line_at(line)->heading || screen.line_at(line)->row != screen.state().cursor) {
        ++line;
    }
    const auto marked = screen.state().cursor;
    stack.handle(key(ui::Key::right));
    const ui::RulesLine* const beside = screen.line_at(half + line);
    REQUIRE(beside != nullptr);
    CHECK(screen.state().cursor > marked);
    CHECK((beside->heading || screen.state().cursor == beside->row));
    const auto there = screen.state().cursor;
    stack.handle(key(ui::Key::right));
    CHECK(screen.state().cursor == there);  // there is no third one
    stack.handle(key(ui::Key::left));
    CHECK(*screen.state().cursor + 1 >= *marked);
    CHECK(screen.state().cursor < there);
    // One column: the keys do nothing.
    stack.set_canvas({800, 600});
    const auto now = screen.state().cursor;
    stack.handle(key(ui::Key::right));
    CHECK(screen.state().cursor == now);
}

TEST_CASE("rules screen: Classic keeps its 640 columns in a wide window (#1448)", "[ui][rules][wide][classic]") {
    ui::ScreenStack stack;
    stack.set_canvas({1280, 720});
    auto owned = std::make_unique<ui::RulesScreen>(nullptr, rule_option_registry(), RuleMode::classic,
                                                   std::vector<std::string>{}, nullptr);
    const ui::RulesScreen& screen = *owned;
    stack.push(std::move(owned));
    CHECK_FALSE(screen.wide());
    CHECK(screen.sides() != nullptr);
    CHECK(screen.frame_size().w == 640);
    CHECK(screen.scroller().bar() == ui::rules_scroll_rect({640, 720}, RuleMode::classic));
    CHECK(screen.button_places().at(1) == ui::rules_button_rect(1, {640, 720}));
}

TEST_CASE("rules screen: two columns that hold every line need no bar, but a heading that moves takes a place (#1448)",
          "[ui][rules][wide]") {
    const render::Size canvas{960, 540};
    const std::size_t half = ui::rules_lines_visible(canvas.h, RuleMode::remake);
    // As many lines as places, with a heading on top; the second one at the end of the first column, or elsewhere.
    for (const bool at_the_end : {false, true}) {
        CAPTURE(at_the_end);
        const std::size_t before = at_the_end ? half - 2 : half - 6;
        std::vector<std::string> ids;
        for (std::size_t n = 0; n < 2 * half - 2; ++n) {
            ids.push_back((n < before ? "fix.galaxy.n" : "fix.ui.n") + std::to_string(100 + n));
        }
        std::vector<RuleOptionDef> registry;
        for (const std::string& id : ids) {
            registry.push_back({id, RuleOptionKind::fix, true, true, "N", "N-de", "help", "Hilfe"});
        }
        ui::ScreenStack stack;
        stack.set_canvas(canvas);
        auto owned =
            std::make_unique<ui::RulesScreen>(nullptr, registry, RuleMode::remake, std::vector<std::string>{}, nullptr);
        const ui::RulesScreen& screen = *owned;
        stack.push(std::move(owned));
        CHECK(screen.scroller().scrolls() == at_the_end);
        CHECK((screen.line_at(half - 1) == nullptr) == at_the_end);
        stack.handle(key(ui::Key::end));
        bool last = false;
        for (std::size_t v = 0; v < 2 * half; ++v) {
            const ui::RulesLine* const line = screen.line_at(v);
            last = last || (line != nullptr && !line->heading && line->row + 1 == ids.size());
        }
        CHECK(last);
    }
}

TEST_CASE("rules screen: the marked rule stays in sight when the window gets smaller (#1448)", "[ui][rules][wide]") {
    ui::ScreenStack stack;
    stack.set_canvas({960, 540});
    auto owned = std::make_unique<ui::RulesScreen>(nullptr, rule_option_registry(), RuleMode::remake,
                                                   std::vector<std::string>{}, nullptr);
    const ui::RulesScreen& screen = *owned;
    stack.push(std::move(owned));
    for (int n = 0; n < 40; ++n) {
        stack.handle(key(ui::Key::down));
    }
    const auto marked = screen.state().cursor;
    REQUIRE(screen.scroller().first() == 0);  // in the second column
    for (const render::Size canvas : {render::Size{900, 540}, {640, 480}, {1280, 480}, {1280, 720}, {700, 480}}) {
        CAPTURE(canvas.w, canvas.h);
        stack.set_canvas(canvas);
        CHECK(screen.state().cursor == marked);
        bool seen = false;
        for (std::size_t v = 0; v < screen.scroller().visible(); ++v) {
            const ui::RulesLine* const line = screen.line_at(v);
            seen = seen || (line != nullptr && !line->heading && line->row == marked);
        }
        CHECK(seen);
    }
}

TEST_CASE("rules screen: a guide's box leaves the presets, the first column and the bar in sight (#1448)",
          "[ui][rules][wide][tutorial]") {
    for (const render::Size canvas :
         {render::Size{640, 480}, {800, 600}, {854, 480}, {960, 540}, {1280, 540}, {1280, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        ui::RulesScreen screen(nullptr, rule_option_registry(), RuleMode::remake, {}, nullptr);
        screen.set_canvas(canvas);
        for (const ui::GuideButton button : {ui::GuideButton::accept, ui::GuideButton::back}) {
            ui::GuideAnswer answer;
            screen.guide_place({.part = ui::GuidePart::button, .button = button}, answer);
            REQUIRE(answer.mark);
            CHECK(answer.mark->place == ui::rules_button_rect(button == ui::GuideButton::accept ? 1 : 0, canvas));
            if (canvas.w == 640) {  // no room beside the list: as it was
                CHECK_FALSE(answer.inside);
                CHECK(answer.rather.empty());
                continue;
            }
            REQUIRE(answer.inside);
            ui::TutorialKeep keep{.box = answer.rather, .inside = *answer.inside};
            const auto at = ui::tutorial_layout(answer.mark->place, keep, canvas, 2, 0);
            REQUIRE(at);
            const auto free = [&](const render::Rect& r) { return render::intersect(at->box, r).empty(); };
            CHECK(free(screen.scroller().bar()));
            CHECK(at->box.y + at->box.h < ui::rules_bottom_line_y(canvas.h));
            for (const std::size_t n : {0U, 1U}) {
                CHECK(free(ui::rules_page_rect(n, RuleMode::remake, canvas.w)));
            }
            CHECK(free(ui::rules_preset_rect(0, RuleMode::remake, canvas.w)));
            CHECK(free(ui::rules_place_rect(2, canvas.w)));
            if (ui::rules_list_columns(canvas.w) == 2) {
                for (std::size_t v = 0; v < ui::rules_lines_visible(canvas.h, RuleMode::remake); ++v) {
                    CHECK(free(ui::rules_line_rect(v, canvas)));
                }
            }
        }
    }
}

TEST_CASE("rules screen: a running game shows how many picks it was started with (#2461)", "[ui][rules]") {
    for (const Language language : {Language::english, Language::german}) {
        const std::vector<std::string> begun{"opt.newgame.race_picks_20"};
        ui::RulesScreen screen(
            nullptr, rule_option_registry(), RuleMode::remake, begun,
            [](const std::vector<std::string>&) { return ui::Transition::stay(); }, language);
        screen.set_running({});
        screen.show_page(ui::RulesPage::changes);
        const auto row = std::ranges::find_if(screen.page_rows(), [](const RuleOptionDef* d) {
            return std::string_view{d->id}.starts_with("opt.newgame.race_picks");
        });
        REQUIRE(row != screen.page_rows().end());
        CHECK(screen.remark(**row).find("20") != std::string::npos);
        screen.toggle(**row);  // it was made with the game
        CHECK(screen.state().enabled == begun);
        // A rule that is only on or off still says that it is locked.
        const auto locked = std::ranges::find_if(screen.page_rows(), [](const RuleOptionDef* d) {
            return running_mark(d->id) != RunningMark::open && rule_choice_of(d->id) == nullptr &&
                   galaxy_setting_of(d->id) == nullptr;
        });
        REQUIRE(locked != screen.page_rows().end());
        CHECK(screen.remark(**locked) == (language == Language::german ? "fest" : "locked"));
    }
}

TEST_CASE("rules screen: the help of a row that cannot change asks for no click (#2605)", "[ui][rules]") {
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string hint = german ? "Ein Klick" : "Click for";
        for (const bool running : {false, true}) {
            CAPTURE(german, running);
            ui::RulesScreen screen(
                nullptr, rule_option_registry(), RuleMode::remake, {},
                [](const std::vector<std::string>&) { return ui::Transition::stay(); }, language);
            if (running) {
                screen.set_running({});
            }
            screen.show_page(ui::RulesPage::changes);
            std::size_t picks = 0;
            std::size_t hints = 0;
            for (std::size_t n = 0; n < screen.page_rows().size(); ++n) {
                (void)screen.handle(key(ui::Key::down));
                REQUIRE(screen.state().cursor == n);
                const std::string text = screen.explained_text();
                const std::string_view id = screen.page_rows()[n]->id;
                const bool open = !running || running_mark(id) == RunningMark::open;
                if (id.starts_with("opt.newgame.race_picks")) {
                    ++picks;
                    CHECK((text.find(hint) != std::string::npos) == open);
                    CHECK(text.ends_with('.'));
                }
                hints += !open && text.find(hint) != std::string::npos ? 1U : 0U;
            }
            CHECK(picks == 1);
            CHECK(hints == 0);
        }
    }
}

// The hint alone goes: also while nothing can be switched, and not a sentence that only begins like it (#2605).
TEST_CASE("rules screen: only the hint to click leaves the help of a rule nobody can change (#2605)", "[ui][rules]") {
    const auto text_of = [](Language language, ui::RulesPage page, std::string_view id, bool reading) {
        ui::RulesScreen screen(
            nullptr, rule_option_registry(), RuleMode::remake, {},
            [](const std::vector<std::string>&) { return ui::Transition::stay(); }, language);
        if (reading) {
            screen.set_use(ui::RulesUse::reading);
        } else {
            screen.set_open([](std::string_view) { return false; });  // a campaign has set every rule
        }
        screen.show_page(page);
        for (const RuleOptionDef* row : screen.page_rows()) {
            (void)screen.handle(key(ui::Key::down));
            if (std::string_view{row->id}.starts_with(id)) {
                return screen.explained_text();
            }
        }
        return std::string{};
    };
    for (const bool reading : {false, true}) {
        CAPTURE(reading);
        CHECK(text_of(Language::german, ui::RulesPage::fixes, "fix.ui.message_to_colony", reading)
                  .find("1.31: Ein Klick auf eine Meldung") != std::string::npos);
        const std::string english =
            text_of(Language::english, ui::RulesPage::changes, "opt.newgame.race_picks", reading);
        CHECK(english.find("How many picks") != std::string::npos);
        CHECK(english.find("Click for") == std::string::npos);
        const std::string german = text_of(Language::german, ui::RulesPage::changes, "opt.newgame.race_picks", reading);
        CHECK(german.find("Wie viele Picks") != std::string::npos);
        CHECK(german.find("Ein Klick") == std::string::npos);
    }
}
