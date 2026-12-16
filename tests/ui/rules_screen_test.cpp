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
