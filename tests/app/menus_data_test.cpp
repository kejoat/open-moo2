// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's menus in the running program (#538, #539), with the player's data (MOO2_LBX_DIR): from the main menu to
// the campaigns, the options screen and a page and back; what F10 opens; and nothing of it in Classic.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../held_file.hpp"
#include "../long_folder.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/app/save_page.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/app/settings_notice.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/delete_box.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/options_screen.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/save_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "running_game.hpp"
#include "tutorial_play.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

ui::InputEvent press(ui::Key k, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

// A session on the player's data with the menus' host, in one of the two modes.
struct Program {
    app::Options options{};
    app::Session session{};
    app::GameMenuHost game{};
    app::SettingsHost settings{};
    ui::ScreenStack stack{};

    Program(const std::string& dir, bool classic) {
        options.headless = true;
        options.data_dir = dir;
        const fs::path root = test::unique_root("menus");
        fs::create_directories(root);
        fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/one-map", root / "one-map",
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        options.campaign_dir = content::to_utf8(root);
        session.program_mode = session.game_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        session.language_chosen = true;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        app::install_settings_pages(session, settings, game, classic);
        app::install_campaigns(options, session);
        session.game_menu = [this] {
            auto menu = app::open_game_menu(options, session, game);
            REQUIRE(menu.has_value());
            return ui::Transition::push(std::move(*menu));
        };
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    void key(char c) { stack.handle(press(ui::Key::character, c)); }
    void escape() { stack.handle(press(ui::Key::escape)); }
    std::string top() { return std::string{stack.top()->name()}; }
};

// ENTER, a while after the question came. After the mouse the first one only lights the mark, the second presses it.
void enter_alone(ui::ScreenStack& stack) {
    const std::string question{stack.top()->name()};
    for (int press_number = 0; press_number < 2 && stack.top()->name() == question; ++press_number) {
        for (int n = 0; n < 60; ++n) {
            stack.tick();
        }
        stack.handle(press(ui::Key::enter));
        for (int n = 0; n < 60 && !stack.finished(); ++n) {
            stack.tick();
        }
    }
}

// The line of the page LOAD with this tag ("Slot 3").
std::size_t load_line(const ui::Screen* top, const std::string& tag) {
    const auto* page = dynamic_cast<const ui::LoadScreen*>(top);
    REQUIRE(page != nullptr);
    const auto line = std::ranges::find(page->saves().lines, tag, &ui::LoadLine::tag);
    REQUIRE(line != page->saves().lines.end());
    return static_cast<std::size_t>(line - page->saves().lines.begin());
}
std::string load_name(const ui::Screen* top, const std::string& tag) {
    const std::size_t line = load_line(top, tag);
    return dynamic_cast<const ui::LoadScreen*>(top)->saves().lines[line].row.name;
}
// A click in the middle of a part.
void click_in(ui::ScreenStack& stack, const render::Rect& part) {
    ui::InputEvent click;
    click.button = ui::MouseButton::left;
    click.pos = {part.x + part.w / 2, part.y + part.h / 2};
    click.type = ui::InputEvent::Type::mouse_down;
    stack.handle(click);
    click.type = ui::InputEvent::Type::mouse_up;
    stack.handle(click);
}
void click_load_line(ui::ScreenStack& stack, const std::string& tag) {
    click_in(stack, ui::load_row_rect(ui::LoadPage::saves, load_line(stack.top(), tag)));
}

// The picture as `<OPENMOO2_SCREEN_DUMP>/<name>.png`, when that folder is named.
void dump(const ui::Surface& surface, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    if (folder.empty()) {
        return;
    }
    const formats::Palette pal = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {pal.colors[i].r, pal.colors[i].g, pal.colors[i].b});
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                             static_cast<std::uint32_t>(surface.pixels().height()), rgb);
    std::ofstream(content::from_utf8(folder) / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

}  // namespace

TEST_CASE("menus: from the main menu to a page and back (needs MOO2_LBX_DIR)", "[app][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, false);
    p.key('a');
    CHECK(p.top() == "campaign-list");
    p.escape();
    REQUIRE(p.top() == "main-menu");
    p.key('o');
    REQUIRE(p.top() == "options");
    for (const char c : {'g', 'u', 'p', 'c', 'i', 'a'}) {
        INFO(c);
        p.key(c);
        REQUIRE(p.top() == "settings");
        ui::Surface surface;
        p.stack.draw(surface);
        p.escape();
        REQUIRE(p.top() == "options");
    }
    p.escape();
    REQUIRE(p.top() == "main-menu");
    // F10 opens the same screen, and does nothing of its own on it.
    CHECK_FALSE(app::is_menu_of_settings(*p.stack.top()));
    p.stack.request(app::open_menu_of_settings(p.session, *p.stack.top()));
    REQUIRE(p.top() == "options");
    CHECK(app::is_menu_of_settings(*p.stack.top()));
    // Another language of the windows: the words follow with the next picture.
    p.session.language = Language::german;
    ui::set_access_look({}, Language::german);
    ui::Surface german;
    p.stack.draw(german);
    p.session.language = Language::english;
    ui::set_access_look({}, Language::english);
    ui::Surface english;
    p.stack.draw(english);
    CHECK_FALSE(std::ranges::equal(german.pixels().pixels(), english.pixels().pixels()));
    p.escape();
    // The help box of a button without a text in the player's data.
    CHECK(app::explain_menu_word(p.session, ui::MenuWord::mods).kind == ui::Transition::Kind::push);
    CHECK(app::explain_menu_word(p.session, ui::MenuWord::quit_game).kind == ui::Transition::Kind::stay);
}

// The box as the player sees it, without a window: over the main menu, once, closed by a key; Classic has none.
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE("menus: the notice about the settings file over the main menu (#1092, needs MOO2_LBX_DIR)",
          "[app][menus][data][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-settings-notice");
    fs::create_directories(dir);
    const app::Options player;  // only asked who is told; the program of this test shows no window
    const std::vector<ConfigMistake> one{{.line = 12, .text = "music_volume = loud", .known_setting = true}};
    const std::vector<ConfigMistake> many{{.line = 3}, {.line = 5},  {.line = 7},
                                          {.line = 9}, {.line = 11}, {.line = 13}};
    for (const bool classic : {true, false}) {
        Program p(data, classic);
        ui::Surface menu;
        p.stack.draw(menu);
        for (const Language language : {Language::english, Language::german}) {
            for (const auto& mistakes : {one, many}) {
                INFO("Classic: " << classic << ", German: " << (language == Language::german)
                                 << ", lines: " << mistakes.size());
                p.session.language = language;
                auto notice = app::settings_notice_at_start(player, classic, mistakes, dir / "openmoo2.ini", dir);
                app::show_settings_notice(p.session, p.stack, notice);
                ui::Surface now;
                p.stack.draw(now);
                if (classic) {
                    CHECK(p.top() == "main-menu");
                    CHECK(std::ranges::equal(menu.pixels().pixels(), now.pixels().pixels()));
                    CHECK(fs::is_empty(dir));
                    continue;
                }
                REQUIRE(p.stack.size() == 2);
                CHECK_FALSE(std::ranges::equal(menu.pixels().pixels(), now.pixels().pixels()));
                dump(now, std::string{"settings-notice-"} + (language == Language::german ? "de-" : "en-") +
                              std::to_string(mistakes.size()));
                app::show_settings_notice(p.session, p.stack, notice);  // the next picture: no second box
                CHECK(p.stack.size() == 2);
                p.escape();
                CHECK(p.top() == "main-menu");
                // The next start.
                CHECK_FALSE(app::settings_notice_at_start(player, classic, mistakes, dir / "openmoo2.ini", dir).waits);
            }
        }
    }
}

// The load list of the main menu while another program holds a save: the first click tells it, a click after the other
// program has let go loads the game.
TEST_CASE("menus: a held save can be loaded from the same list later (#1111, needs MOO2_LBX_DIR)",
          "[app][menus][data][saves]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-held-save");
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto game = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(game.has_value());
    game->header.header_u32_0 = save::kFormatVersion;
    game->header.colony_slot_high_water = 10;
    game->header.raw[0x102] = 2;  // difficulty
    REQUIRE(save::write_original_save_file(dir / "SAVE1.GAM", *game).has_value());
    Program p(data, false);
    p.session.save_dir = dir;
    test::HeldFile lock(dir / "SAVE1.GAM");
    if (!lock.holds()) {
        SKIP("this user may read everything");
    }
    auto list = app::open_load_list(p.options, p.session, false);
    REQUIRE(list.has_value());
    p.stack.push(std::move(*list));
    const std::string page = p.top();
    ui::InputEvent click;
    const render::Rect first = ui::load_row_rect(ui::LoadPage::saves, 0);
    click.pos = {first.x + first.w / 2, first.y + first.h / 2};
    const auto first_row = [&] {
        click.type = ui::InputEvent::Type::mouse_down;
        p.stack.handle(click);
        click.type = ui::InputEvent::Type::mouse_up;
        p.stack.handle(click);
    };
    first_row();
    REQUIRE(p.stack.size() == 3);  // the main menu, the list, the box
    ui::Surface box;
    p.stack.draw(box);
    dump(box, "held-save");
    p.escape();
    REQUIRE(p.top() == page);
    lock.release();
    first_row();
    CHECK(p.session.in_game);
    CHECK_FALSE(p.stack.has(page));
}

// NEW GAME in the menu of a running game: the Remake saves the game that is left, as QUIT does; the original does not.
TEST_CASE("menus: NEW GAME saves the game that is left in the Remake alone (#1522, needs MOO2_LBX_DIR)",
          "[app][menus][data][saves][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool classic : {false, true}) {
        INFO((classic ? "Classic" : "Remake"));
        const fs::path dir = test::unique_root("menus-new-game-saves");
        fs::remove_all(dir);
        fs::create_directories(dir);
        const fs::path ten = dir / (classic ? "SAVE10.GAM" : "SAVE10.omsave");
        const fs::path second = dir / "CLOSED.omsave";
        REQUIRE(save::write_original_save_file(dir / "SAVE1.GAM", test::saves::synthetic_game(7, 35001)).has_value());
        Program p(data, classic);
        p.session.save_dir = dir;
        // The game is loaded, the player answers the question for the rules, and the GAME menu is opened over it.
        const auto play = [&](bool ordered) {
            auto loaded = app::load_game(p.options, p.session, dir / "SAVE1.GAM");
            INFO((loaded ? std::string{} : loaded.error()));
            REQUIRE(loaded.has_value());
            loaded->rules_window.reset();
            REQUIRE(p.session.in_game);
            p.session.options.animations = false;
            if (ordered) {
                p.session.journal.emplace_back("35001 something");
            }
            auto menu = app::open_game_menu(p.options, p.session, p.game);
            REQUIRE(menu.has_value());
            p.stack.push(std::move(*menu));
        };
        const auto wait = [&p] {
            for (int n = 0; n < 60; ++n) {
                p.stack.tick();
            }
        };
        const auto new_game = [&] {
            wait();
            p.key('n');
            REQUIRE(p.top() == "confirm-box");
            p.key('y');
            wait();
        };
        if (!classic) {  // only looked at: nothing to save
            play(false);
            new_game();
            CHECK(p.top() == "new-game-options");
            CHECK_FALSE(fs::exists(ten));
        }
        play(true);
        new_game();
        CHECK(p.top() == "new-game-options");
        CHECK_FALSE(p.session.in_game);
        CHECK(fs::exists(ten) == !classic);
        CHECK_FALSE(fs::exists(second));
        if (classic) {  // also with a save of the Remake: the program's mode decides
            const fs::path remake = dir / "SAVE2.omsave";
            p.session.game_mode = save::SidecarMode::modern;
            REQUIRE(app::write_game_save(p.session, *p.session.save, remake).empty());
            auto loaded = app::load_game(p.options, p.session, remake);
            REQUIRE(loaded.has_value());
            loaded->rules_window.reset();
            REQUIRE(p.session.game_mode == save::SidecarMode::modern);
            p.session.journal.emplace_back("35001 something");
            auto menu = app::open_game_menu(p.options, p.session, p.game);
            REQUIRE(menu.has_value());
            p.stack.push(std::move(*menu));
            new_game();
            CHECK(p.top() == "new-game-options");
            for (const char* name : {"SAVE10.GAM", "SAVE10.omsave", "CLOSED.GAM", "CLOSED.omsave"}) {
                CHECK_FALSE(fs::exists(dir / name));
            }
            continue;
        }
        CHECK(app::main_menu_saves(p.session).can_continue);
        // The question promises what happens; the original's asks whether to give the game up.
        play(true);
        wait();
        p.key('n');
        const auto* asked = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
        REQUIRE(asked != nullptr);
        CHECK(asked->text() == "Save this game and start a new one?");
        p.key('n');
        // Neither place can be written: the player is asked, and NO leaves him in his game.
        fs::remove_all(ten);
        fs::create_directories(ten / "in the way");
        fs::create_directories(second / "in the way");
        play(true);
        for (const Language language : {Language::english, Language::german}) {
            p.session.language = language;
            new_game();
            const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
            REQUIRE(box != nullptr);
            INFO(box->text());
            CHECK(box->text().ends_with(language == Language::german ? "Trotzdem ein neues Spiel beginnen?"
                                                                     : "Start a new game anyway?"));
            CHECK(p.session.in_game);
            ui::Surface picture;
            p.stack.draw(picture);
            dump(picture, language == Language::german ? "new-game-not-saved-de" : "new-game-not-saved-en");
            enter_alone(p.stack);  // no YES (#2341)
            CHECK(p.session.in_game);
            CHECK(p.top() == "game-menu");
        }
        // Closing the window and leaving by the menu lose the game, too: ENTER alone stays (#2341).
        p.session.language = Language::english;
        const bool headless = p.options.headless;
        p.options.headless = false;  // a run by a machine is not asked
        for (const bool by_window : {true, false}) {
            INFO("closing the window: " << by_window);
            wait();
            if (by_window) {
                auto question = app::close_program(p.options, p.session, true);
                REQUIRE(question != nullptr);
                p.stack.request(ui::Transition::push(std::move(question)));
            } else {
                p.stack.request(app::leave_program(p.options, p.session));
            }
            wait();
            const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
            REQUIRE(box != nullptr);
            CHECK(box->text().ends_with("Leave anyway?"));
            enter_alone(p.stack);
            CHECK_FALSE(p.stack.finished());
            CHECK(p.top() == "game-menu");
        }
        // Another copy of the game begins the program anew: the same.
        platform::Window window({.title = "test", .hidden = true});
        wait();
        p.stack.request(app::ask_reimport(p.session, p.options, window, [] {}));
        wait();
        REQUIRE(p.top() == "confirm-box");
        p.key('y');
        wait();
        const auto* again = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
        REQUIRE(again != nullptr);
        CHECK(again->text().ends_with("Go on anyway?"));
        enter_alone(p.stack);
        CHECK(p.top() == "game-menu");
        p.options.headless = headless;
        new_game();
        p.key('y');
        wait();
        CHECK(p.top() == "new-game-options");
    }
}

// A campaign that may be saved is left through GAME > NEW GAME like any other game: its guide, which follows the
// campaign of the session, must not speak on the screens of the next game (#2274).
TEST_CASE("menus: NEW GAME leaves no campaign behind, also one that may be saved (#2274, needs MOO2_LBX_DIR)",
          "[app][menus][campaign][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-left-campaign");
    fs::create_directories(dir);
    REQUIRE(save::write_original_save_file(dir / "SAVE1.GAM", test::saves::synthetic_game(7, 35001)).has_value());
    Program p(data, false);
    p.session.save_dir = dir;
    // The tutorial with leave to save: its start windows give the package before anything is played.
    p.options.campaign =
        content::to_utf8(test::tutorial::changed_copy(dir, {{R"("saving": "never")", R"("saving": "any_time")"}}));
    REQUIRE(app::start_campaign_folder(p.options, p.session).has_value());
    REQUIRE(p.session.campaign_start);
    auto left = std::make_shared<app::CampaignGame>();
    left->package = p.session.campaign_start->package;
    auto loaded = app::load_game(p.options, p.session, dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    loaded->rules_window.reset();
    p.session.campaign = left;  // the game that runs is a map of that campaign
    p.session.options.animations = false;
    auto menu = app::open_game_menu(p.options, p.session, p.game);
    REQUIRE(menu.has_value());
    p.stack.push(std::move(*menu));
    const auto wait = [&p] {
        for (int n = 0; n < 60; ++n) {
            p.stack.tick();
        }
    };
    wait();
    p.key('n');
    REQUIRE(p.top() == "confirm-box");
    p.key('y');
    wait();
    REQUIRE(p.top() == "new-game-options");
    CHECK_FALSE(p.session.campaign);
}

// The question before the turn in the letters of the game (#1525); its pictures with OPENMOO2_SCREEN_DUMP.
TEST_CASE("menus: the question before the turn is drawn with its umlauts (#1525, needs MOO2_LBX_DIR)",
          "[app][menus][data][native]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-turn-question");
    fs::remove_all(dir);
    fs::create_directories(dir);
    REQUIRE(save::write_original_save_file(dir / "SAVE1.GAM", test::saves::synthetic_game(7, 35001)).has_value());
    Program p(data, false);
    p.session.save_dir = dir;
    auto loaded = app::load_game(p.options, p.session, dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    // A new game: nothing is researched and the home colony builds nothing.
    auto fresh = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(fresh.has_value());
    p.session.save = std::make_shared<const save::SaveFile>(std::move(*fresh));
    p.session.viewer = 0;
    const auto art = ui::load_confirm_box_art(*p.session.assets);
    const auto fonts = p.session.assets->fonts();
    REQUIRE(art.has_value());
    REQUIRE(fonts.has_value());
    for (const Language language : {Language::english, Language::german}) {
        p.session.language = language;
        const std::string text = app::forgotten_orders(p.session);
        INFO(text);
        REQUIRE(text.find(language == Language::german ? "Mikroskop" : "microscope") != std::string::npos);
        CHECK(text.find('\xC3') == std::string::npos);
        p.stack.push(std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, text, nullptr));
        ui::Surface picture;
        p.stack.draw(picture);
        dump(picture, language == Language::german ? "turn-question-de" : "turn-question-en");
        p.key('n');
    }
}

// LOAD in the same menu: the Remake saves the game that is left first, and never over the save that is to be loaded.
TEST_CASE("menus: LOAD saves the game that is left in the Remake alone (#1605, needs MOO2_LBX_DIR)",
          "[app][menus][data][saves][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    struct Way {
        bool classic, several;
    };
    for (const Way way : {Way{false, false}, Way{false, true}, Way{true, false}, Way{true, true}}) {
        INFO((way.classic ? "Classic" : "Remake") << ", several people at one computer: " << way.several);
        const fs::path dir = test::unique_root("menus-load-saves");
        fs::remove_all(dir);
        fs::create_directories(dir);
        const std::string suffix = way.classic ? ".GAM" : ".omsave";
        const auto slot = [&](int n) { return dir / ("SAVE" + std::to_string(n) + suffix); };
        const fs::path second = dir / ("CLOSED" + suffix);
        const auto bytes = [](const fs::path& file) { return test::saves::bytes_of(file); };
        auto game = test::saves::synthetic_game(7, 35001);
        save::set_game_mode(game, way.several ? save::GameMode::hotseat : save::GameMode::single);
        for (std::size_t i = 0; i < 2; ++i) {
            game.players[i].raw[save::kSeatEliminatedOffset] = 0;
            game.players[i].raw[save::kSeatControlOffset] = i == 0 || way.several ? save::kHumanControl : 0;
        }
        const fs::path start = dir / "start" / "START.GAM";
        fs::create_directories(start.parent_path());
        REQUIRE(save::write_original_save_file(start, game).has_value());
        Program p(data, way.classic);
        p.session.save_dir = dir;
        const auto load = [&](const fs::path& file) {
            auto loaded = app::load_game(p.options, p.session, file);
            INFO((loaded ? std::string{} : loaded.error()));
            REQUIRE(loaded.has_value());
            loaded->rules_window.reset();
            p.session.options.animations = false;
        };
        // Slots 1, 2 and 10 hold three states of the game.
        load(start);
        for (const int n : {1, 2, 10}) {
            p.session.journal.emplace_back("35001 order " + std::to_string(n));
            REQUIRE(app::save_to_slot(p.session, n, "state " + std::to_string(n)).empty());
        }
        const std::string two = bytes(slot(2));
        const std::string ten = bytes(slot(10));
        const auto wait = [&p] {
            for (int n = 0; n < 60; ++n) {
                p.stack.tick();
            }
        };
        // Slot 1 is played, with an order or without one, and row `n` of the load list is clicked.
        fs::path played = slot(1);
        const auto click_slot = [&](int n, bool ordered, Language language = Language::english) {
            p.session.language = language;
            load(played);
            if (ordered) {
                p.session.journal.emplace_back("35001 the last order");
            }
            auto menu = app::open_game_menu(p.options, p.session, p.game);
            REQUIRE(menu.has_value());
            p.stack.push(std::move(*menu));
            wait();
            p.key('l');
            if (!way.classic) {
                click_load_line(p.stack, (language == Language::german ? "Platz " : "Slot ") + std::to_string(n));
                return;
            }
            ui::InputEvent click;
            click.button = ui::MouseButton::left;
            click.pos = {200, 59 + 31 * (n - 1)};
            click.type = ui::InputEvent::Type::mouse_down;
            p.stack.handle(click);
            click.type = ui::InputEvent::Type::mouse_up;
            p.stack.handle(click);
        };
        const auto last_order_in = [](const fs::path& file) {
            const auto read = save::load_save_with_sidecar(file);
            return read && read->sidecar && !read->sidecar->journal.empty() ? read->sidecar->journal.back()
                                                                            : std::string{};
        };
        const auto running = [&] { return p.session.journal.empty() ? std::string{} : p.session.journal.back(); };

        // Only looked at: nothing is written.
        click_slot(2, false);
        CHECK(running() == "35001 order 2");
        if (!way.several) {  // with several people a look can count as played, as when they leave
            CHECK(bytes(slot(10)) == ten);
        }
        // Played: the game goes to slot 10, the save that is loaded stays as it is.
        click_slot(2, true);
        CHECK(running() == "35001 order 2");
        CHECK(bytes(slot(2)) == two);
        CHECK((bytes(slot(10)) == ten) == way.classic);
        CHECK(p.session.options.last_slot == 2);
        CHECK_FALSE(fs::exists(second));
        if (way.classic) {  // nothing is written, whatever is loaded
            click_slot(10, true);
            CHECK(running() == "35001 order 10");
            CHECK(bytes(slot(10)) == ten);
            CHECK_FALSE(fs::exists(second));
            // Also when a save of the Remake is played: the program's mode decides.
            played = dir / "start" / "REMAKE.omsave";
            p.session.game_mode = save::SidecarMode::modern;
            REQUIRE(app::write_game_save(p.session, *p.session.save, played).empty());
            click_slot(2, true);
            CHECK(running() == "35001 order 2");
            CHECK(bytes(slot(10)) == ten);
            CHECK_FALSE(fs::exists(dir / "SAVE10.omsave"));
            CHECK_FALSE(fs::exists(dir / "CLOSED.omsave"));
            continue;
        }
        CHECK(last_order_in(slot(10)) == "35001 the last order");
        // Slot 10 itself is loaded: the game goes to the second place.
        fs::remove_all(slot(10));
        load(slot(2));
        p.session.journal.emplace_back("35001 order 10");
        REQUIRE(app::save_to_slot(p.session, 10, "state 10").empty());
        const std::string own_ten = bytes(slot(10));
        click_slot(10, true);
        CHECK(running() == "35001 order 10");
        CHECK(bytes(slot(10)) == own_ten);
        CHECK(last_order_in(second) == "35001 the last order");
        CHECK(app::read_save_slot(second, 1).name == "Saved before slot 10 was loaded");
        // The load of the slot used last goes back on purpose: it has asked already and saves nothing.
        load(slot(1));
        p.session.journal.emplace_back("35001 the last order");
        p.session.options.last_slot = 2;
        const std::string closed = bytes(second);
        p.stack.push(std::move(app::ask_about_last_slot(p.options, p.session, true).next));
        REQUIRE(p.top() == "confirm-box");
        p.key('y');
        CHECK(running() == "35001 order 2");
        CHECK(bytes(slot(10)) == own_ten);
        CHECK(bytes(second) == closed);
        // No place is left: the player is asked, NO leaves him in his game and YES loads.
        fs::remove_all(second);
        fs::create_directories(second / "in the way");
        for (const Language language : {Language::english, Language::german}) {
            click_slot(10, true, language);
            const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
            REQUIRE(box != nullptr);
            INFO(box->text());
            CHECK(box->text().ends_with(language == Language::german ? "Trotzdem laden?" : "Load anyway?"));
            CHECK(box->text().find("CLOSED.omsave") != std::string::npos);
            wait();  // the picture of the game loaded before still fades
            ui::Surface picture;
            p.stack.draw(picture);
            dump(picture, language == Language::german ? "load-not-saved-de" : "load-not-saved-en");
            CHECK(running() == "35001 the last order");
            enter_alone(p.stack);  // no YES (#2341)
            CHECK(p.top() == "load-list");
            CHECK(running() == "35001 the last order");
        }
        click_slot(10, true);
        p.key('y');
        CHECK(running() == "35001 order 10");
        CHECK(bytes(slot(10)) == own_ten);
    }
}

// Two finds of the review of #1605: the list after a load that failed, and a mission that must not be saved.
TEST_CASE("menus: LOAD that fails shows slot 10 anew, and a mission without saving is asked about (#1605, needs data)",
          "[app][menus][data][saves]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-load-fails");
    fs::remove_all(dir);
    fs::create_directories(dir / "start");
    const auto slot = [&](int n) { return dir / ("SAVE" + std::to_string(n) + ".omsave"); };
    const fs::path start = dir / "start" / "START.GAM";
    REQUIRE(save::write_original_save_file(start, test::saves::synthetic_game(7, 35001)).has_value());
    Program p(data, false);
    p.session.save_dir = dir;
    const auto load = [&](const fs::path& file) {
        auto loaded = app::load_game(p.options, p.session, file);
        REQUIRE(loaded.has_value());
        loaded->rules_window.reset();
        p.session.options.animations = false;
    };
    load(start);
    for (const int n : {1, 2, 10}) {
        p.session.journal.emplace_back("35001 order " + std::to_string(n));
        REQUIRE(app::save_to_slot(p.session, n, "state " + std::to_string(n)).empty());
    }
    // A planet of a star that does not exist: only the load finds it.
    auto broken = *p.session.save;
    broken.planets[0].star = 250;
    broken.planets[0].raw[2] = 250;
    REQUIRE(app::write_game_save(p.session, broken, slot(3)).empty());
    REQUIRE(app::read_save_slot(slot(3), 3).state == app::SlotState::ready);
    const auto open_list = [&] {
        auto menu = app::open_game_menu(p.options, p.session, p.game);
        REQUIRE(menu.has_value());
        p.stack.push(std::move(*menu));
        for (int n = 0; n < 60; ++n) {
            p.stack.tick();
        }
        p.key('l');
    };
    const auto click_row = [&](int n) { click_load_line(p.stack, "Slot " + std::to_string(n)); };
    const auto row_name = [&](int n) { return load_name(p.stack.top(), "Slot " + std::to_string(n)); };

    load(slot(1));
    p.session.journal.emplace_back("35001 the last order");
    open_list();
    REQUIRE(row_name(10) == "state 10");
    click_row(3);
    REQUIRE(p.top() == "notice-box");
    p.escape();
    REQUIRE(p.top() == "load-list");
    CHECK(p.session.journal.back() == "35001 the last order");  // he is still in his game
    CHECK(row_name(10) == "(Auto Save)");                       // which slot 10 holds now
    CHECK(row_name(3) == app::read_save_slot(slot(3), 3).name);

    // The save is held while the list is made and free when it is clicked.
    load(slot(1));
    auto package = std::make_shared<campaign::Package>();
    package->campaign.saving = campaign::Saving::never;
    auto mission = std::make_shared<app::CampaignGame>();
    mission->package = package;
    p.session.campaign = mission;
    p.session.journal.emplace_back("35001 the last order");
    const std::string ten = test::saves::bytes_of(slot(10));
    {
        const test::HeldFile held(slot(2));
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        open_list();
    }
    click_row(2);
    REQUIRE(p.top() == "confirm-box");
    CHECK(p.session.journal.back() == "35001 the last order");
    p.key('n');
    CHECK(p.session.campaign == mission);
    click_row(2);  // now the list has it as ready: the same question, once
    REQUIRE(p.top() == "confirm-box");
    p.key('y');
    CHECK(p.session.journal.back() == "35001 order 2");
    CHECK(p.session.campaign == nullptr);
    CHECK(test::saves::bytes_of(slot(10)) == ten);

    // NEW GAME while the main menu cannot be shown: he stays in his game, and his mission with him.
    p.session.campaign = mission;
    const auto open_data = [&p](const fs::path& folder) {
        p.session.assets.reset();
        p.session.files = std::make_unique<content::DataFiles>(folder);
        app::open_assets(p.session);
    };
    auto menu = app::open_game_menu(p.options, p.session, p.game);
    REQUIRE(menu.has_value());
    p.stack.push(std::move(*menu));
    const auto new_game = [&p] {
        for (int n = 0; n < 60; ++n) {
            p.stack.tick();
        }
        p.key('n');
        REQUIRE(p.top() == "confirm-box");
    };
    new_game();
    open_data(dir / "start");
    p.key('y');
    CHECK(p.session.in_game);
    CHECK(p.session.campaign == mission);
    open_data(content::from_utf8(data));
    if (p.top() != "game-menu") {
        p.escape();
    }
    REQUIRE(p.top() == "game-menu");
    new_game();
    p.key('y');
    CHECK_FALSE(p.session.in_game);
    CHECK(p.session.campaign == nullptr);
}

// A save of the original asks for its rules in the Remake. Who closes the program there has answered nothing: slot 10
// is not written, and the save asks again (#1216).
TEST_CASE("menus: closing the program at the question for the rules saves nothing (#1216, needs MOO2_LBX_DIR)",
          "[app][menus][data][saves]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool several : {false, true}) {
        INFO("several people at one computer: " << several);
        const fs::path dir = test::unique_root("menus-rules-asked");
        fs::remove_all(dir);
        fs::create_directories(dir);
        auto game = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
        REQUIRE(game.has_value());
        game->header.header_u32_0 = save::kFormatVersion;
        game->header.colony_slot_high_water = 10;
        game->header.raw[0x102] = 2;  // difficulty
        save::set_game_mode(*game, several ? save::GameMode::hotseat : save::GameMode::single);
        for (std::size_t p = 0; p < 2; ++p) {
            game->players[p].raw[save::kSeatEliminatedOffset] = 0;
            game->players[p].raw[save::kSeatControlOffset] = p == 0 || several ? save::kHumanControl : 0;
        }
        const fs::path file = dir / "SAVE1.GAM";
        const fs::path ten = dir / "SAVE10.omsave";
        REQUIRE(save::write_original_save_file(file, *game).has_value());
        Program p(data, false);
        p.session.save_dir = dir;
        for (const bool by_menu : {false, true}) {
            auto loaded = app::load_game(p.options, p.session, file);
            INFO((loaded ? std::string{} : loaded.error()));
            REQUIRE(loaded.has_value());
            REQUIRE(loaded->rules_window != nullptr);  // also the second time
            if (by_menu) {
                CHECK(app::leave_program(p.options, p.session).kind == ui::Transition::Kind::quit);
            } else {
                CHECK(app::close_program(p.options, p.session, true) == nullptr);
            }
            CHECK_FALSE(fs::exists(ten));
        }
        // F10 over the window leads to "Other copy of the game", too: its question promises no save and makes none.
        for (const Language language : {Language::english, Language::german}) {
            auto loaded = app::load_game(p.options, p.session, file);
            REQUIRE(loaded.has_value());
            p.session.language = language;
            const std::string words = app::reimport_question(p.session);
            INFO(words);
            CHECK(words.find("10") == std::string::npos);
            CHECK(words.find(language == Language::german ? "Lade den Spielstand danach noch einmal"
                                                          : "Load the save again afterwards") != std::string::npos);
            platform::Window window({.title = "test", .hidden = true});
            auto question = app::ask_reimport(p.session, p.options, window, [] {});
            REQUIRE(question.next != nullptr);
            ui::ScreenStack stack;
            stack.push(std::move(question.next));
            stack.handle(press(ui::Key::character, 'y'));
            REQUIRE_FALSE(stack.finished());
            CHECK(stack.top()->name() == "import");
            CHECK_FALSE(fs::exists(ten));
        }
        p.session.language = Language::english;
        // Answered, also with "back": from then on it is a game like any other.
        auto loaded = app::load_game(p.options, p.session, file);
        REQUIRE(loaded.has_value());
        loaded->rules_window.reset();
        p.session.journal.emplace_back("35001 something");
        CHECK(app::close_program(p.options, p.session, true) == nullptr);
        CHECK(fs::exists(ten));
        // The file of the save is gone while the window stands: the game is nowhere else, so it is saved.
        fs::remove(ten);
        loaded = app::load_game(p.options, p.session, file);
        REQUIRE(loaded.has_value());
        fs::remove(file);
        CHECK(app::close_program(p.options, p.session, true) == nullptr);
        CHECK(fs::exists(ten));
    }
}

// What the Remake says about files another program holds, and what Continue does then; Classic opens no box.
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE("menus: held files and Continue over the main menu (#1113, #1114, needs MOO2_LBX_DIR)",
          "[app][menus][data][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    using Kind = app::FileNotice::Kind;
    const fs::path dir = test::unique_root("menus-held");
    for (const bool classic : {true, false}) {
        Program p(data, classic);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        ui::Surface menu;
        p.stack.draw(menu);
        const auto box = [&](const std::string& name, bool answer = true) {
            ui::Surface now;
            p.stack.draw(now);
            CHECK_FALSE(std::ranges::equal(menu.pixels().pixels(), now.pixels().pixels()));
            dump(now, "held-" + name + (p.session.language == Language::german ? "-de" : "-en"));
            if (answer) {
                p.escape();
            } else {
                p.stack.request(ui::Transition::pop());
            }
            CHECK(p.top() == "main-menu");
        };
        for (const Language language : {Language::english, Language::german}) {
            INFO("Classic: " << classic << ", German: " << (language == Language::german));
            p.session.language = language;
            for (const auto& [kind, name] :
                 {std::pair{Kind::settings_unread, "openmoo2.ini"}, std::pair{Kind::settings_not_saved, "openmoo2.ini"},
                  std::pair{Kind::hall_unread, "HOF.M2"}, std::pair{Kind::hall_not_saved, "HOF.M2"},
                  std::pair{Kind::picture_refused, "16x9.jpg"}, std::pair{Kind::places_refused, "16x9.jpg"},
                  std::pair{Kind::settings_refused, "openmoo2.ini"}, std::pair{Kind::hall_damaged, "HOF-REMAKE.M2"},
                  std::pair{Kind::race_unread, "last-race.txt"}, std::pair{Kind::race_damaged, "last-race.txt"}}) {
                p.session.file_notices = {};
                p.session.file_notices.add(kind, name, formats::PictureFault::unsupported);  // the longest text
                app::show_file_notice(p.session, p.stack, !classic);
                CHECK(p.session.file_notices.empty());
                if (classic) {
                    CHECK(p.top() == "main-menu");
                    continue;
                }
                REQUIRE(p.stack.size() == 2);
                box("notice-" + std::to_string(static_cast<int>(kind)));
            }
            // Slot 10 is held; an older save of a closed window lies beside it.
            p.session.save_dir = dir / (classic ? "classic" : "remake");
            fs::remove_all(p.session.save_dir);
            fs::create_directories(p.session.save_dir);
            const fs::path ten = p.session.save_dir / ("SAVE10" + suffix);
            const fs::path closed = p.session.save_dir / "CLOSED.omsave";
            save::Sidecar settings;
            settings.mode = save::SidecarMode::modern;
            const std::string error = save::write_remake_game(closed, test::saves::synthetic_game(3, 35012), settings,
                                                              save::kOriginNewGame, {});
            INFO(error);
            REQUIRE(error.empty());
            std::ofstream(ten, std::ios::binary) << "half a save";
            fs::last_write_time(closed, fs::last_write_time(ten) - std::chrono::hours(2));
            {
                const test::HeldFile held(ten);
                CHECK(app::main_menu_saves(p.session).can_continue == !classic);
                auto next = app::continue_game(p.options, p.session);
                CHECK(next.kind == (classic ? ui::Transition::Kind::stay : ui::Transition::Kind::push));
                if (next.next) {
                    p.stack.push(std::move(next.next));
                    box("continue");
                }
            }
            // Free again, but only half of it is there.
            auto next = app::continue_game(p.options, p.session);
            CHECK(next.kind == (classic ? ui::Transition::Kind::stay : ui::Transition::Kind::push));
            if (next.next) {
                CHECK(next.next->name() == "confirm-box");
                p.stack.push(std::move(next.next));
                box("older");
            }
            // An error has ended the program since then (#1179): alone, and beside an automatic save.
            fs::copy_file(closed, p.session.save_dir / "RESCUED.omsave");
            fs::last_write_time(p.session.save_dir / "RESCUED.omsave",
                                fs::last_write_time(ten) + std::chrono::hours(1));
            for (const bool beside : {true, false}) {
                fs::remove(beside ? ten : closed);
                next = app::continue_game(p.options, p.session);
                CHECK(next.kind == (classic ? ui::Transition::Kind::stay : ui::Transition::Kind::push));
                if (next.next) {
                    CHECK(next.next->name() == "confirm-box");
                    p.stack.push(std::move(next.next));
                    box(beside ? "rescued-beside" : "rescued", !beside);  // beside an automatic save NO opens that one
                }
            }
        }
    }
}

// The page of the kept games, what Continue asks and what a click on another game's slot asks; Classic has none of it.
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE("menus: the kept games and their two questions (#1122, needs MOO2_LBX_DIR)", "[app][menus][data][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool classic : {true, false}) {
        for (const Language language : {Language::english, Language::german}) {
            INFO("Classic: " << classic << ", German: " << (language == Language::german));
            const std::string end = language == Language::german ? "-de" : "-en";
            Program p(data, classic);
            p.session.language = language;
            p.session.options.animations = false;
            const fs::path dir = test::unique_root("menus-kept");
            fs::remove_all(dir);
            fs::create_directories(dir);
            p.session.save_dir = dir;
            const std::string suffix = classic ? ".GAM" : ".omsave";
            // Another game (seed 5) and two states of this one (seed 3).
            const auto put = [&](const std::string& name, std::uint32_t seed, int date, int hours_ago) {
                save::SaveFile game = test::saves::synthetic_game(seed, static_cast<std::uint16_t>(date));
                game.header.description = "played";
                const fs::path file = dir / (name + suffix);
                if (classic) {
                    REQUIRE(save::write_original_save_file(file, game).has_value());
                } else {
                    save::Sidecar settings;
                    settings.mode = save::SidecarMode::modern;
                    const std::string error = save::write_remake_game(file, game, settings, save::kOriginNewGame, {});
                    INFO(error);
                    REQUIRE(error.empty());
                }
                fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(hours_ago));
            };
            put("KEPT1", 3, 35200, 30);
            if (!classic) {  // two branches of a campaign, played longest ago
                for (const int branch : {1, 2}) {
                    campaign::PackageFiles files = test::small_files();
                    if (branch == 2) {  // a title far too long for a row
                        files.files[1].second =
                            test::with(files.files[1].second, "\"First\"", "\"" + std::string(40, 'W') + "\"");
                    }
                    const auto package = campaign::open_package(std::move(files));
                    REQUIRE(package.has_value());
                    campaign::Run run = campaign::start_run(**package, campaign::Level::normal, 5);
                    save::Sidecar settings;
                    settings.mode = save::SidecarMode::modern;
                    settings.campaign_files = campaign::pack_files((*package)->files);
                    if (branch == 2) {
                        run.results.push_back({.station = "before", .result = "won", .turns = 9});
                    }
                    settings.campaign_run = campaign::run_lines(run);
                    const fs::path file = dir / std::format("KEPT{}.omsave", branch + 2);
                    const std::string error = save::write_remake_game(file, test::saves::synthetic_game(9, 35040),
                                                                      settings, save::kOriginNewGame, {});
                    INFO(error);
                    REQUIRE(error.empty());
                    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(100 * branch));
                }
            }
            put("KEPT2", 5, 35150, 20);
            put("SAVE10", 3, 35101, 2);
            put("SAVE3", 5, 35120, 50);

            auto list = app::open_load_list(p.options, p.session, false);
            REQUIRE(list.has_value());
            p.stack.push(std::move(*list));
            if (classic) {
                const auto* menu = dynamic_cast<const ui::GameMenuScreen*>(p.stack.top());
                REQUIRE(menu != nullptr);
                REQUIRE(menu->state().lists.size() == 1);
            } else {
                const auto* page = dynamic_cast<const ui::LoadScreen*>(p.stack.top());
                REQUIRE(page != nullptr);
                click_in(p.stack, ui::load_button_rect(page->page(), ui::LoadButton::folder));  // FOLDER
                REQUIRE(page->page() == ui::LoadPage::places);
                click_in(p.stack, ui::load_row_rect(ui::LoadPage::places, 1));
                // Two games, and a campaign with two branches (#1802).
                REQUIRE(page->page() == ui::LoadPage::games);
                REQUIRE(page->games().games.size() == 3);
                const auto open_game = [&](std::size_t game) {
                    click_in(p.stack, ui::load_row_rect(ui::LoadPage::games, game));
                    click_in(p.stack, ui::load_button_rect(page->page(), ui::LoadButton::load));
                    REQUIRE(page->page() == ui::LoadPage::saves);
                    CHECK(page->saves().title == (language == Language::german ? "Sicherungen" : "Backups"));
                };
                open_game(0);
                CHECK(load_line(page, "KEPT2") == 0);  // played last
                p.escape();
                open_game(1);
                CHECK(load_line(page, "KEPT1") == 0);
                p.escape();
                open_game(2);
                const auto& lines = page->saves().lines;
                REQUIRE(lines.size() == 2);
                const std::string map = language == Language::german ? "Karte" : "map";
                CHECK(lines[0].tag == "KEPT3");
                CHECK(lines[0].row.name == map + " 1, First");
                const std::string& cut = lines[1].row.name;
                CHECK(cut.starts_with(map + " 2, WWW"));
                render::TextStyle style;
                style.font = 2;  // of the rows
                CHECK(render::text_width(**p.session.assets->fonts(), style, cut) <= ui::kSaveNameWidth);
                ui::Surface picture;
                p.stack.draw(picture);
                dump(picture, "kept-page" + end);
                p.escape();
            }
            p.escape();
            REQUIRE(p.top() == "main-menu");

            // Continue. Classic takes slot 10 as the original; the Remake asks, and NO goes on with it.
            p.stack.request(app::continue_game(p.options, p.session));
            if (!classic) {
                REQUIRE(p.top() == "confirm-box");
                CHECK_FALSE(p.session.in_game);
                ui::Surface question;
                p.stack.draw(question);
                dump(question, "kept-continue" + end);
                p.escape();
            }
            REQUIRE(p.session.in_game);
            CHECK(p.session.save->header.stardate_x10 == 35101);
            CHECK(p.session.own_files->declined.empty() == classic);

            // A slot of another game, and no room for a copy of it.
            p.stack.request(p.session.game_menu());
            REQUIRE(p.top() == "game-menu");
            p.key('s');
            ui::InputEvent click;
            click.button = ui::MouseButton::left;
            const render::Rect third = ui::load_row_rect(ui::LoadPage::saves, 2);
            click.pos = classic ? render::Point{200, 25 + 24 + 31 * 2 + 10}  // the third row
                                : render::Point{third.x + 200, third.y + 10};
            click.type = ui::InputEvent::Type::mouse_down;
            p.stack.handle(click);
            click.type = ui::InputEvent::Type::mouse_up;
            p.stack.handle(click);
            {
                const DiskFullAfter disk(1000);
                p.stack.next_key_counts();  // no player: the test does not wait
                p.stack.handle(press(ui::Key::enter));
            }
            const auto date_there = [&] { return app::read_save_slot(dir / ("SAVE3" + suffix), 3).stardate_x10; };
            if (classic) {  // it writes as the original, and the box is the one about a save that failed
                CHECK(p.top() != "confirm-box");
                CHECK(date_there() == 35120);
                continue;
            }
            REQUIRE(p.top() == "confirm-box");
            ui::Surface question;
            p.stack.draw(question);
            dump(question, "kept-slot" + end);
            p.stack.next_key_counts();              // no player: the test does not wait
            p.stack.handle(press(ui::Key::enter));  // he has just pressed it for the name
            REQUIRE(p.top() == "confirm-box");
            CHECK(date_there() == 35120);
            p.escape();
            CHECK(p.top() == "save-list");
            CHECK(date_there() == 35120);
            click.type = ui::InputEvent::Type::mouse_down;
            p.stack.handle(click);
            click.type = ui::InputEvent::Type::mouse_up;
            p.stack.handle(click);
            {
                const DiskFullAfter disk(1000);
                p.stack.next_key_counts();  // no player: the test does not wait
                p.stack.handle(press(ui::Key::enter));
            }
            REQUIRE(p.top() == "confirm-box");
            p.key('y');  // there is room again
            CHECK(date_there() == 35101);
            for (int n = 0; n < 60 && p.top() != "galaxy-map"; ++n) {
                p.stack.tick();
            }
            CHECK(p.top() == "galaxy-map");  // written, so the window and the menu close as after every save
        }
    }
}

// Whatever was written last is offered, and YES opens it; NO opens what Continue has by itself (#1179).
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE("menus: Continue hides no newer state (#1179, needs MOO2_LBX_DIR)", "[app][menus][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    struct Put {
        std::string name;
        std::uint32_t seed;
        int date;
        int minutes_ago;
        std::string order{};
    };
    struct Row {
        std::string name;
        std::vector<Put> files;
        int yes;            // the date that comes; 0 = Continue asks nothing, `no` comes
        int no;             // 0 = the box closes
        int questions = 1;  // when each one gets the same answer
    };
    const std::vector<Row> rows{
        {"rescued", {{"SAVE10", 3, 35012, 60}, {"RESCUED", 3, 35013, 30}}, 35013, 35012},
        {"every-turn", {{"SAVE10", 3, 35012, 60}, {"RESCUED", 3, 35013, 30}, {"AUTOSAVE", 3, 35015, 10}}, 35015, 35012},
        {"back", {{"SAVE10", 3, 35200, 60}, {"AUTOSAVE", 3, 35070, 10, "35060 x"}}, 35070, 35200},
        {"slot", {{"SAVE10", 3, 35200, 60}, {"SAVE3", 3, 35070, 10, "35060 x"}}, 35070, 35200},
        {"other", {{"SAVE10", 3, 35200, 60}, {"RESCUED", 5, 35013, 30}, {"AUTOSAVE", 5, 35015, 10}}, 35015, 35200},
        {"other-rescued", {{"SAVE10", 3, 35200, 60}, {"RESCUED", 5, 35013, 30}}, 35013, 35200},
        {"alone", {{"AUTOSAVE", 3, 35015, 10}}, 35015, 0},
        {"same", {{"SAVE10", 3, 35012, 60}, {"AUTOSAVE", 3, 35012, 59}}, 0, 35012},
        {"played-on", {{"SAVE10", 3, 35016, 5}, {"RESCUED", 3, 35013, 30}, {"AUTOSAVE", 3, 35015, 10}}, 0, 35016},
        {"slot-of-another", {{"SAVE10", 3, 35200, 60}, {"SAVE3", 5, 35070, 10}}, 0, 35200},
        // A clock that was a day ahead (#1853).
        {"wrong-clock", {{"SAVE10", 3, 35200, 60}, {"SAVE3", 3, 35070, -1440, "35060 x"}}, 35070, 35200},
        {"two-clocks",
         {{"SAVE10", 3, 35200, 60}, {"SAVE3", 3, 35070, -1440, "35060 x"}, {"RESCUED", 3, 35080, 30, "35060 y"}},
         35070,
         35200,
         2},
    };
    for (const Language language : {Language::english, Language::german}) {
        for (const Row& row : rows) {
            for (const bool yes : {true, false}) {
                INFO(row.name << ", YES: " << yes << ", German: " << (language == Language::german));
                Program p(data, false);
                p.session.language = language;
                const fs::path dir = test::unique_root("menus-newest");
                fs::remove_all(dir);
                fs::create_directories(dir);
                p.session.save_dir = dir;
                for (const Put& file : row.files) {
                    save::SaveFile game = test::saves::synthetic_game(file.seed, static_cast<std::uint16_t>(file.date));
                    game.players[0].leader = file.seed == 3 ? "Ann" : "Bob";
                    save::Sidecar settings;
                    settings.mode = save::SidecarMode::modern;
                    if (!file.order.empty()) {
                        settings.journal.push_back(file.order);
                    }
                    const fs::path at = dir / (file.name + ".omsave");
                    REQUIRE(save::write_remake_game(at, game, settings, save::kOriginNewGame, {}).empty());
                    fs::last_write_time(at, fs::file_time_type::clock::now() - std::chrono::minutes(file.minutes_ago));
                }
                CHECK(app::main_menu_saves(p.session).can_continue);
                p.stack.request(app::continue_game(p.options, p.session));
                CHECK((p.top() == "confirm-box") == (row.yes != 0));
                if (p.top() == "confirm-box") {
                    ui::Surface question;
                    p.stack.draw(question);
                    dump(question, "newest-" + row.name + (language == Language::german ? "-de" : "-en"));
                    int questions = 0;
                    for (; p.top() == "confirm-box" && questions < 9; ++questions) {
                        CHECK_FALSE(p.session.in_game);
                        if (yes) {
                            p.stack.next_key_counts();  // no player: the test does not wait
                            p.stack.handle(press(ui::Key::enter));
                        } else {
                            p.escape();
                        }
                    }
                    CHECK(questions == row.questions);
                }
                const int expected = row.yes != 0 && yes ? row.yes : row.no;
                CHECK(p.session.in_game == (expected != 0));
                if (p.session.in_game) {
                    CHECK(p.session.save->header.stardate_x10 == expected);
                }
            }
        }
    }
}

TEST_CASE("menus: F10 in a game (needs MOO2_LBX_DIR)", "[app][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, false);
    p.key('a');
    p.stack.next_key_counts();  // no player: the test does not wait
    p.stack.handle(press(ui::Key::enter));
    REQUIRE(p.top() == "galaxy-map");
    REQUIRE(p.session.in_game);
    p.session.options.animations = false;
    p.stack.request(app::open_menu_of_settings(p.session, *p.stack.top()));
    REQUIRE(p.top() == "game-menu");
    auto* menu = dynamic_cast<ui::GameMenuScreen*>(p.stack.top());
    REQUIRE(menu != nullptr);
    CHECK(menu->has_pages());
    CHECK_FALSE(menu->state().only_pages);
    p.key('u');
    REQUIRE(p.top() == "settings");
    p.escape();
    REQUIRE(p.top() == "game-menu");
    p.escape();
    REQUIRE(p.top() == "galaxy-map");
    // Over another screen of the game: only the pages.
    auto options = app::open_options_screen(p.session);
    REQUIRE(options);
    const ui::Transition away = app::open_menu_of_settings(p.session, **options);
    const auto* over = dynamic_cast<const ui::GameMenuScreen*>(away.next.get());
    REQUIRE(over != nullptr);
    CHECK(over->state().only_pages);
    // A question of the menu waits for its answer: no second menu over it (#909).
    CHECK(app::settings_may_open(p.stack));
    p.stack.request(app::open_menu_of_settings(p.session, *p.stack.top()));
    REQUIRE(p.top() == "game-menu");
    CHECK_FALSE(app::settings_may_open(p.stack));
    p.key('q');
    REQUIRE(p.top() != "game-menu");
    CHECK_FALSE(app::settings_may_open(p.stack));
}

TEST_CASE("menus: Classic offers no more than eight empires after a game of the Remake (needs MOO2_LBX_DIR, #906)",
          "[app][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, true);
    p.session.game_mode = save::SidecarMode::modern;  // a loaded Remake save keeps its mode
    auto window = app::open_new_game_options(p.options, p.session);
    REQUIRE(window);
    auto& options = dynamic_cast<ui::NewGameOptionsScreen&>(**window);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {168, 300};
    for (int i = 0; i < 3; ++i) {
        options.handle(click);
    }
    CHECK(options.state().settings.players == 8);
    options.handle(click);
    CHECK(options.state().settings.players == 2);
    CHECK(options.tooltip(click.pos).empty());
}

TEST_CASE("menus: the options of a new game open with the choices accepted last (needs MOO2_LBX_DIR, #952)",
          "[app][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        Program p(dir, classic);
        int written = 0;
        p.session.remember_options = [&written](const GameOptions&) { ++written; };
        const auto click = [&p](render::Point at) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::left;
            e.pos = at;
            p.stack.handle(e);
            e.type = ui::InputEvent::Type::mouse_up;
            p.stack.handle(e);
        };
        const auto shown = [&p] {
            const auto* page = dynamic_cast<const ui::NewGameOptionsScreen*>(p.stack.top());
            REQUIRE(page != nullptr);
            return page->state().settings;
        };
        constexpr render::Point kDifficulty{168, 155}, kSize{325, 155}, kPlayers{168, 300}, kTactical{410, 280};
        constexpr render::Point kCancel{160, 400}, kAccept{480, 403};
        p.key('n');
        REQUIRE(p.top() == "new-game-options");
        CHECK(shown() == sim::NewGameSettings{});
        // CANCEL keeps nothing.
        click(kDifficulty);
        click(kCancel);
        REQUIRE(p.top() == "main-menu");
        CHECK(written == 0);
        p.key('n');
        CHECK(shown() == sim::NewGameSettings{});
        // ACCEPT keeps the choices, whatever becomes of the game.
        click(kDifficulty);
        click(kSize);
        click(kPlayers);
        click(kTactical);
        const sim::NewGameSettings chosen = shown();
        click(kAccept);
        CHECK(p.top() != "new-game-options");
        CHECK(written == 1);
        CHECK(p.session.options.new_game.difficulty == 1);
        CHECK(p.session.options.new_game.galaxy_size == 2);
        CHECK(p.session.options.new_game.players == 6);
        CHECK(p.session.options.new_game.tactical_combat);
        auto menu = app::open_main_menu(p.options, p.session);
        REQUIRE(menu);
        p.stack.request(ui::Transition::restart(std::move(*menu)));
        p.key('n');
        CHECK(shown() == chosen);
        // A number of empires that only the Remake has, and the random one (#705).
        p.session.options.new_game.players = 13;
        p.session.options.new_game.random_players = true;
        click(kCancel);
        p.key('n');
        CHECK(shown().players == (classic ? 8 : 13));
        CHECK(shown().random_players == !classic);
        // Classic shows eight for it and leaves it alone, until another number is chosen there.
        if (classic) {
            click(kDifficulty);
            click(kAccept);
            CHECK(p.session.options.new_game.difficulty == 2);
            CHECK(p.session.options.new_game.players == 13);
            CHECK(p.session.options.new_game.random_players);
            auto again = app::open_main_menu(p.options, p.session);
            REQUIRE(again);
            p.stack.request(ui::Transition::restart(std::move(*again)));
            p.key('n');
            click(kPlayers);
            const int other = shown().players;
            CHECK(other != 8);
            click(kAccept);
            CHECK(p.session.options.new_game.players == other);
        }
    }
}

TEST_CASE("menus: a banner whose game cannot start counts once (needs MOO2_LBX_DIR, #907)", "[app][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, false);
    const auto humans = std::make_shared<app::HotseatHumans>();
    humans->settings.players = 2;
    humans->chosen.push_back({0, "FIRST", 0, std::nullopt});
    p.stack.request(app::choose_next_human(p.options, p.session, humans));
    const auto mouse = [&p](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.button = ui::MouseButton::left;
        e.pos = at;
        p.stack.handle(e);
    };
    const auto click = [&mouse](render::Point at) {
        mouse(ui::InputEvent::Type::mouse_move, at);
        mouse(ui::InputEvent::Type::mouse_down, at);
        mouse(ui::InputEvent::Type::mouse_up, at);
    };
    const render::Point race = ui::race_button_origin(3);
    click({race.x + 20, race.y + 20});
    p.stack.next_key_counts();  // no player: the test does not wait
    p.stack.handle(press(ui::Key::enter));
    REQUIRE(p.top() == "banner-select");
    p.session.rules.reset();  // whatever keeps the game from starting
    const render::Point second{ui::kBannerAt[1].x + 20, ui::kBannerAt[1].y + 20};
    for (int i = 0; i < 2; ++i) {
        click(second);
        REQUIRE(p.top() == "banner-select");
        CHECK(humans->chosen.size() == 1);
    }
}

TEST_CASE("menus: Classic has the original's and nothing of ours (needs MOO2_LBX_DIR)", "[app][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, true);
    CHECK_FALSE(app::menu_language(p.session));
    // The same picture as the original's menu, and none of the new keys.
    const auto art = ui::load_main_menu_art(*p.session.assets);
    REQUIRE(art);
    ui::Surface shown;
    p.stack.draw(shown);
    ui::Surface original;
    ui::MainMenuScreen plain(*art, nullptr);
    const app::MainMenuSaves saves = app::main_menu_saves(p.session);
    plain.set_enabled(ui::MenuButton::continue_game, saves.can_continue);
    plain.set_enabled(ui::MenuButton::load_game, saves.can_load);
    plain.draw(original);
    CHECK(std::ranges::equal(shown.pixels().pixels(), original.pixels().pixels()));
    p.key('o');
    p.key('a');
    CHECK(p.top() == "main-menu");
    CHECK(app::open_menu_of_settings(p.session, *p.stack.top()).kind == ui::Transition::Kind::stay);
    CHECK_FALSE(app::open_options_screen(p.session));
    CHECK(app::menu_tooltip(*p.stack.top(), {450, 260}, Language::english).empty());
    auto list = app::open_load_list(p.options, p.session);
    REQUIRE(list);
}

// A settings file of an older version holds "Recommended" as the list it was then. The next new game gets today's, and
// the file the word; an own choice stays, and the window tells what is new.
TEST_CASE("menus: after an update the next new game still starts with what was chosen (#1027, needs MOO2_LBX_DIR)",
          "[app][menus][rules][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    using Ids = std::vector<std::string>;
    const Ids old_recommended{"fix.design.miniaturization_loop", "fix.popup.colony_ship_count",
                              "fix.research.ai_pick_nothing_finishable", "fix.research.chain_self_loop",
                              "fix.specials.claimed_system_keeps_planets"};
    const Ids old_own{"fix.design.miniaturization_loop"};
    const auto registry = sim::rule_option_registry();
    for (const bool classic : {false, true}) {
        for (const bool own : {false, true}) {
            INFO("classic " << classic << ", own choice " << own);
            const sim::RuleMode mode = classic ? sim::RuleMode::classic : sim::RuleMode::remake;
            const Ids now = own ? sim::read_remembered(registry, mode, old_own).enabled
                                : sim::preset_options(registry, mode, sim::RulePreset::recommended);
            CHECK((!own || now.size() < sim::preset_options(registry, mode, sim::RulePreset::recommended).size()));
            Program p(dir, classic);
            auto& kept = classic ? p.session.last_rules_classic : p.session.last_rules_remake;
            kept = own ? old_own : old_recommended;
            p.session.remember_rules = [&](bool of_classic, const Ids& words) {
                CHECK(of_classic == classic);
                kept = words;
            };
            const auto wait = [&p] {
                for (int n = 0; n < 60; ++n) {
                    p.stack.tick();
                }
            };
            p.key('n');
            wait();
            REQUIRE(p.top() == "new-game-options");
            ui::InputEvent accept;  // the button of the game's own window
            accept.pos = {480, 403};
            accept.button = ui::MouseButton::left;
            for (const auto type :
                 {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                accept.type = type;
                p.stack.handle(accept);
            }
            wait();
            REQUIRE(p.top() == "rules");
            const auto* window = dynamic_cast<const ui::RulesScreen*>(p.stack.top());
            REQUIRE(window != nullptr);
            CHECK(window->state().enabled == now);
            CHECK(window->newer_note().empty() == !own);
            p.stack.next_key_counts();  // no player: the test does not wait
            p.stack.handle(press(ui::Key::enter));
            CHECK(p.session.new_game_rule_options == now);
            REQUIRE(kept);
            CHECK(*kept == sim::remembered_form(registry, mode, now));
            CHECK((*kept == Ids{"recommended"}) == !own);
        }
    }
    // The list behind the page of the settings keeps the same words.
    Program p(dir, false);
    p.session.last_rules_remake = old_recommended;
    Ids kept;
    auto list =
        app::open_rules_of_settings(p.session, ui::RulesPage::fixes, [&kept](const Ids& words) { kept = words; });
    REQUIRE(list.has_value());
    (*list)->handle(press(ui::Key::enter));
    CHECK(kept == Ids{"recommended"});
    CHECK(p.session.last_rules_remake == Ids{"recommended"});
}

// The page LOAD with the player's data (#1800, #1802): the level's word, room for every line; and Classic, which keeps
// the original's list whatever lies in the folder.
TEST_CASE("menus: LOAD shows the playthroughs first in the Remake, Classic keeps the original's list (needs data)",
          "[app][menus][data][load-page][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-playthroughs");
    fs::remove_all(dir);
    fs::create_directories(dir / "elsewhere");
    for (int n = 1; n <= 4; ++n) {
        auto game = test::saves::synthetic_game(static_cast<std::uint32_t>(n < 4 ? 7 : 8), 35001);
        const fs::path file = dir / ("SAVE" + std::to_string(n) + ".GAM");
        REQUIRE(save::write_original_save_file(file, game).has_value());
        fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(n));
    }
    fs::copy_file(dir / "SAVE4.GAM", dir / "KEPT1.GAM");
    for (const bool classic : {false, true}) {
        for (const Language language : {Language::english, Language::german}) {
            INFO((classic ? "Classic" : "Remake") << ", German: " << (language == Language::german));
            Program p(data, classic);
            p.session.language = language;
            p.session.save_dir = dir;
            p.session.options.load_folder = content::to_utf8(dir / "elsewhere");
            auto list = app::open_load_list(p.options, p.session);
            REQUIRE(list.has_value());
            p.stack.push(std::move(*list));
            if (classic) {
                // As a list made for these saves alone, dot by dot: no button, no line and no word more.
                const auto* menu = dynamic_cast<const ui::GameMenuScreen*>(p.stack.top());
                REQUIRE(menu != nullptr);
                CHECK(menu->state().page == ui::GameMenuPage::load);
                REQUIRE(menu->state().lists.size() == 1);
                const auto art = ui::load_game_menu_art(*p.session.assets, true);
                REQUIRE(art.has_value());
                ui::GameMenuState same = menu->state();
                ui::Surface shown;
                ui::Surface original;
                p.stack.draw(shown);
                ui::draw_game_menu(original, **art, same);
                CHECK(std::ranges::equal(shown.pixels().pixels(), original.pixels().pixels()));
                for (const char c : {'f', 'o'}) {
                    p.key(c);
                    CHECK(menu->state().page == ui::GameMenuPage::load);
                    CHECK(p.stack.top() == menu);
                }
                continue;
            }
            const auto* page = dynamic_cast<const ui::LoadScreen*>(p.stack.top());
            REQUIRE(page != nullptr);
            REQUIRE(page->page() == ui::LoadPage::games);
            REQUIRE(page->games().games.size() == 2);
            for (const ui::LoadGame& game : page->games().games) {
                REQUIRE(game.lines.size() == 5);
                CHECK(game.lines[2].find('%') == std::string::npos);
                CHECK(game.lines[2].find(", ") != std::string::npos);  // the level behind the date
                render::TextStyle style;
                style.font = 1;
                for (const std::string& line : game.lines) {
                    INFO(line);
                    CHECK(render::text_width(**p.session.assets->fonts(), style, line) <= 168);
                }
            }
            ui::Surface picture;
            p.stack.draw(picture);
            dump(picture, language == Language::german ? "playthroughs-de" : "playthroughs-en");
            click_in(p.stack, ui::load_button_rect(page->page(), ui::LoadButton::load));
            CHECK(page->page() == ui::LoadPage::saves);
            CHECK(page->saves().lines.size() == 3);
        }
    }
}

// What the page says of a folder it cannot use stands there whole, in both languages, also with larger boxes (#2093,
// #2094), and the save that is gone leads back to the playthroughs (#2095).
TEST_CASE("menus: LOAD says the whole sentence of a folder that cannot be used (needs data)",
          "[app][menus][data][load-page]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-load-note");
    fs::remove_all(dir);
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string tongue = german ? "de" : "en";
        fs::create_directories(dir / "inner");
        const auto open = [&](Program& p, const fs::path& last) {
            p.session.language = language;
            p.session.save_dir = dir / "none";
            p.session.options.load_folder = content::to_utf8(last);
            auto list = app::open_load_list(p.options, p.session);
            REQUIRE(list.has_value());
            p.stack.push(std::move(*list));
            const auto* page = dynamic_cast<const ui::LoadScreen*>(p.stack.top());
            REQUIRE(page != nullptr);
            click_in(p.stack, ui::load_button_rect(page->page(), ui::LoadButton::folder));
            REQUIRE(page->page() == ui::LoadPage::places);
            return page;
        };
        const auto go_to = [&](Program& p, const ui::LoadScreen* page, const std::string& title) {
            const auto found = std::ranges::find(page->places(), title, &ui::LoadPlace::title);
            REQUIRE(found != page->places().end());
            const auto at = static_cast<std::size_t>(found - page->places().begin());
            click_in(p.stack, ui::load_row_rect(ui::LoadPage::places, at));
        };
        // Every word of the note is drawn.
        const auto whole = [&](Program& p, const std::string& note, bool path_shown) {
            const auto art = ui::load_load_art(*p.session.assets);
            REQUIRE(art.has_value());
            ui::Surface surface;
            const ui::NativePainter painter(surface, (*art)->metal->palette, (*art)->metal->fonts.get());
            const ui::LoadNote out = ui::load_note(painter, path_shown, true, note);
            std::string drawn;
            for (const std::string& line : out.lines) {
                drawn += (drawn.empty() ? "" : " ") + line;
            }
            CHECK(drawn == render::utf8_to_font_text(note));
            const ui::LoadNote below = ui::load_note(painter, path_shown, false, note);
            CHECK((out.in_list || below.lines.size() == out.lines.size()));
        };
        const auto picture = [&](Program& p, const std::string& name) {
            ui::Surface surface;
            p.stack.draw(surface);
            dump(surface, name + "-" + tongue);
        };
        const std::string last = german ? "Letzter Ordner" : "Last Folder";
        {
            INFO(tongue << ": a folder that is gone, on the page of its saves");
            Program p(data, false);
            const auto* page = open(p, dir / "gone");
            go_to(p, page, last);
            REQUIRE(page->page() == ui::LoadPage::saves);
            whole(p, page->saves().note, false);
            picture(p, "load-gone-saves");
        }
        {
            INFO(tongue << ": a folder that goes while the player walks");
            Program p(data, false);
            const auto* page = open(p, dir);
            click_in(p.stack, ui::load_row_rect(ui::LoadPage::places, page->places().size() - 1));
            REQUIRE(page->page() == ui::LoadPage::folders);
            const auto inner = std::ranges::find(page->folder().lines, "inner", &ui::FolderLine::name);
            REQUIRE(inner != page->folder().lines.end());
            const auto at = static_cast<std::size_t>(inner - page->folder().lines.begin());
            fs::remove(dir / "inner");
            click_in(p.stack, ui::load_row_rect(ui::LoadPage::folders, at));
            whole(p, page->folder().note, true);
            picture(p, "load-gone-folder");
            ui::set_access_look(AccessSettings{.large_boxes = true}, language);
            picture(p, "load-gone-folder-large");
            ui::set_access_look(AccessSettings{}, language);
        }
        {
            INFO(tongue << ": a path too long for this Windows");
            const LongPathsAssumedOff off;
            Program p(data, false);
            const auto* page = open(p, test::long_folder(dir / "far"));
            go_to(p, page, last);
            whole(p, page->saves().note, false);
            whole(p, page->saves().note, true);
            picture(p, "load-too-long");
        }
        if (long_paths_usable()) {
            INFO(tongue << ": one save of the folder has too long a path");
            const fs::path picked = dir / "picked";
            fs::create_directories(picked);
            REQUIRE(save::write_original_save_file(picked / "SAVE1.GAM", test::saves::synthetic_game(7, 35001)));
            const fs::path remote = picked / (std::string(270 - picked.native().size(), 'x') + ".GAM");
            fs::copy_file(picked / "SAVE1.GAM", remote);
            {
                const LongPathsAssumedOff off;
                Program p(data, false);
                const auto* page = open(p, picked);
                go_to(p, page, last);
                REQUIRE(page->saves().lines.size() == 1);
                // Over a list with lines there is no other room: the two lines below hold every word.
                const auto art = ui::load_load_art(*p.session.assets);
                REQUIRE(art.has_value());
                ui::Surface surface;
                const ui::NativePainter painter(surface, (*art)->metal->palette, (*art)->metal->fonts.get());
                const std::string note = page->saves().note;
                CHECK(note.find(german ? "zu lang" : "too long") != std::string::npos);
                std::string drawn;
                for (const std::string& line : ui::load_note(painter, false, false, note).lines) {
                    drawn += (drawn.empty() ? "" : " ") + line;
                }
                CHECK(drawn == render::utf8_to_font_text(note));
                picture(p, "load-one-too-long");
            }
            fs::remove_all(picked);
        }
        if (long_paths_usable()) {
            INFO(tongue << ": a folder far down is shown with the end of its path");
            const fs::path deep = test::long_folder(dir / "far");
            fs::create_directories(deep / "inner");
            Program p(data, false);
            const auto* page = open(p, deep);
            click_in(p.stack, ui::load_row_rect(ui::LoadPage::places, page->places().size() - 1));
            REQUIRE(page->page() == ui::LoadPage::folders);
            picture(p, "load-deep-folder");
            fs::remove_all(dir / "far");
        }
    }
}

// The longest words of the page LOAD stand whole in their places (#2238, #2241), and the save page follows a language
// chosen over it (#2240).
TEST_CASE("menus: the words of a save without a name, of a closed folder and of another language (needs data)",
          "[app][menus][data][load-page]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-load-words");
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto game = test::saves::synthetic_game(7, 35001);
    game.header.description.clear();
    REQUIRE(save::write_original_save_file(dir / "SAVE10.GAM", game).has_value());
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        Program p(data, false);
        p.session.language = language;
        ui::set_access_look({}, language);
        p.session.save_dir = dir / "none";
        p.session.options.load_folder = content::to_utf8(dir);
        auto list = app::open_load_list(p.options, p.session);
        REQUIRE(list.has_value());
        p.stack.push(std::move(*list));
        const auto* page = dynamic_cast<const ui::LoadScreen*>(p.stack.top());
        REQUIRE(page != nullptr);
        click_in(p.stack, ui::load_button_rect(page->page(), ui::LoadButton::folder));
        const auto last =
            std::ranges::find(page->places(), german ? "Letzter Ordner" : "Last Folder", &ui::LoadPlace::title);
        REQUIRE(last != page->places().end());
        click_in(p.stack,
                 ui::load_row_rect(ui::LoadPage::places, static_cast<std::size_t>(last - page->places().begin())));
        REQUIRE(page->saves().lines.size() == 1);
        CHECK(page->saves().lines[0].row.name == (german ? "Spielstand ohne Namen" : "Saved game without a name"));
        ui::Surface surface;
        p.stack.draw(surface);
        dump(surface, std::string{"load-unnamed-"} + (german ? "de" : "en"));
        const auto art = ui::load_load_art(*p.session.assets);
        REQUIRE(art.has_value());
        const ui::NativePainter painter(surface, (*art)->metal->palette, (*art)->metal->fonts.get());
        const std::string note =
            german ? "Nicht alle Spielst\xC3\xA4nde sind da: Ein Ordner l\xC3\xA4sst sich nicht \xC3\xB6"
                     "ffnen."
                   : "Not all saves are shown: a folder cannot be opened.";
        std::string drawn;
        for (const std::string& line : ui::load_note(painter, false, false, note).lines) {
            drawn += (drawn.empty() ? "" : " ") + line;
        }
        CHECK(drawn == render::utf8_to_font_text(note));
        // With a path above it there is one line.
        const app::ListBreaksOff after(1);
        click_in(p.stack, ui::load_button_rect(page->page(), ui::LoadButton::folder));
        click_in(p.stack, ui::load_row_rect(ui::LoadPage::places, page->places().size() - 1));
        REQUIRE(page->page() == ui::LoadPage::folders);
        REQUIRE(page->folder().lines.size() == 1);
        const auto broken = ui::load_note(painter, true, true, page->folder().note);
        CHECK_FALSE(broken.in_list);
        CHECK(broken.lines.size() == 1);
        p.stack.draw(surface);
        dump(surface, std::string{"load-broke-off-"} + (german ? "de" : "en"));
    }
    // The save page of a running game: a game that needs other rules.
    save::Sidecar needs;
    needs.mode = save::SidecarMode::modern;
    needs.overlays = {"opt-ring"};
    REQUIRE(save::write_remake_game(dir / "SAVE1.omsave", test::saves::synthetic_game(7, 35001), needs,
                                    save::kOriginNewGame, {})
                .empty());
    Program p(data, false);
    p.session.language = Language::english;
    ui::set_access_look({}, Language::english);
    p.session.save_dir = dir;
    REQUIRE(app::load_game(p.options, p.session, dir / "SAVE10.GAM").has_value());
    auto menu = app::open_game_menu(p.options, p.session, p.game);
    REQUIRE(menu.has_value());
    p.stack.push(std::move(*menu));
    ui::Surface surface;
    for (int n = 0; n < 40; ++n) {  // the panel comes out
        p.stack.tick();
    }
    p.key('s');
    const auto* window = dynamic_cast<const ui::SaveScreen*>(p.stack.top());
    REQUIRE(window != nullptr);
    CHECK(window->slots().at(0).row.stardate == "needs other rules");
    CHECK(window->slots().at(0).tag == "Slot 1");
    p.session.language = Language::german;
    ui::set_access_look({}, Language::german);
    p.stack.tick();
    p.stack.draw(surface);
    CHECK(window->slots().at(0).row.stardate == "braucht andere Regeln");
    CHECK(window->slots().at(0).tag == "Platz 1");
    ui::set_access_look({}, Language::english);
}

// The buttons, fields and questions of LOAD and SAVE with the player's data, in both languages and with larger boxes
// (#2973 to #2976). Classic has the original's page for saving, whatever lies in the folder.
TEST_CASE("menus: deleting, names and more slots have room in both languages, Classic has none of it (needs data)",
          "[app][menus][data][load-page][save-page][classic]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-delete");
    const auto fill = [&dir] {
        fs::remove_all(dir);
        fs::create_directories(dir);
        for (int n = 1; n <= 12; ++n) {
            auto game = test::saves::synthetic_game(static_cast<std::uint32_t>(n < 8 ? 7 : 8), 35001);
            game.players[0].leader = "WWWWWWWWWWWWWWWWWWW";  // as long as a save keeps one
            game.header.description = std::format("A name of a save, number {}", n);
            const fs::path file = dir / std::format("SAVE{}.GAM", n);
            REQUIRE(save::write_original_save_file(file, game).has_value());
            fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(n));
        }
        fs::copy_file(dir / "SAVE1.GAM", dir / "KEPT1.GAM");
        fs::copy_file(dir / "SAVE1.GAM", dir / "KEPT2.GAM");
    };
    for (const Language language : {Language::english, Language::german}) {
        const std::string tongue = language == Language::german ? "-de" : "-en";
        INFO(tongue);
        fill();
        Program p(data, false);
        p.session.language = language;
        ui::set_access_look({}, language);
        p.session.save_dir = dir;
        REQUIRE(app::load_game(p.options, p.session, dir / "SAVE1.GAM").has_value());
        p.session.options.last_slot = 1;
        const auto picture = [&](const std::string& name) {
            for (const bool large : {false, true}) {
                ui::set_access_look(AccessSettings{.large_boxes = large}, language);
                ui::Surface surface;
                p.stack.draw(surface);
                dump(surface, name + (large ? "-large" : "") + tongue);
            }
            ui::set_access_look({}, language);
        };
        // The whole question stands in its window.
        const auto question = [&](const std::string& name) {
            const auto* box = dynamic_cast<const ui::DeleteBoxScreen*>(p.stack.top());
            REQUIRE(box != nullptr);
            INFO(box->asked().question << " " << box->asked().note);
            CHECK_FALSE(box->note_lines().empty());
            CHECK(box->note_lines().size() <= box->note_room());
            picture(name);
            return box;
        };
        auto menu = app::open_game_menu(p.options, p.session, p.game);
        REQUIRE(menu.has_value());
        p.stack.push(std::move(*menu));
        for (int n = 0; n < 40; ++n) {  // the panel comes out
            p.stack.tick();
        }
        // LOAD: the playthroughs, the name of one, the question about it.
        p.key('l');
        const auto* page = dynamic_cast<const ui::LoadScreen*>(p.stack.top());
        REQUIRE(page != nullptr);
        REQUIRE(page->page() == ui::LoadPage::games);
        picture("games");
        click_in(p.stack, ui::load_button_rect(ui::LoadPage::games, ui::LoadButton::rename));
        REQUIRE(page->naming());
        picture("games-naming");
        p.stack.handle(press(ui::Key::escape));
        click_in(p.stack, ui::load_button_rect(ui::LoadPage::games, ui::LoadButton::remove));
        question("games-delete");  // the longest one: the game is also the one that is played
        p.escape();
        // The saves of one, and the question about a save.
        click_in(p.stack, ui::load_button_rect(ui::LoadPage::games, ui::LoadButton::load));
        picture("saves");
        click_in(p.stack, ui::load_button_rect(ui::LoadPage::saves, ui::LoadButton::remove));
        REQUIRE(page->deleting());
        picture("saves-deleting");
        click_in(p.stack, ui::load_row_rect(ui::LoadPage::saves, 2));
        question("saves-delete");
        p.escape();
        p.escape();
        p.escape();
        REQUIRE(p.top() == "game-menu");
        // SAVE: 22 slots, ten in sight.
        p.key('s');
        const auto* window = dynamic_cast<const ui::SaveScreen*>(p.stack.top());
        REQUIRE(window != nullptr);
        CHECK(window->slots().size() == 22);
        CHECK(window->scrolls());
        picture("slots");
        click_in(p.stack, ui::load_row_rect(ui::LoadPage::saves, 3));
        REQUIRE(window->naming());
        picture("slots-naming");
        click_in(p.stack, ui::save_button_rect(ui::SaveButton::remove));
        click_in(p.stack, question("slots-delete")->button(true));
        p.stack.tick();
        CHECK_FALSE(fs::exists(dir / "SAVE4.GAM"));
        picture("slots-deleted");
        p.escape();
        REQUIRE(p.top() == "game-menu");
    }
    {
        INFO("Classic");
        fill();
        Program p(data, true);
        p.session.save_dir = dir;
        REQUIRE(app::load_game(p.options, p.session, dir / "SAVE1.GAM").has_value());
        auto menu = app::open_game_menu(p.options, p.session, p.game);
        REQUIRE(menu.has_value());
        p.stack.push(std::move(*menu));
        for (int n = 0; n < 40; ++n) {
            p.stack.tick();
        }
        p.key('s');
        const auto* page = dynamic_cast<const ui::GameMenuScreen*>(p.stack.top());
        REQUIRE(page != nullptr);
        CHECK(page->state().page == ui::GameMenuPage::save);
        const auto art = ui::load_game_menu_art(*p.session.assets, false);
        REQUIRE(art.has_value());
        ui::Surface shown;
        ui::Surface original;
        p.stack.draw(original);
        p.stack.draw(shown);
        ui::draw_game_menu(original, **art, page->state());  // the original's page over the same: not a dot changes
        CHECK(std::ranges::equal(shown.pixels().pixels(), original.pixels().pixels()));
        for (const ui::Key k : {ui::Key::del, ui::Key::page_down}) {
            p.stack.handle(press(k));
            CHECK(p.stack.top() == page);
        }
        CHECK(fs::exists(dir / "SAVE1.GAM"));
        CHECK_FALSE(fs::exists(dir / app::kDeletedFolder));
    }
    ui::set_access_look({}, Language::english);
}

// The name of a file can have 200 letters and that of an old save 36 wide ones (#2975, #2976): no dot of them beside
// their fields.
TEST_CASE("menus: long names stay inside the dark fields of LOAD and SAVE (needs data)",
          "[app][menus][data][load-page][save-page]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir = test::unique_root("menus-long-names");
    const auto picture_with = [&](const std::string& file, const std::string& name, bool saving) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        auto game = test::saves::synthetic_game(7, 35001);
        game.header.description = name;
        REQUIRE(save::write_original_save_file(dir / file, game).has_value());
        Program p(data, false);
        p.session.language = Language::english;
        p.session.save_dir = dir;
        p.session.options.last_slot = 1;
        if (saving) {
            auto window = app::open_save_page(p.session, [] {});
            REQUIRE(window.has_value());
            p.stack.push(std::move(*window));
            click_in(p.stack, ui::load_row_rect(ui::LoadPage::saves, 0));
        } else {
            auto list = app::open_load_list(p.options, p.session);
            REQUIRE(list.has_value());
            p.stack.push(std::move(*list));
        }
        ui::Surface surface;
        p.stack.draw(surface);
        dump(surface,
             std::string{"long-"} + (saving ? "save" : "load") + (name.size() > 1 || file.size() > 9 ? "" : "-not"));
        return surface.pixels();
    };
    const auto same_in = [](const render::Framebuffer8& a, const render::Framebuffer8& b, const render::Rect& part) {
        for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
            for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
                if (a.at({x, y}) != b.at({x, y})) {
                    return false;
                }
            }
        }
        return true;
    };
    {
        const auto shown = picture_with(std::string(120, 'W') + ".GAM", "x", false);
        const auto plain = picture_with("W.GAM", "x", false);
        const render::Rect field = ui::load_slot_field();
        CHECK_FALSE(same_in(shown, plain, field));
        CHECK(same_in(shown, plain, {0, field.y, field.x, field.h}));
        CHECK(same_in(shown, plain, {field.x + field.w, field.y, 640 - field.x - field.w, field.h}));
    }
    {
        const auto shown = picture_with("SAVE1.GAM", std::string(36, 'W'), true);
        const auto plain = picture_with("SAVE1.GAM", "W", true);
        const render::Rect row = ui::load_row_rect(ui::LoadPage::saves, 0);
        constexpr std::int32_t kFieldRight = 7 + ui::kSaveNameWidth + 8;
        CHECK_FALSE(same_in(shown, plain, {row.x, row.y, kFieldRight, row.h}));
        CHECK(same_in(shown, plain, {row.x + kFieldRight, row.y, row.w - kFieldRight, row.h}));
    }
}
