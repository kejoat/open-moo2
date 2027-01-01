// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The program without its window for the tests of the campaign editor (#1638): a session with the player's own data and
// the stack of its screens. Needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::test {

namespace fs = std::filesystem;

inline ui::InputEvent press_of(ui::Key what, char letter = 0, bool ctrl = false) {
    return {.key = what, .character = letter, .ctrl = ctrl};
}

// The program without its window: a session with the data and the stack of its screens.
struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    int menus = 0;

    Program(const std::string& data, const fs::path& campaigns, save::SidecarMode mode, Language language) {
        options.headless = true;
        options.data_dir = data;
        options.campaign_dir = content::to_utf8(campaigns);
        options.seed = 77;
        session.program_mode = session.game_mode = mode;
        session.language = language;
        session.language_chosen = true;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.main_menu = [this]() -> ui::Transition {
            ++menus;
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        app::install_campaigns(options, session);
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    // Enter and Space as somebody presses them who has seen the window (#1420).
    void press(ui::Key what, char letter = 0, bool ctrl = false) {
        for (int n = 0; (what == ui::Key::enter || what == ui::Key::space) && n <= ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        stack.handle(press_of(what, letter, ctrl));
    }
    void open_list() {
        auto list = app::open_campaign_list(options, session);
        INFO((list ? std::string{} : list.error()));
        REQUIRE(list.has_value());
        stack.push(std::move(*list));
    }
    [[nodiscard]] ui::EditorScreen& editor() {
        auto* screen = dynamic_cast<ui::EditorScreen*>(stack.top());
        REQUIRE(screen != nullptr);
        return *screen;
    }
    // PLAY IT with the keys alone.
    void play() {
        for (int n = 0; n < 100 && editor().focus() != ui::editor_spot::kPlay; ++n) {
            press(ui::Key::tab);
        }
        press(ui::Key::enter);
        REQUIRE(stack.top()->name() == "galaxy-map");
        REQUIRE(app::editor_test_runs(session));
    }
    // Enter on every box until the map or another screen stays on top.
    std::vector<std::string> read_boxes() {
        std::vector<std::string> titles;
        for (int guard = 0; guard < 60; ++guard) {
            const std::string_view name = stack.top()->name();
            if (const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(stack.top())) {
                titles.push_back(box->title());
                press(ui::Key::enter);
            } else if (dynamic_cast<const ui::CampaignPage*>(stack.top()) != nullptr) {  // after a map, or the card
                titles.emplace_back(name);
                press(ui::Key::enter);
            } else if (name == "galaxy-map" || name == "main-menu" || name == "campaign-editor") {
                stack.tick();
            } else {  // the name of the home star
                press(ui::Key::enter);
            }
        }
        return titles;
    }
};

inline std::string data_dir() {
    return content::environment_variable("MOO2_LBX_DIR");
}

}  // namespace openmoo2::test
