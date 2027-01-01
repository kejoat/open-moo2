// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page of a mod (#2804) as a player meets it, with a mod of our own that shows the income of the last 50 turns:
// opened by its key and from the game menu, read and closed with the keyboard alone, and its script ended by hand.
// Every window in both languages on 640x480, 960x720 and 1280x540, which is a screen of 21:9 with pixels of 4x4. Needs
// MOO2_LBX_DIR. OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "mod_window_walk.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/key_help_screen.hpp"

using namespace openmoo2;
using namespace mod_window_walk;

namespace {

// The income of the last 50 turns as bars, the sums as a table, his colonies, and a debt of the mod.
constexpr std::string_view kWindow = R"(
on("page", function(event)
  page.heading("debt.head")
  page.text("debt.text") page.number(game.shown("owed")) page.number(25)
  page.bar("debt.bar", game.shown("owed"), game.shown("loan") or 1)

  page.heading("empire.head")
  page.table()
  page.column("turn") page.column("income") page.column("production") page.column("research") page.column("food")
  local now, most = event.turn, 1
  for turn = math.max(1, now - 49), now do
    most = math.max(most, math.abs(game.own_at("income", turn) or 0))
  end
  for turn = now, math.max(1, now - 49), -10 do
    page.row()
    page.number(turn)
    for _, what in ipairs({ "income", "production", "research", "food" }) do page.number(game.own_at(what, turn)) end
  end

  page.heading("income.head")
  for turn = math.max(1, now - 49), now do
    page.bar("income.turn", game.own_at("income", turn), most) page.number(turn)
  end

  page.heading("colonies.head")
  page.table()
  page.column("colony") page.column("people") page.column("production") page.column("food")
  for i = 1, game.own("colonies") do
    page.row()
    page.colony_name(i) page.number(game.colony(i, "population"))
    page.number(game.colony(i, "production")) page.number(game.colony(i, "food"))
  end
end)
)";

// Rows of pixels that are the same with and without the window: nothing of it reaches the edge.
void check_edges(ui::ScreenStack& stack, render::Size canvas, const ui::Surface& without) {
    const ui::Surface with = shown(stack, canvas);
    const auto a = with.pixels().pixels(), b = without.pixels().pixels();
    const auto w = static_cast<std::size_t>(canvas.w), h = static_cast<std::size_t>(canvas.h);
    std::size_t touched = 0;
    for (std::size_t x = 0; x < w; ++x) {
        touched += a[x] != b[x] || a[(h - 1) * w + x] != b[(h - 1) * w + x] ? 1U : 0U;
    }
    for (std::size_t y = 0; y < h; ++y) {
        touched += a[y * w] != b[y * w] || a[y * w + w - 1] != b[y * w + w - 1] ? 1U : 0U;
    }
    CHECK(touched == 0);
}

}  // namespace

TEST_CASE("page of a mod: by key and from the game menu, both languages, every size (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {sample("test.loan", std::string{kWindow})}, 52);
    ui::ScreenStack& stack = on.game.stack;
    const auto before = on.s.save;
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        const std::string_view code = language == Language::german ? "de" : "en";
        for (const render::Size canvas : kCanvases) {
            CAPTURE(canvas.w, canvas.h, code);
            stack.set_canvas(canvas);
            settle(stack);
            const ui::Surface map = shown(stack, canvas);
            on.letter('x');
            REQUIRE(on.top() == "mod-page");
            const auto* page = dynamic_cast<const ui::ModPageScreen*>(stack.top());
            REQUIRE(page != nullptr);
            CHECK(page->page().instead.empty());
            const auto name = [&](std::string_view what) {
                return std::format("mod-page-{}-{}x{}-{}", what, canvas.w, canvas.h, code);
            };
            check_edges(stack, canvas, map);
            picture(stack, canvas, name("top"));
            // Every word of the program and of the mod finds its room: nothing is cut at these sizes.
            REQUIRE(page->rows().size() > 60);
            CHECK(page->page().parts.at(1).text.find(
                      app::names_language(on.s) == DataLanguage::german ? "180 MC" : "180 BC") != std::string::npos);
            for (const ui::ModPageRow& row : page->rows()) {
                for (const ui::ModPageRow::Piece& piece : row.pieces) {
                    INFO(piece.text);
                    CHECK_FALSE(piece.text.ends_with("..."));
                }
            }
            press(stack, ui::Key::page_down);
            picture(stack, canvas, name("middle"));
            press(stack, ui::Key::end);
            CHECK(page->scroller().first() + page->scroller().visible() == page->rows().size());
            picture(stack, canvas, name("end"));
            press(stack, ui::Key::home);
            CHECK(page->scroller().first() == 0);
            on.letter('x');  // the key closes what it has opened
            CHECK(on.top() == "galaxy-map");
            // From the game menu: the scripts of this game, then the page, and back step by step.
            on.letter('g');
            REQUIRE(on.top() == "game-menu");
            on.letter('m');
            REQUIRE(on.top() == "game-scripts");
            check_edges(stack, canvas, map);
            picture(stack, canvas, std::format("mod-scripts-{}x{}-{}", canvas.w, canvas.h, code));
            press(stack, ui::Key::enter);
            REQUIRE(on.top() == "mod-page");
            on.letter('m');
            CHECK(on.top() == "game-scripts");
            on.letter('m');
            CHECK(on.top() == "mods");
            for (const std::string_view under : {"game-scripts", "game-menu", "galaxy-map"}) {
                press(stack, ui::Key::escape);
                CHECK(on.top() == under);
            }
        }
    }
    CHECK(on.s.save == before);
    // Another language chosen over the open page, which was opened in German: everything on it follows.
    struct Back {  // the other tests expect English
        ~Back() { ui::set_access_look({}, Language::english); }
    } back;
    ui::set_access_look({}, Language::german);
    on.letter('x');
    const auto* page = dynamic_cast<const ui::ModPageScreen*>(stack.top());
    REQUIRE(page != nullptr);
    const auto title_of_page = [&] {  // the pixels of the upper edge, where only the program writes
        const ui::Surface all = shown(stack, kCanvases.back());
        const auto upper = all.pixels().pixels().first(static_cast<std::size_t>(kCanvases.back().w) *
                                                       static_cast<std::size_t>(page->layout().whose.y));
        return std::vector<std::uint8_t>(upper.begin(), upper.end());
    };
    const auto german = title_of_page();
    CHECK(page->page().when.starts_with("Spielzug "));
    on.s.language = Language::english;
    ui::set_access_look({}, Language::english);
    CHECK(title_of_page() != german);
    CHECK(page->page().when.starts_with("Turn "));
}

TEST_CASE("page of a mod: several pages, a fault, and the end of a script by hand (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir,
             {sample("test.loan", std::string{kWindow}),
              sample("test.broken", "on('page', function() error('no') end)"), sample("test.silent", "")},
             5);
    ui::ScreenStack& stack = on.game.stack;
    REQUIRE(on.s.mod_scripts);
    REQUIRE(on.s.mod_scripts->size() == 3);
    // The list of the keys names X only while it does something.
    for (const bool with_scripts : {false, true}) {
        const auto scripts = on.s.mod_scripts;
        if (!with_scripts) {
            on.s.mod_scripts.reset();
        }
        ui::InputEvent f1;
        f1.type = ui::InputEvent::Type::key_down;
        f1.key = ui::Key::function;
        f1.number = 1;
        REQUIRE(on.comforts->key(f1));
        const auto* keys = dynamic_cast<const ui::KeyHelpScreen*>(stack.top());
        REQUIRE(keys != nullptr);
        CHECK((std::ranges::count(keys->lines(), "X", &ui::KeyHelp::keys_english) == 1) == with_scripts);
        press(stack, ui::Key::escape);
        on.s.mod_scripts = scripts;
    }
    on.letter('x');
    REQUIRE(on.top() == "game-scripts");  // two pages: which one?
    std::size_t broken = 0;
    while (on.s.mod_scripts->at(broken).mod->head.id != "test.broken") {
        ++broken;
        REQUIRE(broken < 3);
    }
    for (std::size_t i = 0; i < broken; ++i) {
        press(stack, ui::Key::down);
    }
    press(stack, ui::Key::enter);
    REQUIRE(on.top() == "mod-page");
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        picture(stack, {640, 480}, std::format("mod-page-fault-{}", language == Language::german ? "de" : "en"));
    }
    press(stack, ui::Key::escape);
    REQUIRE(on.top() == "game-scripts");
    const auto* list = dynamic_cast<const ui::GameScriptsScreen*>(stack.top());
    REQUIRE(list != nullptr);
    CHECK_FALSE(list->enabled(ui::GameScriptsButton::page));
    // A no leaves it, a yes ends it.
    on.letter('e');
    REQUIRE(on.top() == "confirm-box");
    picture(stack, {640, 480}, "mod-scripts-end-question");
    press(stack, ui::Key::escape);
    CHECK(on.s.mod_scripts->at(broken).runs());
    on.letter('e');
    REQUIRE(on.top() == "confirm-box");
    press(stack, ui::Key::enter);
    CHECK(on.top() == "game-scripts");
    CHECK_FALSE(on.s.mod_scripts->at(broken).runs());
    CHECK_FALSE(list->enabled(ui::GameScriptsButton::end));
    picture(stack, {640, 480}, "mod-scripts-ended");
    on.letter('x');
    CHECK(on.top() == "galaxy-map");
    on.letter('x');
    CHECK(on.top() == "mod-page");  // only one page is left
    // Its button leads to the list, and a script ended there has no page left behind it.
    on.letter('m');
    REQUIRE(on.top() == "game-scripts");
    CHECK_FALSE(stack.has("mod-page"));
    std::size_t loan = 0;
    while (on.s.mod_scripts->at(loan).mod->head.id != "test.loan") {
        ++loan;
        REQUIRE(loan < 3);
        press(stack, ui::Key::down);
    }
    on.letter('e');
    REQUIRE(on.top() == "confirm-box");
    press(stack, ui::Key::enter);
    REQUIRE(on.top() == "game-scripts");
    CHECK_FALSE(on.s.mod_scripts->at(loan).runs());
    press(stack, ui::Key::escape);
    CHECK(on.top() == "galaxy-map");
}

// Every box that the game puts over the map comes before the page: the key does nothing there, and a page that is open
// takes nothing from the box above it.
TEST_CASE("page of a mod: it opens over no question, and a question lies over it (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][data][security]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {sample("test.loan", std::string{kWindow})}, 5);
    ui::ScreenStack& stack = on.game.stack;
    const auto question = [&on, &stack](int& answers) {
        auto art = ui::load_confirm_box_art(*on.s.assets);
        auto fonts = on.s.assets->fonts();
        REQUIRE(art.has_value());
        REQUIRE(fonts.has_value());
        stack.push(std::make_unique<ui::ConfirmBoxScreen>(std::move(*art), *fonts, "End the turn?",
                                                          [&answers](bool yes) { answers += yes ? 1 : 100; }));
        settle(stack);
        REQUIRE(on.top() == "confirm-box");
    };
    int answers = 0;
    question(answers);
    on.letter('x');
    CHECK(on.top() == "confirm-box");
    // Nor by the game menu that F10 opens over the question (#2804): MODS is the window Mods there.
    REQUIRE(app::settings_may_open(stack));
    stack.request(app::open_menu_of_settings(on.s, app::only_map_open(stack)));
    settle(stack);
    REQUIRE(on.top() == "game-menu");
    on.letter('m');
    CHECK(on.top() == "mods");
    press(stack, ui::Key::escape);
    press(stack, ui::Key::escape);
    settle(stack);
    REQUIRE(on.top() == "confirm-box");
    press(stack, ui::Key::enter);
    CHECK(answers == 1);
    CHECK(on.top() == "galaxy-map");
    for (const std::string_view other :
         {"info", "races", "colonies-list", "fleets", "leaders", "planets-list", "colony", "tactical", "turn-summary",
          "council", "audience", "save-list", "mod-page"}) {
        ui::InputEvent x;
        x.type = ui::InputEvent::Type::key_down;
        x.key = ui::Key::character;
        x.character = 'x';
        INFO(other);
        CHECK(ui::comfort_action(other, x, {}) != ui::ComfortAction::mod_pages);
    }
    on.letter('x');
    REQUIRE(on.top() == "mod-page");
    const auto* page = dynamic_cast<const ui::ModPageScreen*>(stack.top());
    question(answers);
    const std::size_t first = page->scroller().first();
    press(stack, ui::Key::end);
    CHECK(page->scroller().first() == first);
    click(stack, {page->layout().close.x + 5, page->layout().close.y + 5});  // beside the box, on a button of the page
    CHECK(stack.has("mod-page"));
    press(stack, ui::Key::escape);
    CHECK(answers == 101);
    CHECK(on.top() == "mod-page");
}

// Widest words in a page and in the list, both languages: no letter leaves the window.
TEST_CASE("page of a mod: the widest titles and words stay inside (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    test::ModFiles files = sample("test.wide", R"(on("page", function()
  page.heading("w") page.text("w") page.bar("w", -1000000000, 1000000000)
  page.table() for c = 1, 8 do page.column("w") end
  page.row() for c = 1, 8 do page.number(-1000000000) end
  page.row() for c = 1, 8 do page.word("w") end
end))");
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = std::format(R"({{"title": "{}", "w": "{}"}})", std::string(60, 'W'), std::string(300, 'W'));
        }
    }
    OnMap on(dir, {files}, 5);
    ui::ScreenStack& stack = on.game.stack;
    for (const render::Size canvas : kCanvases) {
        CAPTURE(canvas.w, canvas.h);
        stack.set_canvas(canvas);
        settle(stack);
        const ui::Surface map = shown(stack, canvas);
        on.letter('x');
        REQUIRE(on.top() == "mod-page");
        const auto* page = dynamic_cast<const ui::ModPageScreen*>(stack.top());
        const ui::Surface with = shown(stack, canvas);
        picture(stack, canvas, std::format("mod-page-widest-{}x{}", canvas.w, canvas.h));
        const render::Rect panel = page->layout().panel.rect();
        const auto a = with.pixels().pixels(), b = map.pixels().pixels();
        std::size_t outside = 0;
        for (std::int32_t y = 0; y < canvas.h; ++y) {
            for (std::int32_t x = 0; x < canvas.w; ++x) {
                const auto i =
                    static_cast<std::size_t>(y) * static_cast<std::size_t>(canvas.w) + static_cast<std::size_t>(x);
                outside += !panel.contains({x, y}) && a[i] != b[i] ? 1U : 0U;
            }
        }
        CHECK(outside == 0);
        // The numbers of eight columns are whole on each of them.
        std::size_t whole = 0;
        for (const ui::ModPageRow& row : page->rows()) {
            whole +=
                static_cast<std::size_t>(std::ranges::count(row.pieces, "-1000000000", &ui::ModPageRow::Piece::text));
        }
        CHECK(whole == 9);  // and that of the bar
        on.letter('x');
    }
}
