// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Goals and events made in the campaign editor (#2100) in the program with the player's own data: the page is opened
// from the guide, its map has the names of the game, and every ready-made event happens in a test game. Needs
// MOO2_LBX_DIR; writes only into a folder of its own.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "editor_program.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/ui/editor_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using editor::EventCard;
using editor::RuleEdit;

namespace {

void change(editor::Work& work, const std::function<editor::RuleResult(const RuleEdit&)>& make) {
    const auto did = work.change_rules("step", "map", make);
    INFO(did.fault.en);
    REQUIRE(did.fault.en.empty());
}

}  // namespace

TEST_CASE("campaign editor: goals and events have the names of the game (needs MOO2_LBX_DIR)", "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor-rules-names");
    fs::create_directories(root);
    for (const Language language : {Language::english, Language::german}) {
        Program p(dir, root, save::SidecarMode::modern, language);
        auto screen = app::open_campaign_editor(p.options, p.session);
        REQUIRE(screen.has_value());
        p.stack.push(std::move(*screen));
        while (p.editor().page() != ui::EditorPage::tasks) {
            p.press(ui::Key::page_down);
        }
        for (int n = 0; n < 60 && p.editor().focus() != ui::editor_spot::kRulesPage; ++n) {
            p.press(ui::Key::tab);
        }
        p.press(ui::Key::enter);
        auto* page = dynamic_cast<ui::MapRulesScreen*>(p.stack.top());
        REQUIRE(page != nullptr);
        editor::Work& work = *p.session.editor_desk.lock()->work;
        change(work, [](const RuleEdit& e) { return e.add_event(EventCard::knowledge); });
        change(work, [](const RuleEdit& e) { return e.add_event(*editor::effect_form("give_building")); });
        for (const editor::Rule& rule : page->rules()) {
            for (const editor::RuleLine& line : rule.lines) {
                for (const editor::RulePiece& piece : line.pieces) {
                    if (piece.slot != nullptr && (piece.slot->kind == editor::SlotKind::technology ||
                                                  piece.slot->kind == editor::SlotKind::building)) {
                        INFO(piece.text);
                        CHECK(piece.text.find_first_not_of("0123456789") != std::string::npos);
                    }
                    CHECK_FALSE(piece.missing);
                }
            }
        }
        // Stars without a name of the author's have that of the game.
        for (const editor::StarFact& s : work.galaxy().stars) {
            CHECK_FALSE(s.name.empty());
        }
        p.press(ui::Key::escape);
        CHECK(p.editor().page() == ui::EditorPage::tasks);
        p.session.editor_desk.reset();
        fs::remove_all(root / "work");
    }
}

TEST_CASE("campaign editor: every ready-made event happens in a test game (needs MOO2_LBX_DIR)",
          "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor-rules-play");
    fs::create_directories(root);
    for (const bool ends : {false, true}) {
        Program p(dir, root, save::SidecarMode::modern, Language::english);
        auto screen = app::open_campaign_editor(p.options, p.session);
        REQUIRE(screen.has_value());
        p.stack.push(std::move(*screen));
        editor::Work& work = *p.session.editor_desk.lock()->work;
        const editor::Slot& turn = *editor::condition_form("turn_reached")->slot("turn");
        std::size_t events = 0;
        for (std::size_t c = 0; c < editor::kEventCards; ++c) {
            if ((static_cast<EventCard>(c) == EventCard::end) != ends) {
                continue;
            }
            change(work, [&](const RuleEdit& e) { return e.add_event(static_cast<EventCard>(c)); });
            const editor::Path when{std::string{"triggers"}, events++, std::string{"when"}};
            change(work, [&](const RuleEdit& e) { return e.set_number(when, turn, {}, 1); });
        }
        // And something that is there from the start.
        change(work, [](const RuleEdit& e) { return e.add_at_start(*editor::effect_form("give_money")); });
        p.play();
        (void)p.read_boxes();
        const std::size_t ships = p.session.save->ships.size();
        app::EditorTestBar bar(p.session, p.stack);
        REQUIRE(bar.key(press_of(ui::Key::character, 't', true)));
        ui::Surface surface;
        for (int n = 0; n < 4000 && p.session.run.active; ++n) {
            p.stack.tick();
            p.stack.draw(surface);
        }
        REQUIRE(p.session.campaign);
        const sim::MissionState& state = p.session.campaign->state;
        REQUIRE(state.triggers.size() == events);
        for (std::size_t i = 0; i < events; ++i) {
            INFO("event " << i);
            CHECK(state.triggers[i].times == 1);
        }
        if (ends) {
            CHECK(state.result == "lost");
        } else {
            CHECK(p.session.save->ships.size() >= ships);
            CHECK(state.goals.size() == 2);
            CHECK(state.goals.back().shown);
        }
        p.session.editor_desk.reset();
        fs::remove_all(root / "work");
    }
}
