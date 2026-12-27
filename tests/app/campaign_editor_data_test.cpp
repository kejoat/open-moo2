// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The campaign editor in the program with the player's own data (#1638): from the list to a page, a test game with its
// bar and the way back, the galaxy the author saw, and Classic, which has no way in. Needs MOO2_LBX_DIR; writes only
// into a folder of its own.
#include <algorithm>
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
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

ui::InputEvent press_of(ui::Key what, char letter = 0, bool ctrl = false) {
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
    void press(ui::Key what, char letter = 0, bool ctrl = false) { stack.handle(press_of(what, letter, ctrl)); }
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
            } else if (name == "galaxy-map" || name == "main-menu" || name == "campaign-editor") {
                stack.tick();
            } else {  // the name of the home star
                press(ui::Key::enter);
            }
        }
        return titles;
    }
};

std::string data_dir() {
    return content::environment_variable("MOO2_LBX_DIR");
}

}  // namespace

TEST_CASE("campaign editor: from the list to a test and back (needs MOO2_LBX_DIR)", "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor");
    fs::create_directories(root);
    for (const Language language : {Language::english, Language::german}) {
        Program p(dir, root, save::SidecarMode::modern, language);
        const std::vector<std::string> rules{"fix.ui.queue_moves"};
        p.session.new_game_rule_options = rules;
        p.open_list();
        // Tab goes to MAKE YOUR OWN: neither START nor CHANGE can be pressed in an empty list.
        p.press(ui::Key::tab);
        p.press(ui::Key::enter);
        REQUIRE(p.stack.top()->name() == "campaign-editor");
        CHECK(p.editor().work().advice().kind == editor::Advice::Kind::fine);
        CHECK(p.session.new_game_rule_options == rules);  // looking at galaxies changes nothing
        CHECK_FALSE(p.session.campaign);
        const editor::GalaxyFacts seen = p.editor().work().galaxy();
        CHECK(seen.stars.size() >= 20);
        CHECK(editor::home_of(seen, 0) >= 0);
        CHECK(editor::home_of(seen, 1) >= 0);
        CHECK(editor::fair_galaxy(seen));

        // To the page of the words, write one, and play it.
        for (int n = 0; n < 4; ++n) {
            p.press(ui::Key::page_down);
        }
        REQUIRE(p.editor().page() == ui::EditorPage::words);
        p.press(ui::Key::character, 'a', true);
        p.press(ui::Key::character, 'x');
        CHECK(p.editor().work().plan().begin == "x");
        p.play();
        CHECK(app::campaign_forbids_saving(p.session));
        const auto state = save::to_turn_state(*p.session.save, "test");
        REQUIRE(state.has_value());
        CHECK(campaign::map_fingerprint(*state) == seen.fingerprint);  // the galaxy the author saw
        CHECK(p.read_boxes().size() >= 2);
        REQUIRE(p.stack.top()->name() == "galaxy-map");

        // The bar: only its own keys and places are taken.
        app::EditorTestBar bar(p.session, p.stack);
        CHECK(bar.visible());
        CHECK_FALSE(bar.key(press_of(ui::Key::character, 'g')));
        CHECK_FALSE(bar.key(press_of(ui::Key::character, 'q', true)));
        CHECK(bar.key(press_of(ui::Key::character, 'g', true)));  // the only goal: the map is won
        CHECK(app::campaign_map_ended(p.session));
        CHECK(p.read_boxes().size() == 2);  // the result and the author's words
        // The end of the campaign leads back to the desk, not to the main menu.
        REQUIRE(p.stack.top()->name() == "campaign-editor");
        CHECK(p.menus == 0);
        CHECK(p.editor().page() == ui::EditorPage::words);
        CHECK(p.editor().work().plan().begin == "x");
        CHECK_FALSE(p.session.campaign);
        CHECK_FALSE(app::editor_test_runs(p.session));
        CHECK_FALSE(bar.visible());

        // Again, and back in the middle of it with the mouse.
        p.play();
        (void)p.read_boxes();
        REQUIRE(bar.visible());
        const render::Rect back = app::EditorTestBar::button(0, p.stack.picture_size());
        ui::InputEvent click{.type = ui::InputEvent::Type::mouse_down, .pos = {back.x + 5, back.y + 5}};
        CHECK(bar.mouse(click));
        click.type = ui::InputEvent::Type::mouse_up;
        CHECK(bar.mouse(click));
        REQUIRE(p.stack.top()->name() == "campaign-editor");

        // Left: the list has it as an own one, and CHANGE opens it again.
        for (int n = 0; n < 5; ++n) {
            p.press(ui::Key::escape);
        }
        REQUIRE(p.stack.top()->name() == "campaign-list");
        const std::vector<fs::path> made = app::campaigns_in(editor::work_folder(root));
        REQUIRE(made.size() == 1);
        p.press(ui::Key::tab);
        p.press(ui::Key::tab);  // START, CHANGE
        p.press(ui::Key::enter);
        REQUIRE(p.stack.top()->name() == "campaign-editor");
        CHECK(p.editor().work().folder() == made.front());
        CHECK(p.editor().work().galaxy().fingerprint == seen.fingerprint);
        CHECK(p.editor().work().plan().begin == "x");
        fs::remove_all(root / "work");
    }
}

TEST_CASE("campaign editor: ten turns further, and no save (needs MOO2_LBX_DIR)", "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor-turns");
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    p.session.save_dir = root / "saves";
    p.session.auto_save_dir = root / "saves";
    auto screen = app::open_campaign_editor(p.options, p.session);
    REQUIRE(screen.has_value());
    p.stack.push(std::move(*screen));
    p.play();
    (void)p.read_boxes();
    REQUIRE(p.stack.top()->name() == "galaxy-map");
    app::EditorTestBar bar(p.session, p.stack);
    CHECK_FALSE(p.session.comforts.run_turns);  // the player's switch does not matter for a test
    REQUIRE(bar.key(press_of(ui::Key::character, 't', true)));
    CHECK(p.session.run.active);
    CHECK_FALSE(bar.visible());
    ui::Surface surface;
    for (int n = 0; n < 4000 && p.session.run.active; ++n) {
        p.stack.tick();
        p.stack.draw(surface);  // the box of the run waits until it was seen
    }
    CHECK_FALSE(p.session.run.active);
    CHECK(p.session.save->header.stardate_x10 > 35000);  // at least until the first question, the research
    CHECK_FALSE(fs::exists(root / "saves"));
}

TEST_CASE("campaign editor: Classic has no way in (needs MOO2_LBX_DIR)", "[app][editor][classic][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor-classic");
    Program p(dir, root, save::SidecarMode::classic, Language::english);
    CHECK_FALSE(app::open_campaign_editor(p.options, p.session).has_value());
    CHECK_FALSE(app::open_campaign_list(p.options, p.session).has_value());
    CHECK_FALSE(fs::exists(root));
}

TEST_CASE("campaign editor: Classic is refused before anything is opened", "[app][editor][classic]") {
    app::Options options;
    options.campaign_dir = "nowhere";
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::classic;
    const auto screen = app::open_campaign_editor(options, session);
    REQUIRE_FALSE(screen.has_value());
    CHECK(screen.error().find("Classic") != std::string::npos);
    // And no bar without a test.
    ui::ScreenStack stack;
    app::EditorTestBar bar(session, stack);
    CHECK_FALSE(bar.visible());
    CHECK_FALSE(app::reach_goal_of_test(session));
}
