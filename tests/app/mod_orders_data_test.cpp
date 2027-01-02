// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Orders of a mod (#2847) as a player meets them, with the player's data: the buttons on its page and its panel, the
// note, the two switches and their question, what binds, the sign on the map. In both languages, on 640x480 and
// 1280x540, by keyboard alone. Needs MOO2_LBX_DIR. OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/mod_order_windows.hpp"
#include "../../src/app/src/mod_orders.hpp"
#include "../../src/app/src/mod_panels.hpp"
#include "../../src/app/src/wide_stage.hpp"
#include "../../src/ui/src/book_look.hpp"
#include "mod_window_walk.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/game_options.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/mod_orders_screen.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"

using namespace openmoo2;
using namespace mod_window_walk;
using app::OrderSwitch;

namespace {

constexpr std::array<render::Size, 2> kSizes{{{640, 480}, {1280, 540}}};

// A steward: what an author would do with the list of orders.
constexpr std::string_view kSteward = R"(
local function offer()
  page.button("tax", "tax", 30) page.number(30)
  page.button("goods", "goods", 0)
  page.button("scrap", "scrap", 1)
end
on("page", function()
  page.heading("head")
  page.text("idle") page.number(game.own("colonies")) page.number(game.tax())
  offer()
  page.text("list")
  page.table()
  page.column("colony") page.column("people") page.column("price")
  for i = 1, game.own("colonies") do
    page.row() page.colony_name(i) page.number(game.colony(i, "population")) page.number(game.price(i))
  end
end)
on("panel", function()
  page.text("idle") page.number(game.own("colonies")) page.number(game.tax())
  offer()
end)
on("press", function(event)
  if event.button == "tax" then
    act.tax(event.number)
  elseif event.button == "scrap" then
    act.scrap(event.number)
  else
    if game.own("income") < 0 then act.tax(20) end
    local chosen = false
    for n = 1, game.choices() do chosen = chosen or game.choice(n, "chosen") == 1 end
    if not chosen then act.research(1) end
    for i = 1, game.own("colonies") do
      if not game.item(i, 1) then act.build(i, 207) act.build(i, 203) end
      if game.own("food") < 0 then act.people(i, "workers", "farmers", 1) end
    end
  end
end)
on("my_turn", function()
  act.tax(40)
  for i = 1, game.own("colonies") do act.build(i, 207) end
end)
)";

test::ModFiles steward() {
    test::ModFiles files =
        sample("test.steward", std::string{kSteward}, R"(, "panels": ["map"], "orders": ["press", "my_turn"])");
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "The Steward", "head": "What the steward offers",
"idle": "Colonies: {1}. Tax rate: {2} %.", "tax": "Taxes {1} %", "goods": "Put all in order",
"scrap": "Scrap a fleet", "list": "What the first item of each list would cost:", "colony": "Colony",
"people": "People", "price": "Price"})";
        } else if (name == "text/de.json") {
            text = R"({"title": "Der Verwalter", "head": "Was der Verwalter anbietet",
"idle": "Kolonien: {1}. Steuersatz: {2} %.", "tax": "Steuern {1} %", "goods": "Alles ordnen",
"scrap": "Flotte verschrotten", "list": "Was der erste Auftrag jeder Liste kosten würde:", "colony": "Kolonie",
"people": "Bewohner", "price": "Preis"})";
        }
    }
    return files;
}

// The window of the program: the screens, and the panels beside them, as the main loop puts them together.
struct Window {
    OnMap& on;
    app::PanelsBeside beside{on.s, on.game.stack};
    app::WideStage stage{};
    render::Size size{1280, 540};

    void lay_out() {
        beside.look(size, 1);
        on.game.stack.set_canvas({size.w - beside.panels().strip(), size.h});
    }
    void picture_of_all(const std::string& name) {
        lay_out();
        beside.fill();
        ui::Surface surface;
        on.game.stack.draw(surface);
        beside.draw_over_picture(surface);
        const render::Rgba32Image& all = stage.compose(surface, size, nullptr, 10, false, &beside.panels());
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
    // A key as the program hands it on: the panels hear it before the screen.
    void type(ui::Key key, bool shift = false) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = key;
        e.shift = shift;
        if (!beside.key(e)) {
            on.game.stack.handle(e);
        }
        settle(on.game.stack);
    }
};

// The note needs a moment before it takes an answer.
void rest(OnMap& on) {
    for (int n = 0; n < 40; ++n) {
        on.game.stack.tick();
    }
}

}  // namespace

TEST_CASE("orders of a mod: page, note, switches, questions, sign, in both languages (needs MOO2_LBX_DIR)",
          "[app][mods][script][orders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {steward()}, 52);
    REQUIRE(on.s.mod_scripts);
    REQUIRE(on.s.mod_scripts->size() == 1);
    Window window{.on = on};
    const mods::Mod& mod = *on.s.mod_scripts->at(0).mod;
    const auto start = on.s.save;
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        const std::string_view code = language == Language::german ? "de" : "en";
        for (const render::Size canvas : kSizes) {
            CAPTURE(canvas.w, code);
            const auto name = [&](std::string_view what) {
                return std::format("orders-{}-{}x{}-{}", what, canvas.w, canvas.h, code);
            };
            window.size = canvas;
            on.s.options.mod_orders.clear();
            on.s.options.mod_panels.clear();
            on.s.save = start;
            window.lay_out();
            // The list with both switches off, the question before the second one.
            on.s.game_menu();
            on.game.stack.request(app::open_game_scripts(on.s));
            REQUIRE(on.top() == "game-scripts");
            on.letter('5');
            CHECK(app::may_order(on.s, mod, OrderSwitch::press));
            // The question: a box that grows, in the usual letters, with NO as its first answer.
            for (const char answer : {'1', '2'}) {
                on.letter('6');
                REQUIRE(on.top() == "choice-box");
                const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(on.game.stack.top());
                CHECK(box->pages().size() == 1);  // all of it at once, at 640x480, too
                CHECK_FALSE(app::may_order(on.s, mod, OrderSwitch::my_turn));
                rest(on);
                window.picture_of_all(name("question-turn"));
                on.letter(answer);
                CHECK(app::may_order(on.s, mod, OrderSwitch::my_turn) == (answer == '2'));
            }
            REQUIRE(on.top() == "game-scripts");
            CHECK(app::may_order(on.s, mod, OrderSwitch::my_turn));
            window.picture_of_all(name("switches"));
            // Its page: a button by the keys, the note, the list, back.
            press(on.game.stack, ui::Key::enter);
            REQUIRE(on.top() == "mod-page");
            window.picture_of_all(name("page"));
            const auto before = on.s.save;
            window.type(ui::Key::tab);
            window.type(ui::Key::tab);
            window.picture_of_all(name("page-chosen"));
            window.type(ui::Key::enter);
            REQUIRE(on.top() == "mod-orders");
            CHECK(*on.s.save != *before);
            rest(on);
            window.picture_of_all(name("note"));
            on.letter('s');
            window.picture_of_all(name("note-list"));
            const auto* note = dynamic_cast<const ui::ModOrdersScreen*>(on.game.stack.top());
            REQUIRE(note != nullptr);
            for (const ui::ModOrdersNote::Line& line : note->note().lines) {
                INFO(line.text);
                CHECK(line.text.find('?') == std::string::npos);
                CHECK_FALSE(line.text.starts_with(": "));
            }
            on.letter('u');
            CHECK(*on.s.save == *before);
            window.picture_of_all(name("note-back"));
            press(on.game.stack, ui::Key::escape);
            REQUIRE(on.top() == "mod-page");
            // What binds asks first; NO leaves everything.
            window.type(ui::Key::tab);
            window.type(ui::Key::tab);
            window.type(ui::Key::tab);
            window.type(ui::Key::enter);
            REQUIRE(on.top() == "confirm-box");
            window.picture_of_all(name("question-scrap"));
            on.letter('n');
            CHECK(*on.s.save == *before);
            REQUIRE(on.top() == "mod-page");
            for (int n = 0; n < 4 && on.top() != "galaxy-map"; ++n) {
                press(on.game.stack, ui::Key::escape);
            }
            REQUIRE(on.top() == "galaxy-map");
            // The panel beside the map, and the sign: a mod may act by itself.
            app::switch_panel(on.s, mod, 0, true);
            window.lay_out();
            if (canvas.w == 640) {
                window.picture_of_all(name("sign"));
                if (!window.beside.panels().open()) {
                    REQUIRE(window.beside.next());
                }
            }
            window.picture_of_all(name("panel"));
            // An explorer has been stopped since the panel was filled: "fleet 1" can be another one, so nothing is
            // done.
            window.type(ui::Key::tab, true);
            on.s.scouts.push_back({.empire = static_cast<std::uint8_t>(on.s.viewer), .ship = 0});
            window.type(ui::Key::enter);
            CHECK(on.top() == "galaxy-map");
            on.s.scouts.clear();
            window.type(ui::Key::tab, true);
            window.type(ui::Key::enter);
            REQUIRE(on.top() == "mod-orders");
            rest(on);
            press(on.game.stack, ui::Key::escape);
            REQUIRE(on.top() == "galaxy-map");
        }
    }
}

TEST_CASE("orders of a mod: by itself when the map opens, and not one pixel without it (needs MOO2_LBX_DIR)",
          "[app][mods][script][orders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {steward()}, 52);
    Window window{.on = on};
    const mods::Mod& mod = *on.s.mod_scripts->at(0).mod;
    window.lay_out();
    const auto pixels = [&] {
        window.lay_out();
        ui::Surface surface;
        on.game.stack.draw(surface);
        const auto alone = surface.pixels();
        window.beside.draw_over_picture(surface);
        return std::ranges::equal(surface.pixels().pixels(), alone.pixels());
    };
    CHECK(pixels());  // off: no sign
    window.beside.act();
    CHECK(on.top() == "galaxy-map");
    app::switch_orders(on.s, mod, OrderSwitch::my_turn, true);
    CHECK_FALSE(pixels());
    window.beside.act();  // this turn was settled while it was off
    CHECK(on.top() == "galaxy-map");
    // The next turn: as if it had just begun.
    save::SaveFile later = *on.s.save;
    save::set_full_stardate(later, save::full_stardate(later) + 1);
    on.s.save = std::make_shared<const save::SaveFile>(std::move(later));
    const auto before = on.s.save;
    window.beside.act();
    REQUIRE(on.top() == "mod-orders");
    CHECK(*on.s.save != *before);
    rest(on);
    for (const Language language : {Language::english, Language::german}) {
        const auto orders = dynamic_cast<const ui::ModOrdersScreen*>(on.game.stack.top())->note();
        CHECK(orders.can_go_back);
        on.s.language = language;
        window.picture_of_all(std::format("orders-turn-note-{}", language == Language::german ? "de" : "en"));
    }
    window.beside.act();  // the note is open: nothing more
    on.letter('u');
    CHECK(*on.s.save == *before);
    press(on.game.stack, ui::Key::escape);
    window.beside.act();
    CHECK(on.top() == "galaxy-map");
    // The map has a window of the turn ready: no page opens with X, and no panel gives an order.
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(on.game.stack.top());
    REQUIRE(map != nullptr);
    map->set_start_prompt([](ui::GalaxyMapScreen& /*self*/) { return ui::Transition::stay(); });
    CHECK(on.s.window_comes());
    on.letter('x');
    CHECK(on.top() == "galaxy-map");
    map->set_start_prompt({});
    CHECK_FALSE(on.s.window_comes());
    // A click on the sign leads to the list with its switch.
    window.lay_out();
    const render::Point sign{ui::kModSign.x + 3, ui::kModSign.y + 8};
    CHECK(window.beside.covers(sign, sign));
    CHECK_FALSE(window.beside.tooltip(sign, sign).empty());
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = sign;
    CHECK(window.beside.mouse(e, sign, sign));
    CHECK(on.top() == "game-scripts");
}

// The menu hands on a copy of the settings as they were when it opened: what it does not show has to stay as it is now.
TEST_CASE("orders of a mod: a setting changed in the game menu leaves the switches alone (needs MOO2_LBX_DIR)",
          "[app][mods][script][orders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {steward()}, 5);
    on.s.program_mode = save::SidecarMode::classic;  // only the original's own menu has this page
    const ui::Transition opened = on.s.game_menu();
    auto* menu = dynamic_cast<ui::GameMenuScreen*>(opened.next.get());
    REQUIRE(menu != nullptr);
    on.s.options.mod_orders = "0123456789abcdef:press";
    on.s.options.mod_panels = "0123456789abcdef:map";
    for (int n = 0; n < 40; ++n) {
        (void)menu->tick();
    }
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = 'o';
    (void)menu->handle(e);
    REQUIRE(menu->state().page == ui::GameMenuPage::settings);
    const auto value = kGameOptionFields[0].field;
    const bool before = on.s.options.*value;
    e.key = ui::Key::function;
    e.number = 1;
    e.alt = true;
    (void)menu->handle(e);
    CHECK(on.s.options.*value == !before);
    CHECK(on.s.options.mod_orders == "0123456789abcdef:press");
    CHECK(on.s.options.mod_panels == "0123456789abcdef:map");
}

// The program itself, without a window on the screen: a mod works for a second by itself when the map opens. The sign
// stands once and the note comes; and somebody who closes the program while it stands does not wait for anything else.
TEST_CASE("orders of a mod: the sign of a long start of a turn, and the program closed below it (needs MOO2_LBX_DIR)",
          "[app][mods][script][orders][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-orders-run");
    fs::create_directories(root / "saves");
    PlayerConfig settings;
    {
        OnMap on(dir, {sample("test.taxes", "on('my_turn', function() act.tax(20) end)", R"(, "orders": ["my_turn"])")},
                 52);
        const mods::Mod& mod = *on.s.mod_scripts->at(0).mod;
        app::switch_orders(on.s, mod, app::OrderSwitch::my_turn, true);
        settings.comfort.game.mod_orders = on.s.options.mod_orders;
        settings.comfort.game.allowed_scripts = mods::script_mark(mod).substr(0, 32);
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
    std::ofstream(root / "openmoo2.ini", std::ios::binary) << format_config(settings);
    std::ofstream(root / "script.txt", std::ios::binary) << "at 40 key enter\nat 60 key escape\n";
    for (const bool closed : {false, true}) {
        CAPTURE(closed);
        bool asked = false;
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
        o.frames = 400;
        o.test_slow_turn = 900;
        std::vector<std::string> screens;
        o.test_picture = [&screens](const render::Rgba32Image& /*picture*/, std::string_view screen) {
            screens.emplace_back(screen);
        };
        o.test_session = [&](app::Session& session) {
            session.while_turn_runs = [&asked, closed, sign = session.while_turn_runs](const auto& until_it_stands) {
                sign(until_it_stands);
                constexpr std::uint32_t kClose = 2;  // the terminal the program was started from is closed
                if (closed && !asked) {
                    asked = platform::console_asks_to_end(kClose);
                }
            };
        };
        CHECK(app::run(o) == 0);
        CHECK(app::busy_signs_shown() == 1);
        if (asked) {  // Windows
            CHECK(screens.size() < 200);
        } else {
            CHECK(screens.size() >= 390);
            CHECK(std::ranges::find(screens, "mod-orders") != screens.end());
        }
    }
    std::error_code gone;
    fs::remove_all(root, gone);
}

// The longest notes there are, in each of the states its buttons lead to: no line of them is missing.
TEST_CASE(
    "orders of a mod: all words of the note are seen, also after STOP and a TAKE BACK that failed (#2847, needs "
    "MOO2_LBX_DIR)",
    "[app][mods][script][orders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, {steward()}, 52);
    REQUIRE(on.s.mod_scripts);
    Window window{.on = on};
    const mods::Mod& mod = *on.s.mod_scripts->at(0).mod;
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        const bool german = language == Language::german;
        for (const render::Size canvas : kSizes) {
            window.size = canvas;
            for (const bool by_itself : {true, false}) {
                app::ModOrders orders{.by_itself = by_itself, .given = 120, .spent = 123'456, .left = 1'234'567};
                orders.lines.resize(240, {.text = "a"});
                orders.warning =
                    by_itself ? (german ? "Zu viele Befehle hätten Schulden oder Hunger gebracht. Der Rest wurde nicht "
                                          "versucht."
                                        : "Too many orders would have brought debts or famine. The rest was not tried.")
                    : german  ? "Das führt in 1234 Spielzügen zu Schulden. Das führt zu einer Hungersnot."
                              : "This leads to debts in 1234 turns. This leads to famine.";
                orders.can_go_back = true;  // the game has another state than the note thinks: it cannot go back
                for (const bool stop_first : {true, false}) {
                    CAPTURE(german, canvas.w, by_itself, stop_first);
                    app::switch_orders(on.s, mod, by_itself ? OrderSwitch::my_turn : OrderSwitch::press, true);
                    window.lay_out();
                    auto note = app::orders_note(on.s, orders);
                    REQUIRE(note.has_value());
                    on.game.stack.request(std::move(*note));
                    settle(on.game.stack);
                    REQUIRE(on.top() == "mod-orders");
                    rest(on);
                    const auto* screen = dynamic_cast<const ui::ModOrdersScreen*>(on.game.stack.top());
                    const auto seen = [&](std::string_view state) {
                        window.picture_of_all(std::format("note-longest-{}-{}-{}x{}-{}{}", by_itself ? "turn" : "press",
                                                          state, canvas.w, canvas.h, german ? "de" : "en",
                                                          stop_first ? "" : "-2"));
                        INFO(state << ": " << screen->note().words);
                        CHECK(screen->left_out() == 0);
                        return screen->note().words;
                    };
                    (void)seen("first");
                    const auto stop = [&] {
                        const render::Rect b = screen->button(ui::ModOrdersButton::stop);
                        const render::Point p = screen->in_picture(render::Point{b.x + b.w / 2, b.y + b.h / 2});
                        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                            on.game.stack.handle({.type = type, .pos = p, .button = ui::MouseButton::left});
                        }
                        const std::string words = seen("stopped");
                        CHECK(words.ends_with(by_itself ? (german ? "Von selbst gibt er jetzt keine Befehle mehr."
                                                                  : "It gives no more orders by itself.")
                                              : german  ? "Seine Knöpfe geben jetzt keine Befehle mehr."
                                                        : "Its buttons give no more orders."));
                    };
                    const auto back = [&] {
                        on.letter('u');
                        CHECK(seen("kept").find(german ? "Das geht nicht mehr: " : "cannot be taken back any more") !=
                              std::string::npos);
                    };
                    if (stop_first) {
                        stop();
                        back();
                    } else {
                        back();
                        stop();
                    }
                    press(on.game.stack, ui::Key::escape);
                    REQUIRE(on.top() == "galaxy-map");
                }
            }
        }
    }
}

// The words of the note go through the wrapping of lines, which gives the signs of the fonts: an umlaut once came out
// as a question mark and took the letters behind it along. Each window must draw what a plain text in its place is.
TEST_CASE("orders of a mod: umlauts in every text of the note (needs MOO2_LBX_DIR)",
          "[app][mods][script][orders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Menu game(dir, save::SidecarMode::modern);
    const auto art = ui::load_metal_art(*game.session.assets);
    REQUIRE(art.has_value());
    const auto drawn = [&](const ui::ModOrdersNote& note, bool list, std::string_view plain, render::Point at) {
        ui::ModOrdersScreen screen(*art, note, Language::german, {});
        for (int n = 0; n < 40; ++n) {
            (void)screen.tick();
        }
        if (list) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = ui::Key::character;
            e.character = 's';
            (void)screen.handle(e);
            REQUIRE(screen.shows_list());
        }
        ui::Surface surface;
        surface.set_palette((*art)->palette);
        screen.draw(surface);
        if (!plain.empty()) {
            ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
            painter.text(ui::book_look::kText, at, plain);
        }
        return surface.pixels();
    };
    const auto same = [](const auto& a, const auto& b) { return std::ranges::equal(a.pixels(), b.pixels()); };
    for (const std::string_view text : {"1 war nicht möglich.", "Ä Ö Ü ä ö ü ß", "Zurück für Größe"}) {
        INFO(text);
        const render::Point words{ui::kModOrdersPanel.at.x + 38, ui::kModOrdersPanel.at.y + 75};
        CHECK(same(drawn({.words = std::string{text}}, false, {}, {}), drawn({}, false, text, words)));
        const render::Point first{ui::kModOrdersList.at.x + 38, ui::kModOrdersList.at.y + 75};
        CHECK(same(drawn({.lines = {{.text = std::string{text}, .given = true}}}, true, {}, {}),
                   drawn({.lines = {{.text = "", .given = true}}}, true, text, first)));
    }
}

TEST_CASE(
    "orders of a mod: with larger boxes the note is twice as large, and its buttons are hit there (#3042, needs "
    "MOO2_LBX_DIR)",
    "[app][mods][script][orders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    struct Small {  // other tests have the usual boxes again
        ~Small() { ui::set_access_look({}, Language::english); }
    } const small;
    for (const Language language : {Language::english, Language::german}) {
        ui::set_access_look({.large_boxes = true}, language);
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 960}}) {
            CAPTURE(canvas.w);
            Menu game(dir, save::SidecarMode::modern);
            const auto art = ui::load_metal_art(*game.session.assets);
            REQUIRE(art.has_value());
            game.stack.set_canvas(canvas);
            const bool de = language == Language::german;
            const ui::ModOrdersNote note{.whose = "Mod \"One\"",
                                         .when = de ? "Spielzug 1" : "Turn 1",
                                         .words = de ? "1 Befehl wurde gegeben." : "1 order was given.",
                                         .lines = {{.text = de ? "Steuersatz 30 %" : "tax rate 30%", .given = true}}};
            game.stack.push(std::make_unique<ui::ModOrdersScreen>(*art, note, language, ui::ModOrdersScreen::Hooks{}));
            settle(game.stack);
            picture(game.stack, canvas, std::format("note-large-{}-{}", canvas.w, de ? "de" : "en"));
            const auto* shown = dynamic_cast<const ui::ModOrdersScreen*>(game.stack.top());
            REQUIRE(shown != nullptr);
            const render::Rect b = shown->button(ui::ModOrdersButton::show);
            const render::Point middle = shown->in_picture(render::Point{b.x + b.w / 2, b.y + b.h / 2});
            // Where that is seen: twice as large in the middle of its place, when the picture has room for it.
            render::Rect box = ui::kModOrdersPanel.rect();
            const render::Point corner = shown->in_picture(render::Point{box.x, box.y});
            box.x = corner.x;
            box.y = corner.y;
            const auto zoom = ui::zoom_for(box, canvas);
            REQUIRE(zoom.has_value() == (canvas.w > 640));
            const render::Point seen = !zoom ? middle
                                             : render::Point{zoom->dest.x + (middle.x - box.x) * zoom->factor,
                                                             zoom->dest.y + (middle.y - box.y) * zoom->factor};
            if (zoom) {
                CHECK(std::abs(seen.y - middle.y) > b.h);  // a click that is not mapped back hits nothing
            }
            click(game.stack, seen);
            CHECK(shown->shows_list());
            picture(game.stack, canvas, std::format("note-large-list-{}-{}", canvas.w, de ? "de" : "en"));
        }
    }
}
