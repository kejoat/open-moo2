// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The panels of mods (#2846) as a player meets them, with the player's data: beside the map, a colony, the list of
// colonies and the fleets, in both languages on 640x480, 960x720 and 1280x540. Needs MOO2_LBX_DIR.
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/app/src/mod_panels.hpp"
#include "../../src/app/src/wide_stage.hpp"
#include "mod_window_walk.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/mod_panels.hpp"

using namespace openmoo2;
using namespace mod_window_walk;

namespace {

// Something short for each screen, as an author would show it.
constexpr std::string_view kPanels = R"(
on("panel", function(event)
  if event.screen == "map" then
    page.bar("debt.bar", game.shown("owed"), game.shown("loan") or 1)
    page.text("debt.text") page.number(game.shown("owed")) page.number(25)
    page.table()
    page.column("empire.head") page.column("now") page.column("before")
    for _, what in ipairs({ "income", "production", "research", "food" }) do
      page.row()
      page.word(what) page.number(game.own(what)) page.number(game.own_at(what, event.turn - 10))
    end
  elseif event.screen == "colony" then
    local here = event.colony
    if not here then page.text("colony") return end
    page.text("here") page.colony_name(here)
    page.bar("people", game.colony(here, "population"), game.colony(here, "most_population"))
    page.bar("production", game.colony(here, "production"), 20)
    page.bar("research", game.colony(here, "research"), 20)
    page.bar("food", game.colony(here, "food"), 20)
  elseif event.screen == "colonies" then
    page.table()
    page.column("colony") page.column("income") page.column("production")
    for i = 1, game.own("colonies") do
      page.row() page.colony_name(i) page.number(game.colony(i, "income")) page.number(game.colony(i, "production"))
    end
  else
    page.bar("command", game.own("command_used"), game.own("command_points"))
    for turn = math.max(1, event.turn - 9), event.turn do
      page.bar("turn.n", game.own_at("income", turn), 100) page.number(turn)
    end
  end
end)
)";

test::ModFiles with_panels(const std::string& id, std::string_view window = kPanels) {
    test::ModFiles files = sample(id, std::string{window}, R"(, "panels": ["map", "colony", "colonies", "fleets"])");
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text =
                R"({"title": "The Loan", "debt.bar": "to pay", "debt.text": "You owe {1} {money}, {2} {money} a turn.",
"empire.head": "Empire", "now": "Now", "before": "10 turns ago", "income": "Income", "production": "Industry",
"research": "Research", "food": "Food", "people": "People", "colony": "Colony", "here": "{1}",
"command": "Command points", "turn.n": "Turn {1}"})";
        } else if (name == "text/de.json") {
            text =
                R"({"title": "Der Kredit", "debt.bar": "offen", "debt.text": "Du schuldest {1} {money}, je Zug {2} {money}.",
"empire.head": "Reich", "now": "Jetzt", "before": "Vor 10 Zügen", "income": "Einnahmen", "production": "Industrie",
"research": "Forschung", "food": "Nahrung", "people": "Bewohner", "colony": "Kolonie", "here": "{1}",
"command": "Kommandopunkte", "turn.n": "Zug {1}"})";
        }
    }
    return files;
}

// The window of the program: the screens and the panels beside them, as the main loop puts them together.
struct Window {
    OnMap& on;
    app::PanelsBeside beside{on.s, on.game.stack};
    app::WideStage stage{};
    render::Size size{1280, 540};

    void lay_out() {
        beside.look(size, 1);
        on.game.stack.set_canvas({size.w - beside.panels().strip(), size.h});
    }
    const render::Rgba32Image& frame() {
        lay_out();
        beside.fill();
        ui::Surface surface;
        on.game.stack.draw(surface);
        beside.panels().draw_over_picture(surface);
        return stage.compose(surface, size, nullptr, 10, std::nullopt, false, &beside.panels());
    }
    void picture(const std::string& name) {
        const render::Rgba32Image& all = frame();
        const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
        if (folder.empty()) {
            return;
        }
        std::vector<std::uint8_t> rgb;
        for (std::size_t i = 0; i < all.bytes.size(); i += 4) {
            rgb.insert(rgb.end(), {all.bytes[i], all.bytes[i + 1], all.bytes[i + 2]});
        }
        const auto png =
            formats::encode_png_rgb(static_cast<std::uint32_t>(size.w), static_cast<std::uint32_t>(size.h), rgb);
        std::ofstream(fs::path{folder} / (name + ".png"), std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
};

void switch_all(app::Session& s) {
    for (const mods::GameScript& script : *s.mod_scripts) {
        for (std::size_t p = 0; p < mods::kPanelScreens.size(); ++p) {
            if (script.mod->panels[p] && !app::panel_switched_on(s, *script.mod, p)) {
                app::switch_panel(s, *script.mod, p, true);
            }
        }
    }
}

// Pixels of the window that are not those of the screen drawn alone for the same room, and where the first one is.
struct Changed {
    std::size_t count = 0;
    render::Rect around{};
};
Changed changed(const render::Rgba32Image& window, const ui::Surface& alone, std::int32_t strip) {
    Changed out;
    const formats::Palette palette = alone.rgb_palette();
    std::int32_t left = window.size.w, top = window.size.h, right = -1, bottom = -1;
    for (std::int32_t y = 0; y < alone.height(); ++y) {
        for (std::int32_t x = 0; x < alone.width(); ++x) {
            const auto& c = palette.colors[alone.pixels().at({x, y})];
            const std::uint8_t* seen = window.bytes.data() + static_cast<std::size_t>(y) * window.pitch() +
                                       static_cast<std::size_t>(strip + x) * 4;
            if (seen[0] != c.r || seen[1] != c.g || seen[2] != c.b) {
                ++out.count;
                left = std::min(left, x), top = std::min(top, y);
                right = std::max(right, x), bottom = std::max(bottom, y);
            }
        }
    }
    out.around = {left, top, right - left + 1, bottom - top + 1};
    return out;
}

// Opens the screen with this name from the map.
void go_to(OnMap& on, std::string_view screen) {
    if (screen == "fleets") {
        on.letter('f');
    } else if (screen != "galaxy-map") {
        on.letter('c');
        if (screen == "colony") {
            click(on.game.stack, {30, 48});  // the name of the first one
        }
    }
    REQUIRE(on.top() == screen);
}
void back(OnMap& on) {
    for (int n = 0; n < 4 && on.top() != "galaxy-map"; ++n) {
        press(on.game.stack, ui::Key::escape);
    }
    REQUIRE(on.top() == "galaxy-map");
}

}  // namespace

TEST_CASE("panels of a mod: beside the four screens, both languages, every size (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {with_panels("test.loan")}, 52);
    REQUIRE(on.s.mod_scripts);
    Window window{.on = on};
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        const std::string_view code = language == Language::german ? "de" : "en";
        for (const render::Size canvas : kCanvases) {
            window.size = canvas;
            for (const ui::ModPanelScreen& place : ui::kModPanelScreens) {
                CAPTURE(canvas.w, canvas.h, code, place.screen);
                on.s.options.mod_panels.clear();
                window.lay_out();
                go_to(on, place.screen);
                CHECK(window.beside.beside() == 0);
                switch_all(on.s);
                window.lay_out();
                const bool beside = canvas.w == 1280;
                CHECK((window.beside.panels().strip() > 0) == beside);
                const auto name = std::format("panel-{}-{}x{}-{}", place.screen, canvas.w, canvas.h, code);
                window.picture(name);
                // The screen is the one of a window of that width, and nothing of a panel lies on it but the tab.
                const std::int32_t strip = window.beside.panels().strip();
                ui::Surface alone;
                on.game.stack.draw(alone);
                CHECK(alone.pixels().size() == render::Size{canvas.w - strip, canvas.h});
                const Changed mark = changed(window.frame(), alone, strip);
                if (beside) {
                    CHECK(mark.count == 0);
                } else {
                    const render::Rect tab = *window.beside.panels().tab();
                    CHECK(render::intersect(mark.around, tab) == mark.around);
                    // On no button, no place of the keyboard, nothing that a right click explains.
                    for (const ui::HeldButton& b : on.game.stack.top()->held_buttons()) {
                        CHECK(render::intersect(b.field, tab).empty());
                    }
                    for (const render::Rect& r : on.game.stack.top()->mark_fields().places) {
                        CHECK(render::intersect(r, tab).empty());
                    }
                    REQUIRE(window.beside.next());
                    window.picture(name + "-open");
                    const Changed open = changed(window.frame(), alone, 0);
                    CHECK(open.around.x == 0);
                    CHECK(open.around.x + open.around.w <= 14 + ui::kModPanelWidth);
                }
                // No word of the sample is cut: the names before bars take their room first.
                for (const ui::ModPanelBlock& block : window.beside.panels().blocks()) {
                    for (const ui::ModPanelBlock::Line& line : block.lines) {
                        for (const ui::ModPageRow::Piece& piece : line.row.pieces) {
                            INFO(piece.text);
                            CHECK(piece.whole.empty());
                        }
                    }
                }
                REQUIRE(window.beside.panels().blocks().size() == 1);
                CHECK(window.beside.panels().blocks()[0].lines.size() <= ui::kModPanelLines);
                back(on);
            }
        }
    }
}

// The same walk through the screens without a mod, with its panels off and with them on: at every step the same bytes,
// and the game is another object only where the game itself gives an order. Opening the list of colonies is one (it
// notes that the player has seen it). No picture and no click on a panel makes another object.
TEST_CASE("panels of a mod: the same game without a mod, with its panels off and on (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    enum class With : std::uint8_t { nothing, off, on };
    struct Step {
        bool other_object = false;
        save::Bytes bytes{};
    };
    const auto walk = [&dir](With with, render::Size canvas) {
        std::vector<test::ModFiles> mods;
        if (with != With::nothing) {
            mods.push_back(with_panels("test.loan"));
        }
        OnMap on(dir, mods, 52);
        Window window{.on = on, .size = canvas};
        if (with == With::on) {
            switch_all(on.s);
        }
        std::vector<Step> steps;
        for (int round = 0; round < 2; ++round) {
            for (const ui::ModPanelScreen& place : ui::kModPanelScreens) {
                CAPTURE(static_cast<int>(with), round, place.screen);
                const auto before = on.s.save;
                go_to(on, place.screen);
                const auto opened = on.s.save;
                const std::uint32_t runs = window.beside.runs();
                (void)window.frame();
                (void)window.beside.next();
                (void)window.frame();
                CHECK((window.beside.runs() > runs) == (with == With::on));
                if (with == With::on && !window.beside.panels().open()) {
                    (void)window.beside.next();
                }
                (void)window.frame();
                CHECK(on.s.save == opened);  // neither a picture nor the key
                back(on);
                auto out = save::serialize_save(*on.s.save, "walk");
                REQUIRE(out.has_value());
                steps.push_back({.other_object = on.s.save != before, .bytes = std::move(*out)});
                if (place.screen == "galaxy-map" || place.screen == "fleets") {
                    CHECK(on.s.save == before);
                }
            }
        }
        return steps;
    };
    for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
        CAPTURE(canvas.w);
        const auto without = walk(With::nothing, canvas), off = walk(With::off, canvas), on = walk(With::on, canvas);
        REQUIRE(without.size() == 8);
        for (std::size_t i = 0; i < without.size(); ++i) {
            CAPTURE(i);
            CHECK(off[i].other_object == without[i].other_object);
            CHECK(on[i].other_object == without[i].other_object);
            CHECK(off[i].bytes == without[i].bytes);
            CHECK(on[i].bytes == without[i].bytes);
        }
    }
}

// A box over the map: no word of the mod, no tab, and the map stays where it is.
TEST_CASE("panels of a mod: a box over the screen takes their words away (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][data][security]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {with_panels("test.loan")}, 52);
    ui::ScreenStack& stack = on.game.stack;
    Window window{.on = on};
    switch_all(on.s);
    for (const render::Size canvas : {render::Size{1280, 540}, {640, 480}}) {
        CAPTURE(canvas.w);
        window.size = canvas;
        (void)window.frame();
        if (!window.beside.panels().open()) {
            REQUIRE(window.beside.next());
        }
        const render::Rgba32Image open = window.frame();
        const std::int32_t strip = window.beside.panels().strip();
        const std::uint32_t runs = window.beside.runs();
        for (const char box : {'g', 'x'}) {  // the game menu, a page of the mod
            on.letter(box);
            REQUIRE(on.top() != "galaxy-map");
            const render::Rgba32Image under = window.frame();
            window.picture(std::format("panel-under-box-{}-{}x{}", box, canvas.w, canvas.h));
            CHECK(window.beside.panels().strip() == strip);
            ui::Surface alone;
            stack.draw(alone);
            CHECK(changed(under, alone, strip).count == 0);
            // The strip has its ground and its edge, and nothing in the lines where the words were.
            std::size_t green = 0;
            for (std::int32_t y = 0; y < canvas.h; ++y) {
                for (std::int32_t x = 0; x < strip; ++x) {
                    const std::uint8_t* c = under.bytes.data() + static_cast<std::size_t>(y) * under.pitch() +
                                            static_cast<std::size_t>(x) * 4;
                    green += c[1] > c[0] + 40 ? 1U : 0U;
                }
            }
            CHECK(green == 0);
            CHECK_FALSE(window.beside.next());
            CHECK(window.beside.runs() == runs);
            for (int n = 0; n < 4 && on.top() != "galaxy-map"; ++n) {
                press(stack, ui::Key::escape);
            }
            REQUIRE(on.top() == "galaxy-map");
            // And back again, as it was. The stars beside it have gone on twinkling.
            const render::Rgba32Image& back_again = window.frame();
            const render::Rect body = *window.beside.panels().body();
            bool same = true;
            for (std::int32_t y = body.y; y < body.y + body.h; ++y) {
                const std::size_t at =
                    static_cast<std::size_t>(y) * open.pitch() + static_cast<std::size_t>(body.x) * 4;
                same = same && std::equal(open.bytes.begin() + static_cast<std::ptrdiff_t>(at),
                                          open.bytes.begin() + static_cast<std::ptrdiff_t>(at) + body.w * 4,
                                          back_again.bytes.begin() + static_cast<std::ptrdiff_t>(at));
            }
            CHECK(same);
        }
    }
}

// The widest words and numbers stay inside of the panel, and eight mods go through their sheets by the key alone.
TEST_CASE("panels of a mod: the widest words, and eight of them (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    std::vector<test::ModFiles> mods;
    for (int n = 0; n < 8; ++n) {
        test::ModFiles files = with_panels(std::format("test.wide{}", n), R"(on("panel", function()
  page.heading("w") page.text("w") page.bar("w", -1000000000, 1000000000)
  page.table() for c = 1, 8 do page.column("w") end
  page.row() for c = 1, 8 do page.number(-1000000000) end
  for r = 1, 20 do page.row() for c = 1, 8 do page.word("w") end end
end))");
        for (auto& [name, text] : files) {
            if (name.starts_with("text/")) {
                text = std::format(R"({{"title": "{}", "w": "{}"}})", std::string(60, 'W'), std::string(70, 'W'));
            }
        }
        mods.push_back(std::move(files));
    }
    OnMap on(dir, mods, 5);
    Window window{.on = on};
    switch_all(on.s);
    for (const render::Size canvas : kCanvases) {
        CAPTURE(canvas.w, canvas.h);
        window.size = canvas;
        (void)window.frame();
        if (!window.beside.panels().open()) {
            REQUIRE(window.beside.next());
            (void)window.frame();
        }
        const std::int32_t strip = window.beside.panels().strip();
        std::size_t seen = 0;
        while (window.beside.panels().open()) {
            ++seen;
            REQUIRE(seen <= 8);
            window.picture(std::format("panel-widest-{}x{}-{}", canvas.w, canvas.h, seen));
            std::size_t hints = 0;  // the cut words say all of themselves at the pointer
            for (std::int32_t y = 0; y < canvas.h; y += 5) {
                const std::string hint = window.beside.panels().tooltip({30, y}, {30 - strip, y});
                // Words of the mod have been shortened in the middle to their most letters before.
                CHECK((hint.empty() || hint.find("WWWWWWWWWWWWWWW") != std::string::npos));
                hints += hint.empty() ? 0U : 1U;
            }
            CHECK(hints > 0);
            const render::Rgba32Image all = window.frame();
            if (strip == 0) {
                ui::Surface alone;
                on.game.stack.draw(alone);
                const Changed mark = changed(all, alone, 0);
                CHECK(mark.around.x + mark.around.w <= 14 + ui::kModPanelWidth);
                CHECK(mark.around.y >= 24);
                CHECK(mark.around.y + mark.around.h <= canvas.h - 24);
            } else {
                // The last columns before the edge are the ground's: no letter and no bar reaches it.
                std::size_t bright = 0;
                for (std::int32_t y = 2; y < canvas.h - 2; ++y) {
                    for (const std::int32_t x : {2, 4, 6, strip - 4, strip - 3}) {
                        const std::uint8_t* c = all.bytes.data() + static_cast<std::size_t>(y) * all.pitch() +
                                                static_cast<std::size_t>(x) * 4;
                        bright += c[1] > 90 ? 1U : 0U;
                    }
                }
                CHECK(bright == 0);
            }
            REQUIRE(window.beside.next());
            window.lay_out();
        }
        CHECK(seen == window.beside.panels().sheets());
        CHECK(seen > 1);
    }
}

// The switches in the list of this game's mods: by digit and by click, kept in the settings; a mod that has panels only
// says so on its page; where none is switched on, the key of the panels leads to the list.
TEST_CASE("panels of a mod: switched on and off in the list (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {with_panels("test.loan"), sample("test.page", "on('page', function() page.text('turn') end)")}, 52);
    ui::ScreenStack& stack = on.game.stack;
    Window window{.on = on};
    on.comforts->on_mod_panels([&window] { return window.beside.next(); });
    const auto shift_x = [&on, &stack] {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = 'x';
        e.shift = true;
        if (!on.comforts->key(e)) {
            stack.handle(e);
        }
        settle(stack);
    };
    window.size = {640, 480};
    window.lay_out();
    shift_x();
    REQUIRE(on.top() == "game-scripts");
    std::size_t with = 0;
    while (on.s.mod_scripts->at(with).mod->head.id != "test.loan") {
        ++with;
    }
    if (with == 1) {
        press(stack, ui::Key::down);
    }
    const auto* list = dynamic_cast<const ui::GameScriptsScreen*>(stack.top());
    REQUIRE(list != nullptr);
    CHECK(list->rows().at(with).has_panels());
    CHECK_FALSE(list->rows().at(1 - with).has_panels());
    on.letter('1');
    on.letter('3');
    CHECK(on.s.options.mod_panels == "test.loan:map test.loan:colonies");
    on.letter('3');
    const render::Rect fleets = ui::game_scripts_panel_rect(3);
    CHECK(list->click_sound({fleets.x + 5, fleets.y + 5}) == ui::ClickSound::field);
    click(stack, {fleets.x + 5, fleets.y + 5});
    CHECK(on.s.options.mod_panels == "test.loan:map test.loan:fleets");
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        settle(stack);
        picture(stack, {640, 480}, std::format("panel-switches-{}", language == Language::german ? "de" : "en"));
    }
    // The other mod has no switches: the same digits and places do nothing.
    press(stack, with == 1 ? ui::Key::up : ui::Key::down);
    on.letter('1');
    click(stack, {fleets.x + 5, fleets.y + 5});
    CHECK(on.s.options.mod_panels == "test.loan:map test.loan:fleets");
    press(stack, with == 1 ? ui::Key::down : ui::Key::up);
    press(stack, ui::Key::enter);
    REQUIRE(on.top() == "mod-page");
    const auto* page = dynamic_cast<const ui::ModPageScreen*>(stack.top());
    REQUIRE(page != nullptr);
    CHECK(page->page().instead.find("keine eigene Seite") != std::string::npos);
    press(stack, ui::Key::escape);
    CHECK_FALSE(list->enabled(ui::GameScriptsButton::page));
    back(on);
    window.size = {1280, 540};
    window.lay_out();
    CHECK(window.beside.panels().strip() > 0);
    shift_x();  // now it is the panel's own key
    CHECK(on.top() == "galaxy-map");
    window.lay_out();
    CHECK(window.beside.panels().strip() == 0);
}

// The program itself, without a window on the screen: a click counts where the player sees the thing, beside the strip,
// after it was folded away and after the tab has brought it back, and one on the panel reaches nothing of the game.
TEST_CASE("panels of a mod: the clicks of the whole program (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-panel-run");
    fs::create_directories(root / "saves");
    PlayerConfig settings;
    {
        OnMap on(dir, {with_panels("test.loan")}, 52);
        switch_all(on.s);
        settings.comfort.game.mod_panels = on.s.options.mod_panels;
        settings.comfort.game.allowed_scripts = mods::script_mark(*on.s.mod_scripts->front().mod).substr(0, 32);
        // A first research project, so that no question stands in the way.
        constexpr std::size_t kFieldState = 0xC4, kFields = 83;
        constexpr std::uint8_t kResearchable = 2;
        save::SaveFile game = *on.s.save;
        std::size_t field = 1;
        while (field < kFields && game.players[on.s.viewer].raw[kFieldState + field] != kResearchable) {
            ++field;
        }
        REQUIRE(field < kFields);
        game.players[on.s.viewer].research_target = static_cast<std::uint8_t>(field);
        REQUIRE(app::write_game_save(on.s, game, root / "game.omsave").empty());
    }
    const auto play = [&](const PlayerConfig& config, const std::string& script, std::int64_t frames) {
        std::ofstream(root / "openmoo2.ini", std::ios::binary) << format_config(config);
        std::ofstream(root / "script.txt", std::ios::binary) << script;
        app::Options o;
        o.headless = o.mute = true;
        o.canvas_width = 1280;
        o.canvas_height = 540;
        o.data_dir = dir;
        o.load = content::to_utf8(root / "game.omsave");
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.save_dir = content::to_utf8(root / "saves");
        o.settings_file = content::to_utf8(root / "openmoo2.ini");
        o.input_script = content::to_utf8(root / "script.txt");
        o.frames = frames;
        std::vector<std::string> screens;
        std::vector<std::size_t> greens;  // of the line that says whose panel it is, in the corner of each picture
        o.test_picture = [&](const render::Rgba32Image& picture, std::string_view screen) {
            screens.emplace_back(screen);
            std::size_t green = 0;
            for (std::int32_t y = 6; y < 24 && picture.size.w == 1280; ++y) {
                const std::uint8_t* row = picture.bytes.data() + static_cast<std::size_t>(y) * picture.pitch();
                for (std::int32_t x = 10; x < 190; ++x) {
                    const std::uint8_t* c = row + static_cast<std::size_t>(x) * 4;
                    green += c[1] > c[0] + 40 && c[1] > c[2] + 40 ? 1U : 0U;
                }
            }
            greens.push_back(green);
        };
        CHECK(app::run(o) == 0);
        return std::pair{screens, greens};
    };
    // Where COLONIES stands in the bar with the strip and without it.
    constexpr std::string_view kBeside = "300 506", kAlone = "102 506";
    const std::string begin = "at 40 key enter\nat 60 key escape\n";  // whatever the loaded game says first
    std::string script = begin;
    script += std::format("at 100 click 100 300\nat 130 click {}\nat 170 key escape\n", kBeside);
    script += std::format("at 200 click 200 15\nat 230 click {}\nat 270 key escape\n", kAlone);  // folded away
    script += std::format("at 300 click 4 220\nat 330 click {}\nat 370 key escape\n", kBeside);  // and back
    script += std::format("at 400 key shift+x\nat 430 click {}\nat 470 key escape\n", kAlone);   // by the key
    const auto [screens, greens] = play(settings, script, 500);
    REQUIRE(screens.size() >= 490);
    for (const auto& [tick, screen, words] : std::vector<std::tuple<std::size_t, std::string, bool>>{
             {95, "galaxy-map", true},      // the panel beside the map
             {125, "galaxy-map", true},     // a click on it did nothing
             {165, "colonies-list", true},  // the button under the pointer
             {195, "galaxy-map", true},
             {225, "galaxy-map", false},  // folded away
             {265, "colonies-list", false},
             {325, "galaxy-map", true},
             {365, "colonies-list", true},
             {425, "galaxy-map", false},
             {465, "colonies-list", false}}) {
        INFO("tick " << tick);
        CHECK(screens.at(tick) == screen);
        CHECK((greens.at(tick) > 40) == words);
    }
    // With none switched on the same game has no strip at all.
    settings.comfort.game.mod_panels.clear();
    const auto [plain, none] = play(settings, begin + std::format("at 130 click {}\n", kAlone), 170);
    CHECK(plain.at(165) == "colonies-list");
    CHECK(none.at(95) < 40);
    std::error_code gone;
    fs::remove_all(root, gone);
}

// The tutorial is a campaign of its own: its map has the whole window, and no strip moves what its marks point at, also
// when it is begun from a game with panels (the boxes and marks are laid out in the picture of the screens).
TEST_CASE("panels of a mod: none beside the tutorial (needs MOO2_LBX_DIR)",
          "[app][mods][script][window][panel][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {with_panels("test.loan")}, 52);
    switch_all(on.s);
    Window window{.on = on};
    (void)window.frame();
    REQUIRE(window.beside.panels().strip() > 0);
    on.game.options.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    on.game.options.campaign_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns");
    on.game.stack.request(app::open_tutorial(on.game.options, on.s));
    settle(on.game.stack);
    REQUIRE(on.top() == "new-game-options");
    // Through the windows of a new game to its map: nowhere a strip.
    for (int n = 0; n < 15; ++n) {
        INFO(n << " " << on.top());
        window.lay_out();
        CHECK(window.beside.beside() == 0);
        CHECK(window.beside.panels().strip() == 0);
        CHECK_FALSE(window.beside.panels().tab());
        if (on.top() == "galaxy-map") {
            break;
        }
        press(on.game.stack, ui::Key::enter);
    }
    REQUIRE(on.s.campaign != nullptr);
    REQUIRE(on.game.stack.base()->name() == "galaxy-map");
}
