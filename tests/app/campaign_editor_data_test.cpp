// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The campaign editor in the program with the player's own data (#1638): from the list to a page, a test game with its
// bar and the way back, the galaxy the author saw, and Classic, which has no way in. Needs MOO2_LBX_DIR; writes only
// into a folder of its own.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "editor_program.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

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
        // The page after the map, the author's words, and the card, as a player sees them.
        const std::vector<std::string> end = p.read_boxes();
        REQUIRE(end.size() == 3);
        CHECK(end.front() == "campaign-result");
        CHECK(end.back() == "campaign-card");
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

TEST_CASE("campaign editor: the mods of a new game that was left do not describe its peoples (needs MOO2_LBX_DIR)",
          "[app][editor][mods][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor-mods");
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    p.session.new_game_mods.changes = RuleChangeLines{{"council.interval 0 0 20"}};
    REQUIRE(app::open_campaign_list(p.options, p.session).has_value());
    CHECK(p.session.new_game_mods.changes.empty());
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

TEST_CASE("campaign editor: the words on the bar of a test fit their buttons (#2462, needs MOO2_LBX_DIR)",
          "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto metal = ui::load_metal_art(assets);
    REQUIRE(metal);
    const ui::ButtonArt& art = (*metal)->button;
    for (const render::Size picture : {render::Size{640, 480}, {1280, 720}}) {
        for (std::size_t i = 0; i < app::EditorTestBar::kButtons; ++i) {
            const render::Rect r = app::EditorTestBar::button(i, picture);
            for (const Language language : {Language::english, Language::german}) {
                const std::string words = ui::upper_utf8(app::EditorTestBar::label(i, language));
                CAPTURE(words);
                const std::int32_t room = r.w - 2 * art.margin;
                CHECK(ui::fitted_word(words, art.letters, room).size.w <= room);
            }
        }
        // The last one ends on the map, left of the panel.
        const render::Rect last = app::EditorTestBar::button(app::EditorTestBar::kButtons - 1, picture);
        CHECK(last.x + last.w <= picture.w - 112);
    }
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

TEST_CASE("campaign editor: a script that came with the files is asked for once (#159, needs MOO2_LBX_DIR)",
          "[app][editor][script][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-editor-script");
    fs::create_directories(root);
    {
        Program p(dir, root, save::SidecarMode::modern, Language::english);
        p.open_list();
        p.press(ui::Key::tab);
        p.press(ui::Key::enter);
        REQUIRE(p.stack.top()->name() == "campaign-editor");
        for (int n = 0; n < 4; ++n) {
            p.press(ui::Key::page_down);
        }
        p.press(ui::Key::character, 'x');
        for (int n = 0; n < 5; ++n) {  // leaving writes its files
            p.press(ui::Key::escape);
        }
        REQUIRE(p.stack.top()->name() == "campaign-list");
    }
    const std::vector<fs::path> made = app::campaigns_in(editor::work_folder(root));
    REQUIRE(made.size() == 1);
    std::string json;
    {
        std::ifstream in(made.front() / "campaign.json", std::ios::binary);
        json.assign(std::istreambuf_iterator<char>(in), {});
    }
    REQUIRE(json.find("\"nodes\":") != std::string::npos);
    json.insert(json.find("\"nodes\":"), "\"script\": \"script/main.lua\", ");
    fs::create_directories(made.front() / "script");
    std::ofstream(made.front() / "campaign.json", std::ios::binary | std::ios::trunc) << json;
    std::ofstream(made.front() / "script" / "main.lua", std::ios::binary) << "on('turn_end', function() end)";

    Program p(dir, root, save::SidecarMode::modern, Language::english);
    p.open_list();
    p.press(ui::Key::tab);
    p.press(ui::Key::tab);  // START, CHANGE
    p.press(ui::Key::enter);
    REQUIRE(p.stack.top()->name() == "campaign-editor");
    p.stack.tick();
    REQUIRE(p.stack.top()->name() == "choice-box");  // the files are another version than the editor has saved
    p.stack.handle({.type = ui::InputEvent::Type::key_down, .key = ui::Key::escape});
    p.session.editor_desk.lock()->take_version = true;
    p.stack.tick();
    REQUIRE(p.stack.top()->name() == "campaign-editor");
    const auto to_play = [&p] {
        for (int n = 0; n < 100 && p.editor().focus() != ui::editor_spot::kPlay; ++n) {
            p.press(ui::Key::tab);
        }
        p.press(ui::Key::enter);
    };
    to_play();
    REQUIRE(p.stack.top()->name() == "confirm-box");
    p.press(ui::Key::escape);  // no: back at the desk, nothing has run
    REQUIRE(p.stack.top()->name() == "campaign-editor");
    CHECK_FALSE(p.session.campaign);
    to_play();
    REQUIRE(p.stack.top()->name() == "confirm-box");
    p.press(ui::Key::enter);
    REQUIRE(p.stack.top()->name() == "galaxy-map");
    REQUIRE(p.session.campaign);
    CHECK(p.session.campaign->script.runs());
}

TEST_CASE("campaign editor: F1 in the program opens the list of its own keys (#2446, needs MOO2_LBX_DIR)",
          "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, test::unique_root("campaign-editor-keys"), save::SidecarMode::modern, Language::german);
    p.open_list();
    p.press(ui::Key::tab);
    p.press(ui::Key::enter);
    REQUIRE(p.stack.top()->name() == "campaign-editor");
    const ComfortSettings settings;
    app::Comforts comforts(p.options, p.session, p.stack, settings);
    ui::InputEvent f1;
    f1.key = ui::Key::function;
    f1.number = 1;
    REQUIRE(comforts.key(f1));
    const auto* list = dynamic_cast<const ui::KeyHelpScreen*>(p.stack.top());
    REQUIRE(list != nullptr);
    const auto own = ui::editor_key_help(ui::EditorKeys::guide);
    REQUIRE(list->lines().size() == own.size());
    CHECK(list->lines()[2].german == own[2].german);
}

TEST_CASE("campaign editor: two versions of a campaign are asked for in a box (#2840, needs MOO2_LBX_DIR)",
          "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Language language : {Language::english, Language::german}) {
        for (const bool take : {false, true}) {
            const fs::path root = test::unique_root("campaign-editor-versions");
            fs::remove_all(root);
            Program p(dir, root, save::SidecarMode::modern, language);
            p.open_list();
            p.press(ui::Key::tab);
            p.press(ui::Key::enter);
            REQUIRE(p.stack.top()->name() == "campaign-editor");
            p.press(ui::Key::character, 'a', true);
            p.press(ui::Key::character, 'x');
            const std::shared_ptr<ui::EditorDesk> desk = p.session.editor_desk.lock();
            REQUIRE(desk);
            editor::Work* const work = desk->work.get();
            REQUIRE(work->save_now());
            const std::string file = language == Language::german ? "text/de.json" : "text/en.json";
            std::string text = work->document().file_text(file);
            const std::size_t at = text.find("\"x\"");
            REQUIRE(at != std::string::npos);
            text.replace(at, 3, "\"theirs\"");
            std::ofstream(work->folder() / file, std::ios::binary | std::ios::trunc) << text;
            work->look_outside();
            // The box comes by itself, says how far they differ, and where the other one lies afterwards.
            for (int n = 0; n < 60; ++n) {
                p.stack.tick();
            }
            const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top());
            REQUIRE(box != nullptr);
            CHECK(box->options().size() == 2);
            CHECK(box->options()[1].open);
            CHECK(box->words().text.find("copies/") != std::string::npos);
            CHECK(box->words().text.find(language == Language::german ? "1 Text" : "1 text") != std::string::npos);
            // Closed, it is asked again by the button; nothing was decided.
            p.press(ui::Key::escape);
            REQUIRE(p.stack.top()->name() == "campaign-editor");
            for (int n = 0; n < 60; ++n) {
                p.stack.tick();
            }
            REQUIRE(p.stack.top()->name() == "campaign-editor");
            CHECK(work->lamp() == editor::Work::Lamp::outside);
            for (int n = 0; n < 100 && p.editor().focus() != ui::editor_spot::kChooseVersion; ++n) {
                p.press(ui::Key::tab);
            }
            p.press(ui::Key::enter);
            REQUIRE(p.stack.top()->name() == "choice-box");
            for (int n = 0; n < 60; ++n) {
                p.stack.tick();
            }
            for (int guard = 0; guard < 6 && p.stack.top()->name() == "choice-box"; ++guard) {
                p.press(ui::Key::character, take ? '2' : '1');  // the number of the answer, also on a further page
                if (p.stack.top()->name() == "choice-box") {
                    p.stack.handle({.type = ui::InputEvent::Type::mouse_wheel, .wheel = -1});  // the next page
                }
            }
            REQUIRE(p.stack.top()->name() == "campaign-editor");
            p.stack.tick();
            CHECK(work->plan().title == (take ? "theirs" : "x"));
            CHECK(work->lamp() == editor::Work::Lamp::saved);
            CHECK_FALSE(editor::Copies{editor::copies_folder(root) / work->folder().filename()}.files().empty());
        }
    }
}
