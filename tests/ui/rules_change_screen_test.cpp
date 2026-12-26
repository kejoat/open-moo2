// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Rules window of a running game and the warning before a change (#1094), with a made-up registry and marks.
#include "openmoo2/ui/rules_change_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/rules_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using Ids = std::vector<std::string>;

namespace {

constexpr RuleOptionDef kA{"fix.area.a", RuleOptionKind::fix, true, true, "A", "A-de", "help a", "Hilfe a"};
constexpr RuleOptionDef kB{"fix.area.b", RuleOptionKind::fix, true, true, "B", "B-de", "help b", "Hilfe b"};
constexpr RuleOptionDef kC{"fix.area.c", RuleOptionKind::fix, true, true, "C", "C-de", "help c", "Hilfe c"};
constexpr std::array<RuleOptionDef, 3> kReg{kA, kB, kC};

// Only b is locked.
RunningMark mark_of(std::string_view id) noexcept {
    return id == "fix.area.b" ? RunningMark::game_made : RunningMark::open;
}

ui::InputEvent mouse(ui::InputEvent::Type type, render::Rect r, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    e.button = button;
    return e;
}
ui::Transition click(ui::Screen& screen, render::Rect r) {
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_down, r));
    return screen.handle(mouse(ui::InputEvent::Type::mouse_up, r));
}
ui::InputEvent press(ui::Key key) {
    ui::InputEvent e;
    e.key = key;
    return e;
}

}  // namespace

TEST_CASE("rules screen: in a running game the open switches change, the locked ones say why (#1094)",
          "[ui][rules][running]") {
    Ids accepted;
    bool done = false;
    ui::RulesScreen screen(nullptr, kReg, RuleMode::remake, {"fix.area.b"}, [&accepted](const Ids& ids) {
        accepted = ids;
        return ui::Transition::stay();
    });
    screen.offer_galaxy_settings();
    screen.set_running([&done] { return done; }, mark_of);
    screen.set_newer({"fix.area.c"});
    CHECK(screen.newer_note() == "1 entry came after this game was begun and is still off.");
    screen.set_newer({"fix.area.b", "fix.area.c"});  // b is locked: nothing the player could switch on
    CHECK(screen.newer_note() == "1 entry came after this game was begun and is still off.");
    // Both ways, and the locked one not at all.
    (void)click(screen, ui::rules_line_rect(1));
    CHECK(screen.state().enabled == Ids{"fix.area.a", "fix.area.b"});
    (void)click(screen, ui::rules_line_rect(1));
    CHECK(screen.state().enabled == Ids{"fix.area.b"});
    (void)click(screen, ui::rules_line_rect(2));
    CHECK(screen.state().enabled == Ids{"fix.area.b"});
    // A preset takes the open ones and says how many of the others are not as it wants them.
    (void)click(screen, ui::rules_preset_rect(2, RuleMode::remake));
    CHECK(screen.state().enabled == Ids{"fix.area.a", "fix.area.b", "fix.area.c"});
    CHECK(screen.state().note.empty());
    CHECK(screen.newer_note().empty());
    (void)click(screen, ui::rules_preset_rect(0, RuleMode::remake));
    CHECK(screen.state().enabled == Ids{"fix.area.b"});
    CHECK(screen.state().note == "1 locked entry stays as it is.");
    // The galaxy is there: no window for it.
    ui::InputEvent galaxy = press(ui::Key::character);
    galaxy.character = 'g';
    CHECK(screen.handle(galaxy).kind == ui::Transition::Kind::stay);
    (void)screen.handle(press(ui::Key::enter));
    CHECK(accepted == Ids{"fix.area.b"});
    // It stays below the warning and closes when the change was made.
    CHECK(screen.tick().kind == ui::Transition::Kind::stay);
    done = true;
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("rules screen: only Classic says that a game keeps the rules it was started with (#1094)", "[ui][rules]") {
    for (const Language language : {Language::english, Language::german}) {
        const std::string_view keeps = language == Language::german ? "behält die Regeln" : "keeps the rules";
        const auto below = [&](RuleMode mode, ui::RulesUse use) {
            ui::RulesScreen screen(nullptr, kReg, mode, {}, nullptr, language);
            screen.set_use(use);
            return screen.explained_text();
        };
        CHECK(below(RuleMode::classic, ui::RulesUse::new_game).find(keeps) != std::string::npos);
        for (const ui::RulesUse use : {ui::RulesUse::new_game, ui::RulesUse::settings, ui::RulesUse::reading}) {
            CHECK_FALSE(below(RuleMode::remake, use).empty());
            CHECK(below(RuleMode::remake, use).find(keeps) == std::string::npos);
        }
    }
}

TEST_CASE("rules screen: every reason of a locked switch has words in both languages (#1094)", "[ui][rules][running]") {
    for (const RunningMark mark :
         {RunningMark::not_judged, RunningMark::game_made, RunningMark::does_not_fit, RunningMark::no_effect}) {
        CHECK_FALSE(ui::running_mark_text(mark).en.empty());
        CHECK_FALSE(ui::running_mark_text(mark).de.empty());
    }
    CHECK(ui::running_mark_text(RunningMark::open).en.empty());
}

TEST_CASE("rules change: the warning lists what changes, Cancel changes nothing (#1094)", "[ui][rules][running]") {
    const RuleChanges changes{.on = {"fix.area.a", "fix.area.c"}, .off = {"fix.area.b"}};
    int made = 0;
    std::string problem;
    const auto window = [&](Language language, bool several) {
        return std::make_unique<ui::RulesChangeScreen>(
            nullptr, kReg, changes, ui::RulesChangeFacts{.copy = "KEPT3", .several = several},
            [&] {
                ++made;
                return problem;
            },
            language);
    };
    auto screen = window(Language::german, true);
    REQUIRE(screen->lines().size() == 5);
    CHECK(screen->lines()[0].heading);
    CHECK(screen->lines()[1].text == "A-de");
    CHECK(screen->lines()[2].on);
    CHECK(screen->lines()[3].heading);
    CHECK(screen->lines()[4].text == "B-de");
    CHECK_FALSE(screen->lines()[4].on);
    const std::vector<std::string> warning = screen->warning();
    REQUIRE(warning.size() == 4);
    CHECK(warning[0].find("unvorhergesehenen Problemen") != std::string::npos);
    CHECK(warning[1].find("KEPT3") != std::string::npos);
    CHECK(warning[3].find("einverstanden") != std::string::npos);
    CHECK(window(Language::english, false)->warning().size() == 3);  // nobody else has to agree
    // Escape, the right mouse button and Cancel.
    CHECK(screen->handle(press(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(screen->handle(mouse(ui::InputEvent::Type::mouse_down, {300, 300, 2, 2}, ui::MouseButton::right)).kind ==
          ui::Transition::Kind::pop);
    CHECK(click(*screen, ui::rules_change_button(false)).kind == ui::Transition::Kind::pop);
    CHECK(made == 0);
    // It does not work: the window stays and says why; then it works.
    problem = "no room";
    CHECK(click(*screen, ui::rules_change_button(true)).kind == ui::Transition::Kind::stay);
    CHECK(screen->problem() == "no room");
    problem.clear();
    CHECK(screen->handle(press(ui::Key::enter)).kind == ui::Transition::Kind::pop);
    CHECK(made == 2);
}

TEST_CASE("rules change: the texts fit the windows in both languages (needs MOO2_LBX_DIR)",
          "[ui][native][rules][running][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("set MOO2_LBX_DIR to the folder with the player's game files");
    }
    content::DataFiles files(content::from_utf8(dir));
    REQUIRE(files.error().empty());
    ui::Assets assets(files);
    const auto art = ui::load_console_art(assets);
    REQUIRE(art.has_value());
    ui::Surface surface;
    ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
    const ui::TextLook text = ui::rules_option_look((*art)->palette, false, false);
    ui::TextLook title = ui::rules_option_look((*art)->palette, true, false);
    title.font = 3;
    constexpr std::size_t kHelpLines = 6;
    constexpr std::int32_t kNameWidth = 500;
    for (const Language language : {Language::english, Language::german}) {
        const ui::RulesChangeScreen screen(*art, rule_option_registry(), {.on = {"fix.ui.spy_points"}},
                                           {.copy = "KEPT99", .several = true}, nullptr, language);
        std::int32_t height = 0;
        for (const std::string& paragraph : screen.warning()) {
            height += static_cast<std::int32_t>(painter.wrap(text, paragraph, ui::kRulesChangeTextWidth).size()) *
                          ui::kRulesChangePitch +
                      ui::kRulesChangeGap;
        }
        CHECK(height <= ui::kRulesChangeRoom);
        for (const RuleOptionDef& d : rule_option_registry()) {
            INFO(d.id);
            const std::string_view name = language == Language::german ? d.name_de : d.name_en;
            CHECK(painter.width(text, name) <= kNameWidth);
            // The reason stands before the explanation of a locked one: nothing of it may be cut off.
            if (running_mark(d.id) != RunningMark::open) {
                const std::string all = std::string{ui::running_mark_text(running_mark(d.id)).in(language)} + " " +
                                        std::string{language == Language::german ? d.help_de : d.help_en};
                CHECK(painter.wrap(text, all, ui::kRulesChangeTextWidth).size() <= kHelpLines);
            }
        }
    }
}
