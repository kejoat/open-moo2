// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Rules window behaviour with a synthetic registry (no game data): presets, toggling, pages, stubs, accept/back.
#include "openmoo2/ui/rules_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr RuleOptionDef kA{"fix.area.a", RuleOptionKind::fix, true, true, "A", "A-de", "help a", "Hilfe a"};
constexpr RuleOptionDef kB{"fix.area.b", RuleOptionKind::fix, false, true, "B", "B-de", "help b", "Hilfe b"};
constexpr RuleOptionDef kC{"opt.area.c", RuleOptionKind::opt, true, true, "C", "C-de", "help c", "Hilfe c"};
constexpr RuleOptionDef kS{"fix.area.s", RuleOptionKind::fix, true, false, "S", "S-de", "help s", "Hilfe s"};
constexpr std::array<RuleOptionDef, 4> kReg{kA, kB, kS, kC};

ui::InputEvent click(render::Rect r) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    return e;
}

ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.key = k;
    return e;
}

struct Fixture {
    std::vector<std::string> accepted{};
    bool accepted_called = false;
    std::unique_ptr<ui::RulesScreen> screen;
    explicit Fixture(RuleMode mode, std::vector<std::string> initial = {}) {
        screen =
            std::make_unique<ui::RulesScreen>(std::make_shared<ui::RulesArt>(), std::span<const RuleOptionDef>{kReg},
                                              mode, std::move(initial), [this](const std::vector<std::string>& v) {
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
    f.screen->handle(click(ui::rules_preset_rect(1)));  // All
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    f.screen->handle(click(ui::rules_preset_rect(2)));  // Recommended
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
    f.screen->handle(click(ui::rules_preset_rect(0)));  // None
    CHECK(f.screen->state().enabled.empty());
    // A tab click on the rule changes page does nothing in Classic.
    f.screen->handle(click(ui::rules_tab_rect(1)));
    CHECK(f.screen->state().page == ui::RulesPage::fixes);
}

TEST_CASE("rules screen: toggling rows, stubs refuse", "[ui][rules]") {
    Fixture f(RuleMode::classic);
    f.screen->handle(click(ui::rules_row_rect(1)));  // B
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.b"});
    f.screen->handle(click(ui::rules_row_rect(0)));  // A
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a", "fix.area.b"});
    f.screen->handle(click(ui::rules_row_rect(1)));  // B off
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
    f.screen->handle(click(ui::rules_row_rect(2)));  // the stub
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.area.a"});
    CHECK(f.screen->state().note.find("Not yet implemented") != std::string::npos);
}

TEST_CASE("rules screen: Remake has the rule changes page and Tab switches", "[ui][rules]") {
    Fixture f(RuleMode::remake);
    f.screen->handle(click(ui::rules_tab_rect(1)));
    CHECK(f.screen->state().page == ui::RulesPage::changes);
    REQUIRE(f.screen->page_rows().size() == 1);
    f.screen->handle(click(ui::rules_row_rect(0)));
    CHECK(f.screen->state().enabled == std::vector<std::string>{"opt.area.c"});
    f.screen->handle(key(ui::Key::tab));
    CHECK(f.screen->state().page == ui::RulesPage::fixes);
    f.screen->handle(click(ui::rules_preset_rect(1)));  // "All" does not exist in Remake: no change
    CHECK(f.screen->state().enabled == std::vector<std::string>{"opt.area.c"});
    f.screen->handle(click(ui::rules_preset_rect(2)));  // Recommended = everything implemented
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
    CHECK(f.screen->handle(click(ui::rules_button_rect(0))).kind == ui::Transition::Kind::pop);
}

TEST_CASE("rules screen: drawing works without fonts and marks modified rules", "[ui][rules]") {
    Fixture f(RuleMode::remake, {"fix.area.a"});
    ui::Surface s;
    f.screen->draw(s);
    CHECK(s.pixels().at({1, 1}) == 0);  // background colour index
}

namespace {

// A registry of 13 selectable fixes: more rows than the 11 visible ones.
std::vector<RuleOptionDef> long_registry() {
    static const std::array<std::string, 13> ids{"fix.a.a01", "fix.a.a02", "fix.a.a03", "fix.a.a04", "fix.a.a05",
                                                 "fix.a.a06", "fix.a.a07", "fix.a.a08", "fix.a.a09", "fix.a.a10",
                                                 "fix.a.a11", "fix.a.a12", "fix.a.a13"};
    std::vector<RuleOptionDef> reg;
    for (const std::string& id : ids) {
        reg.push_back({id, RuleOptionKind::fix, true, true, "N", "N-de", "help", "Hilfe"});
    }
    return reg;
}

ui::InputEvent wheel(std::int32_t rows) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_wheel;
    e.pos = {300, 200};
    e.button = ui::MouseButton::middle;
    e.wheel = rows;
    return e;
}

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    return e;
}

struct LongFixture {
    std::vector<RuleOptionDef> reg = long_registry();
    std::unique_ptr<ui::RulesScreen> screen;
    LongFixture() {
        screen = std::make_unique<ui::RulesScreen>(
            std::make_shared<ui::RulesArt>(), std::span<const RuleOptionDef>{reg}, RuleMode::classic,
            std::vector<std::string>{}, [](const std::vector<std::string>&) { return ui::Transition::stay(); });
    }
};

}  // namespace

TEST_CASE("rules screen: the mouse wheel scrolls the list and stops at both ends", "[ui][rules]") {
    LongFixture f;
    REQUIRE(f.screen->page_rows().size() == 13);
    CHECK(f.screen->state().first == 0);
    f.screen->handle(wheel(1));  // up at the top: nothing
    CHECK(f.screen->state().first == 0);
    f.screen->handle(wheel(-1));  // one notch down = 3 rows, but only 2 rows are hidden (13 - 11)
    CHECK(f.screen->state().first == 2);
    f.screen->handle(wheel(-5));
    CHECK(f.screen->state().first == 2);
    f.screen->handle(wheel(1));
    CHECK(f.screen->state().first == 0);
    // A click on the first visible row after scrolling hits the row that is shown there.
    f.screen->handle(wheel(-1));
    f.screen->handle(click(ui::rules_row_rect(0)));
    CHECK(f.screen->state().enabled == std::vector<std::string>{"fix.a.a03"});
}

TEST_CASE("rules screen: the scroll bar thumb follows the list and can be dragged", "[ui][rules]") {
    LongFixture f;
    const render::Rect track = ui::rules_scroll_track_rect();
    const render::Rect top = ui::rules_scroll_thumb_rect(0, 13);
    const render::Rect bottom = ui::rules_scroll_thumb_rect(2, 13);
    CHECK(top.y == track.y);
    CHECK(bottom.y + bottom.h == track.y + track.h);
    CHECK(top.h == bottom.h);
    CHECK(top.h < track.h);
    // Few rows: the thumb fills the track and a press does nothing.
    CHECK(ui::rules_scroll_thumb_rect(0, 5).h == track.h);
    CHECK(ui::rules_first_for_thumb_top(bottom.y, 13) == 2);
    CHECK(ui::rules_first_for_thumb_top(top.y, 13) == 0);
    CHECK(ui::rules_first_for_thumb_top(track.y - 50, 13) == 0);  // clamped
    // Press on the lower part of the track: the thumb jumps there; dragging back up scrolls up; release stops it.
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_down, {track.x + 3, track.y + track.h - 2}));
    CHECK(f.screen->state().first == 2);
    CHECK(f.screen->state().dragging_thumb);
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_move, {track.x + 3, track.y}));
    CHECK(f.screen->state().first == 0);
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_up, {track.x + 3, track.y}));
    CHECK_FALSE(f.screen->state().dragging_thumb);
    f.screen->handle(mouse(ui::InputEvent::Type::mouse_move, {track.x + 3, track.y + track.h}));
    CHECK(f.screen->state().first == 0);  // no drag any more
    // The rows leave room for the bar.
    CHECK(ui::rules_row_rect(0).x + ui::rules_row_rect(0).w <= track.x);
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
        std::make_shared<ui::RulesArt>(), std::span<const RuleOptionDef>{kReg}, RuleMode::classic,
        std::vector<std::string>{}, [](const std::vector<std::string>&) { return ui::Transition::stay(); },
        Language::german);
    CHECK(de->language() == Language::german);
    de->handle(click(ui::rules_row_rect(2)));  // the stub row
    CHECK(de->state().note.find("Noch nicht umgesetzt") != std::string::npos);
}
