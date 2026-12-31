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

#include "lost_press.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/sim/rule_lines.hpp"
#include "openmoo2/sim/rule_options.hpp"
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

TEST_CASE("rules screen: the Remake has one line at the bottom, Classic its explanation (S150)", "[ui][rules]") {
    const auto opened = [](RuleMode mode, Language language) {
        return std::make_unique<ui::RulesScreen>(nullptr, rule_option_registry(), mode, Ids{}, nullptr, language);
    };
    // Nothing is pointed at: how to get more. Only Classic says that a game keeps its rules.
    CHECK(opened(RuleMode::remake, Language::english)->bottom_line().find("right click or E") != std::string::npos);
    CHECK(opened(RuleMode::remake, Language::german)->bottom_line().find("Rechtsklick oder E") != std::string::npos);
    CHECK(opened(RuleMode::classic, Language::english)->explained_text().find("keeps the rules") != std::string::npos);
    // A rule: its short sentence. A preset and a page: what they are. A click that did nothing: why.
    auto screen = opened(RuleMode::remake, Language::english);
    screen->handle(press(ui::Key::down));
    const RuleOptionDef& first = *screen->page_rows().front();
    CHECK(screen->bottom_line() == rule_line(first.id)->en);
    CHECK(screen->explained_text() == first.help_en);  // the whole one is still there
    ui::InputEvent over = mouse(ui::InputEvent::Type::mouse_move, ui::rules_preset_rect(2, RuleMode::remake));
    screen->handle(over);
    CHECK(screen->bottom_line().find("we recommend") != std::string::npos);
    over = mouse(ui::InputEvent::Type::mouse_move, ui::rules_page_rect(1, RuleMode::remake));
    screen->handle(over);
    CHECK(screen->bottom_line().find("the original never had") != std::string::npos);
    // In a running game a locked one says why instead.
    screen->set_running({}, [](std::string_view) noexcept { return RunningMark::game_made; });
    screen->handle(press(ui::Key::down));
    CHECK(screen->bottom_line() == ui::running_mark_text(RunningMark::game_made).en);
    CHECK(screen->explained_text().find(ui::running_mark_text(RunningMark::game_made).en) == 0);
}

TEST_CASE("rules screen: before a new game a first player reads that he may go on (#1526)", "[ui][rules][classic]") {
    const auto notes = [](RuleMode mode, ui::RulesUse use, bool changed, bool newer) {
        ui::RulesScreen screen(nullptr, kReg, mode, {}, nullptr);
        screen.set_preset(RulePreset::recommended);
        screen.offer_galaxy_settings(mode == RuleMode::remake ? std::make_shared<EmpireRoom>() : nullptr, 0);
        if (newer) {
            screen.set_newer({"fix.area.a"});
        }
        if (changed) {
            screen.toggle(kA);
        }
        screen.set_use(use);
        return screen.side_notes();
    };
    const auto fresh = notes(RuleMode::remake, ui::RulesUse::new_game, false, false);
    REQUIRE(fresh.size() == 1);
    CHECK(fresh.front().find("need not change") != std::string::npos);
    CHECK(notes(RuleMode::remake, ui::RulesUse::new_game, true, false).empty());
    CHECK(notes(RuleMode::remake, ui::RulesUse::settings, false, false).empty());
    CHECK(notes(RuleMode::classic, ui::RulesUse::new_game, false, false).empty());
    const auto news = notes(RuleMode::remake, ui::RulesUse::new_game, true, true);
    REQUIRE(news.size() == 1);
    CHECK(news.front().find("1 new entry is off") != std::string::npos);  // not only that it is new (#2838)
}

TEST_CASE("rules screen: the answer to a click goes when something else is pointed at (#1094)",
          "[ui][rules][running]") {
    ui::RulesScreen screen(nullptr, kReg, RuleMode::remake, {"fix.area.b"}, nullptr);
    screen.set_running({}, mark_of);
    const auto point = [&screen](render::Rect r) {
        (void)screen.handle(mouse(ui::InputEvent::Type::mouse_move, r));
        return screen.bottom_line();
    };
    const auto none = ui::rules_preset_rect(0, RuleMode::remake);
    const auto recommended = ui::rules_preset_rect(2, RuleMode::remake);
    const std::string answer = "1 locked entry stays as it is.";
    const std::string about = point(recommended);
    (void)point(ui::rules_line_rect(1));  // the first rule is the marked one
    const auto click_none = [&] {
        (void)point(none);
        (void)click(screen, none);
        CHECK(screen.bottom_line() == answer);
        CHECK(point(none) == answer);  // the pointer still trembles there
    };
    click_none();
    CHECK(point(recommended) == about);
    click_none();
    CHECK(point(ui::rules_page_rect(1, RuleMode::remake)) != answer);
    click_none();
    CHECK(point(ui::rules_line_rect(1)) != answer);  // the rule that was marked before
    click_none();
    const render::Rect nothing{5, 470, 1, 1};
    CHECK(point(nothing) == answer);                 // there is nothing else to say
    CHECK(point(ui::rules_line_rect(1)) != answer);  // also by the way over an empty place
    // The answer of a window that can only be read.
    screen.set_use(ui::RulesUse::reading);
    (void)point(none);
    (void)click(screen, none);
    CHECK(screen.bottom_line() != about);
    CHECK(point(recommended) == about);
}

TEST_CASE("rules screen: the window is the same before a game and in one (S150)", "[ui][rules][running]") {
    const auto of = [](ui::RulesUse use) {
        auto screen =
            std::make_unique<ui::RulesScreen>(nullptr, rule_option_registry(), RuleMode::remake, Ids{}, nullptr);
        if (use == ui::RulesUse::running) {
            screen->set_running({});
        } else {
            screen->set_use(use);
        }
        screen->set_canvas({854, 600});
        return screen;
    };
    const auto before = of(ui::RulesUse::new_game);
    for (const ui::RulesUse use : {ui::RulesUse::settings, ui::RulesUse::running, ui::RulesUse::reading}) {
        const auto now = of(use);
        CHECK(now->scroller().visible() == before->scroller().visible());
        CHECK(now->scroller().bar() == before->scroller().bar());
        CHECK(now->page_rows() == before->page_rows());
        CHECK(now->button_places() == before->button_places());
    }
}

TEST_CASE("rules screen: E opens the whole explanation in the Remake, a page takes the mark along (S150)",
          "[ui][rules]") {
    auto art = std::make_shared<ui::ConsoleArt>();
    art->help = std::make_shared<ui::HelpBoxArt>();
    ui::InputEvent explain = press(ui::Key::character);
    explain.character = 'e';
    for (const RuleMode mode : {RuleMode::remake, RuleMode::classic}) {
        ui::RulesScreen screen(art, rule_option_registry(), mode, {}, nullptr);
        CHECK(screen.handle(explain).kind == ui::Transition::Kind::stay);  // nothing is marked
        screen.handle(press(ui::Key::down));
        ui::Transition t = screen.handle(explain);
        if (mode == RuleMode::classic) {
            CHECK(t.kind == ui::Transition::Kind::stay);
            screen.handle(press(ui::Key::page_down));
            // Here, too: Space never switches a rule that is out of sight (#1391).
            CHECK(screen.state().cursor.value_or(0) > 0);
            continue;
        }
        REQUIRE(t.kind == ui::Transition::Kind::push);
        const auto* box = dynamic_cast<const ui::HelpBoxScreen*>(t.next.get());
        REQUIRE(box != nullptr);
        CHECK(box->text() == screen.page_rows().front()->help_en);
        const auto marked_in_sight = [&screen] {
            for (std::size_t v = 0; v < screen.scroller().visible(); ++v) {
                const ui::RulesLine* line = screen.line_at(v);
                if (line != nullptr && !line->heading && line->row == screen.state().cursor) {
                    return true;
                }
            }
            return false;
        };
        for (const ui::Key pressed : {ui::Key::page_down, ui::Key::page_down, ui::Key::page_up, ui::Key::end,
                                      ui::Key::page_up, ui::Key::home, ui::Key::page_down}) {
            screen.handle(press(pressed));
            CHECK(marked_in_sight());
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
    // The place it names is the one of the load list: behind the button Folder, "Sicherungen" (#1936).
    CHECK(warning[1].find("Ordner") != std::string::npos);
    CHECK(warning[1].find("\"Sicherungen\"") != std::string::npos);
    CHECK(window(Language::english, false)->warning()[1].find("\"Backups\"") != std::string::npos);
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
    const ui::TextLook text = ui::rules_option_look((*art)->palette, true, false);
    constexpr std::int32_t kNameWidth = 500, kNotesWidth = 149, kLinePitch = 13;
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const ui::RulesChangeScreen screen(*art, rule_option_registry(), {.on = {"fix.ui.spy_points"}},
                                           {.copy = "KEPT99", .several = true}, nullptr, language);
        std::int32_t height = 0;
        for (const std::string& paragraph : screen.warning()) {
            height += static_cast<std::int32_t>(painter.wrap(text, paragraph, ui::kRulesChangeTextWidth).size()) *
                          ui::kRulesChangePitch +
                      ui::kRulesChangeGap;
        }
        CHECK(height <= ui::kRulesChangeRoom);
        // Why the game could not be saved stands there instead (#2239): the longest one, with a very long folder.
        app::Session session;
        session.game_mode = save::SidecarMode::modern;
        session.program_mode = save::SidecarMode::modern;
        session.language = language;
        const std::string why =
            app::file_not_saved_text(session, content::from_utf8("Z:/" + std::string(230, 'M')) / "KEPT99.omsave");
        CHECK(static_cast<std::int32_t>(painter.wrap(text, why, ui::kRulesChangeTextWidth).size()) *
                  ui::kRulesChangePitch <=
              ui::kRulesChangeRoom);
        const auto one_line = [&](std::string_view sentence) {
            INFO(sentence << ": " << painter.width(text, sentence) << " pixels");
            CHECK_FALSE(sentence.empty());
            CHECK(painter.width(text, sentence) <= ui::kRulesTextWidth);
        };
        // The one line at the bottom of the Rules window: every rule, every reason, presets, pages and the hint.
        for (const RuleOptionDef& d : rule_option_registry()) {
            INFO(d.id);
            const RuleLine* const line = rule_line(d.id);
            REQUIRE(line != nullptr);
            one_line(german ? line->de : line->en);
            CHECK(painter.width(text, german ? d.name_de : d.name_en) <= kNameWidth);
        }
        for (const RunningMark mark :
             {RunningMark::not_judged, RunningMark::game_made, RunningMark::does_not_fit, RunningMark::no_effect}) {
            one_line(ui::running_mark_text(mark).in(language));
        }
        ui::RulesScreen rules(*art, rule_option_registry(), RuleMode::remake, {}, nullptr, language);
        one_line(rules.bottom_line());
        for (const std::size_t preset : {0U, 2U, 3U}) {
            rules.handle(mouse(ui::InputEvent::Type::mouse_move, ui::rules_preset_rect(preset, RuleMode::remake)));
            one_line(rules.bottom_line());
        }
        for (const std::size_t page : {0U, 1U}) {
            rules.handle(mouse(ui::InputEvent::Type::mouse_move, ui::rules_page_rect(page, RuleMode::remake)));
            one_line(rules.bottom_line());
        }
        // The player's own places, empty and filled, with the mouse and with the keys, and what a click answers
        // (#1687).
        for (const bool filled : {false, true}) {
            rules.handle(mouse(ui::InputEvent::Type::mouse_move, ui::rules_place_rect(2)));
            one_line(rules.bottom_line());
            rules.handle(press(ui::Key::left));
            for (int n = 0; rules.state().at_place != 2U && n < 9; ++n) {
                rules.handle(press(ui::Key::down));
            }
            one_line(rules.bottom_line());
            if (filled) {
                rules.empty_place(2);
            } else {
                rules.use_place(2);
            }
            one_line(rules.bottom_line());
        }
        rules.set_preset(RulePreset::custom);  // there is none
        one_line(rules.bottom_line());
        rules.toggle(*rules.page_rows().front());
        rules.handle(mouse(ui::InputEvent::Type::mouse_move, ui::rules_preset_rect(3, RuleMode::remake)));
        one_line(rules.bottom_line());
        for (const bool offered : {false, true}) {
            if (offered) {
                rules.offer_galaxy_settings();
            }
            for (const ui::RulesButton button : {ui::kRulesOriginal, ui::kRulesGalaxy}) {
                rules.handle(mouse(ui::InputEvent::Type::mouse_move, ui::rules_button_rect(button)));
                one_line(rules.bottom_line());
            }
        }
        one_line(ui::kGalaxyMade.in(language));
        rules.set_running({});
        rules.set_preset(RulePreset::none);
        rules.set_preset(RulePreset::recommended);
        one_line(rules.bottom_line());
        // The notes at the left end above that line, with everything at once that can stand there.
        ui::RulesScreen reading(*art, rule_option_registry(), RuleMode::remake, {}, nullptr, language);
        auto room = std::make_shared<EmpireRoom>();
        room->wanted = 13;
        reading.offer_galaxy_settings(room, 0);
        reading.set_newer(preset_options(rule_option_registry(), RuleMode::remake, RulePreset::recommended));
        // The same with the sentence for a first player.
        ui::RulesScreen first(*art, rule_option_registry(), RuleMode::remake, {}, nullptr, language);
        first.set_preset(RulePreset::recommended);
        first.offer_galaxy_settings(room, 0);
        // Two mods with long names above them.
        const std::string mods = std::string(60, 'm') + " 1.0.0, " + std::string(60, 'n') + " 1.0.0";
        reading.set_mods(mods);
        first.set_mods(mods);
        for (const ui::RulesScreen* const with_notes : {&reading, &first}) {
            const std::vector<std::string> notes = with_notes->side_notes();
            CHECK(notes.size() == 3);
            std::int32_t y = ui::rules_notes_top() - 7;  // no gap behind the last one
            for (const std::string& note : notes) {
                y += 7;
                for (const std::string& part : painter.wrap(text, note, kNotesWidth)) {
                    CHECK(painter.width(text, part) <= kNotesWidth);
                    y += kLinePitch;
                }
            }
            CHECK(y < ui::rules_bottom_line_y(ui::kScreenSize.h));
        }
    }
}

TEST_CASE("lost press: windows of the rules (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.acts = [&acts] { return acts; }};
    RuleChanges changes;
    for (int i = 0; i < 60; ++i) {
        changes.on.emplace_back("fix.area.a");
    }
    lost_press::check<ui::RulesChangeScreen>(
        [&] {
            return std::make_unique<ui::RulesChangeScreen>(
                nullptr, kReg, changes, ui::RulesChangeFacts{.copy = "KEPT3", .several = true},
                [&acts] {
                    ++acts;
                    return std::string{};
                },
                Language::english);
        },
        more);
    lost_press::check<ui::RulesScreen>(
        [&] {
            return std::make_unique<ui::RulesScreen>(nullptr, sim::rule_option_registry(), RuleMode::remake, Ids{},
                                                     [&acts](const Ids&) {
                                                         ++acts;
                                                         return ui::Transition::pop();
                                                     });
        },
        more);
}
