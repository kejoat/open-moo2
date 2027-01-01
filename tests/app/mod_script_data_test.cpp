// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A mod with a script (#2801) the way a player goes: switched on in the window Mods behind the question, begun with a
// new game, played, saved, and loaded on another PC with a yes and with a no. Both languages; the boxes fit the screen.
// Needs MOO2_LBX_DIR. OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../../src/app/src/mod_scripts.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/mods_screen.hpp"
#include "screen_picture.hpp"

using namespace openmoo2;
using namespace new_game_walk;
using test::picture;
namespace fs = std::filesystem;

namespace {

constexpr render::Point kAcceptOptions{480, 403}, kRacePicture{400, 158}, kBanner{140, 180};

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

test::ModFiles scripted(const std::string& script, const std::string& title) {
    test::ModFiles files =
        test::mod_files("test.gifts", "", R"("variables": [{"id": "count", "type": "counter", "max": 1000}])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = std::format(R"({{"title": "{}", "hello": "Hello there."}})", title);
        }
    }
    files.emplace_back("script/main.lua", script);
    return files;
}

void end_turns(app::Session& session, int count) {
    for (int n = 0; n < count; ++n) {
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }
}

std::string bytes_of_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::int64_t count_of(const app::Session& s) {
    REQUIRE(s.mod_scripts);
    return s.mod_scripts->front().values.front();
}

}  // namespace

TEST_CASE("game with the script of a mod: from the window to another PC (needs MOO2_LBX_DIR)",
          "[app][mods][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-script-game");
    test::write_mod(
        root / "mods" / "gifts.ommod",
        scripted("on('turn_start', function(e) act.add('count', 100) if e.turn == 1 then act.tell(1, 'hello') end "
                 "end)\n"
                 "on('turn_end', function() act.add('count', 1) act.give_money(1, 5)"
                 " act.tell(1, 'hello') end)",
                 "Small Gifts"));
    const fs::path file = root / "SAVE1.omsave";
    std::string at_the_end;
    {
        Menu game(dir, save::SidecarMode::modern);
        app::Session& s = game.session;
        game.options.mods_dir = (root / "mods").string();
        s.open_mods = [&game] {
            auto window = app::open_mods(game.options, game.session);
            REQUIRE(window.has_value());
            return ui::Transition::push(std::move(*window));
        };
        press(game.stack, ui::Key::character, 'd');
        REQUIRE(game.stack.top()->name() == "mods");
        // A no leaves it off.
        click(game.stack, middle(ui::mod_switch_rect(0)));
        REQUIRE(game.stack.top()->name() == "confirm-box");
        picture(game.stack, "mod-script-question");
        press(game.stack, ui::Key::escape);
        REQUIRE(game.stack.top()->name() == "mods");
        CHECK(std::ranges::none_of(s.mods, [](const std::string& m) { return m.starts_with("test.gifts"); }));
        CHECK(s.scripts_allowed.empty());
        // A yes switches it on, and off and on again asks nothing.
        click(game.stack, middle(ui::mod_switch_rect(0)));
        REQUIRE(game.stack.top()->name() == "confirm-box");
        press(game.stack, ui::Key::enter);
        REQUIRE(game.stack.top()->name() == "mods");
        CHECK(std::ranges::any_of(s.mods, [](const std::string& m) { return m.starts_with("test.gifts"); }));
        CHECK(s.options.allowed_scripts.size() == 32);
        picture(game.stack, "mod-script-window");
        const auto* window = dynamic_cast<const ui::ModsScreen*>(game.stack.top());
        REQUIRE(window != nullptr);
        CHECK(window->rows()[0].signs == (s.language == Language::german ? "Skript" : "Script"));
        click(game.stack, middle(ui::mod_switch_rect(0)));
        click(game.stack, middle(ui::mod_switch_rect(0)));
        REQUIRE(game.stack.top()->name() == "mods");
        CHECK(window->rows()[0].on);
        press(game.stack, ui::Key::escape);

        press(game.stack, ui::Key::character, 'n');
        click(game.stack, kAcceptOptions);
        REQUIRE(game.stack.top()->name() == "rules");
        press(game.stack, ui::Key::enter);
        click(game.stack, kRacePicture);
        press(game.stack, ui::Key::enter);
        click(game.stack, kBanner);
        REQUIRE(s.save != nullptr);
        CHECK(count_of(s) == 100);
        // What the script tells at the start comes first, then the name of the home star. A save made while the box is
        // open has it, too.
        REQUIRE(game.stack.top()->name() == "notice-box");
        picture(game.stack, "mod-script-start");
        REQUIRE(app::write_game_save(s, *s.save, root / "START.omsave").empty());
        press(game.stack, ui::Key::enter);
        CHECK(game.stack.top()->name() == "home-star-prompt");
        {
            Menu again(dir, save::SidecarMode::modern);
            again.options.load = (root / "START.omsave").string();
            again.session.scripts_allowed = s.scripts_allowed;
            auto map = app::open_galaxy_map(again.options, again.session);
            REQUIRE(map.has_value());
            again.stack.push(std::move(*map));
            settle(again.stack);
            REQUIRE(again.stack.top()->name() == "notice-box");
            press(again.stack, ui::Key::enter);
            CHECK(again.stack.top()->name() == "home-star-prompt");
        }
        end_turns(s, 2);
        CHECK(count_of(s) == 302);
        CHECK(std::ranges::any_of(s.pending_reports, [](const std::string& r) {
            return r.find("Small Gifts") != std::string::npos && r.find("Hello there.") != std::string::npos;
        }));
        REQUIRE(app::write_game_save(s, *s.save, file).empty());
        end_turns(s, 3);
        REQUIRE(app::write_game_save(s, *s.save, root / "END1.omsave").empty());
        at_the_end = bytes_of_file(root / "END1.omsave");
    }
    fs::remove_all(root / "mods");  // another PC, which has never had the mod
    for (const bool yes : {true, false}) {
        INFO("yes " << yes);
        Menu game(dir, save::SidecarMode::modern);
        app::Session& s = game.session;
        game.options.load = file.string();
        auto map = app::open_galaxy_map(game.options, s);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        REQUIRE((*map)->name() == "campaign-script");
        game.stack.push(std::move(*map));
        settle(game.stack);
        REQUIRE(game.stack.top()->name() == "confirm-box");
        picture(game.stack, yes ? "mod-script-load" : "mod-script-load-2");
        press(game.stack, yes ? ui::Key::enter : ui::Key::escape);
        settle(game.stack);
        CHECK(game.stack.top()->name() != "campaign-script");
        CHECK(game.stack.top()->name() != "confirm-box");
        end_turns(s, 3);
        if (yes) {
            REQUIRE(app::write_game_save(s, *s.save, root / "END2.omsave").empty());
            CHECK(bytes_of_file(root / "END2.omsave") == at_the_end);
        } else {
            CHECK(count_of(s) == 302);  // it goes on without the script
            CHECK(s.mod_scripts->front().end == mods::ScriptEnd::declined);
        }
    }
    fs::remove_all(root);
}

// The longest titles in every box there is, in both languages.
// Battles are told behind the turn: one that is saved, left and loaded in the middle of its battles tells the same ones
// as one that is played through. Each pays by its star and its sides, and throws dice: told twice, in another order or
// not at all shows in the treasury.
TEST_CASE("battle save: a turn left in its battles tells the script of a mod the same (#2802) (needs MOO2_LBX_DIR)",
          "[app][mods][script][battle-save][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (dir.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const auto mod = test::read_mod(scripted(R"(
on("battle_fought", function(e)
  act.add("count", 1)
  act.give_money(1, 1000 * e.star + 100 * e.attacker + 10 * e.defender + e.winner + game.random(1, 100000))
end)
on("turn_end", function(e) act.give_money(1, 100000 * game.counter("count") + e.left_out) end))",
                                             "Battles"))
                         .mod;
    REQUIRE(mod);
    int battles = 0;
    for (test::Case c : test::read_cases(content::from_utf8(file))) {
        INFO(content::to_utf8(c.save));
        const fs::path folder = test::unique_root("mod-script-battle");
        fs::create_directories(folder);
        const fs::path without = folder / "WITHOUT.omsave";
        {
            auto g = test::open(c.save, dir, save::SidecarMode::modern, rules, folder);
            if (app::hotseat_game(g->session)) {
                continue;  // scripts run in a game with one person
            }
            app::allow_script_mark(g->session, mods::script_mark(*mod), true);
            test::scripts_allowed_in_tests = g->session.options.allowed_scripts;
            REQUIRE(app::write_quick_save(g->session, without).empty());
            g->session.mod_scripts = std::make_shared<const mods::GameScripts>(mods::scripts_of(std::vector{mod}, 5));
            c.save = folder / "WITH.omsave";
            REQUIRE(app::write_quick_save(g->session, c.save).empty());
        }
        const test::Played through = test::play(c, dir, rules, folder, false);
        const test::Played left = test::play(c, dir, rules, folder, true);
        CHECK(left.loads > 0);
        CHECK(left.game == through.game);
        CHECK(left.log == through.log);
        WARN(through.battles << " battles, " << left.loads << " loads");
        battles += through.battles;
        if (through.battles > 0) {  // and they are told at all: without the mod the turn ends with other money
            test::Case plain = c;
            plain.save = without;
            const test::Played none = test::play(plain, dir, rules, folder, false);
            const bool over = std::ranges::any_of(none.log, [](const std::string& line) {
                return line.find("The game is over.") != std::string::npos ||
                       line.find("Das Spiel ist zu Ende.") != std::string::npos;
            });
            const bool other = none.game != through.game;
            CHECK(other != over);  // a turn that ends the game asks no script any more
        }
    }
    test::scripts_allowed_in_tests.clear();
    CHECK(battles > 0);
}

TEST_CASE("the scripts of mods: every box fits the screen (needs MOO2_LBX_DIR)", "[app][mods][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string title(60, 'W');
    test::ModFiles files = scripted("local a = 1", title);
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            std::string words;
            while (words.size() < 3900) {
                words += "handsome words ";
            }
            text = std::format(R"({{"title": "{}", "hello": "{}"}})", title, words);
        }
    }
    const auto mod = test::read_mod(files).mod;
    REQUIRE(mod);
    // The same mod with windows that order something: the questions say that, too (#2847).
    test::ModFiles with_orders = files;
    for (auto& [name, text] : with_orders) {
        if (name == "mod.json") {
            text.insert(text.find('{') + 1, R"("orders": ["press", "my_turn"], )");
        }
    }
    with_orders.emplace_back("script/window.lua", "on('press', function() end)");
    const auto orders = test::read_mod(with_orders).mod;
    REQUIRE(orders);
    REQUIRE(orders->wants_orders());
    Menu game(dir, save::SidecarMode::modern);
    app::Session& s = game.session;
    mods::GameScripts scripts = mods::scripts_of(std::vector(8, mod));
    scripts[0].state.stop = scripting::ScriptStop{
        .fault = scripting::Fault::machine, .event = scripting::Event::turn_start, .turn = 1'000'000};
    const auto notice = ui::load_notice_box_art(*s.assets);
    const auto fonts = s.assets->fonts();
    REQUIRE(notice.has_value());
    REQUIRE(fonts.has_value());
    for (const Language language : {Language::english, Language::german}) {
        s.language = language;
        s.new_game_mods.scripted.assign(8, mod);
        save::SaveFile unused;
        const auto several = app::begin_mod_scripts(s, unused, false);
        REQUIRE(several.has_value());
        // The two questions stand in the box with YES and NO, which has less room and squeezes what does not fit: its
        // letters must stay those of a notice at least.
        const auto plain = test::read_mod(scripted("local a = 1", "A Loan for Everybody")).mod;
        REQUIRE(plain);
        // With a page the question at a load is longer (#2804).
        test::ModFiles with_page = files;
        with_page.emplace_back("script/window.lua", "on('page', function() end)");
        const auto paged = test::read_mod(with_page).mod;
        REQUIRE(paged);
        REQUIRE_FALSE(paged->window.empty());
        for (const std::string& question :
             {app::mod_script_question(s, title, true), app::mod_load_question(s, mods::scripts_of(std::vector{mod})),
              app::mod_load_question(s, mods::scripts_of(std::vector(8, mod))),
              app::mod_load_question(s, mods::scripts_of(std::vector(8, paged))),
              app::mod_script_question(s, "A Loan for Everybody", false),
              app::mod_script_question(s, title, true, true),
              app::mod_load_question(s, mods::scripts_of(std::vector(8, orders))),
              app::end_script_question(s, mods::scripts_of(std::vector{mod}).front()),
              app::mod_load_question(s, mods::scripts_of(std::vector(2, plain)))}) {
            INFO(question);
            render::ParagraphStyle style;
            style.font = 4;
            style.outline_style = 0;
            const auto layout = render::squeeze_paragraph(**fonts, style, render::utf8_to_font_text(question),
                                                          ui::kConfirmTextWidth, ui::kConfirmTextMaxHeight);
            CHECK(layout.height() <= ui::kConfirmTextMaxHeight);
            CHECK(layout.style.font >= 2);
        }
        const std::vector<std::string> texts{app::mod_script_report(scripts, {.script = 0, .stopped = true}, language),
                                             app::mod_script_report(scripts, {.script = 0, .text = "hello"}, language),
                                             several->told.at(static_cast<std::size_t>(language))};
        for (std::size_t n = 0; n < texts.size(); ++n) {
            INFO(texts[n]);
            ui::Surface below, surface;
            game.stack.draw(below);
            game.stack.draw(surface);
            ui::NoticeBoxScreen(*notice, *fonts, render::utf8_to_font_text(texts[n])).draw(surface);
            const auto pixels = surface.pixels().pixels();
            const auto untouched = [&](std::size_t line) {
                return std::ranges::equal(pixels.subspan(line * 640, 640),
                                          below.pixels().pixels().subspan(line * 640, 640));
            };
            CHECK(untouched(4));
            CHECK(untouched(475));
            CHECK_FALSE(untouched(240));
        }
    }
}
