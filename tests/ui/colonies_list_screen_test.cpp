// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colonies list with synthetic data (no game data): the texts built from the string formats, the sort orders, the
// scroll position, the screen's input and the places of the pop icons. Data-gated comparison with captures of the
// original: colonies_list_data_test.cpp.
#include "openmoo2/ui/colonies_list_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <string_view>
#include <tuple>
#include <utility>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/colony_marks.hpp"
#include "openmoo2/ui/colony_sorts.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/list_map_box.hpp"
#include "openmoo2/ui/planet_note.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/pop_icons.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

constexpr const char* kSet0 =
    "\x1b"
    "0";
constexpr const char* kSet1 =
    "\x1b"
    "1";
constexpr const char* kSet2 =
    "\x1b"
    "2";

// Made-up texts: empty strings except the formats the list uses.
ui::ColoniesListTexts texts() {
    ui::ColoniesListTexts t;
    auto table = std::make_shared<formats::StringTable>();
    table->strings.assign(800, "");
    table->strings[0x0C] = "";
    table->strings[0x46] = "%s";
    table->strings[0x27] = "%s - %dt";
    table->strings[0x5C] = "%sAuto%s\n%s - %dt";
    table->strings[0x5D] = "%sAuto%s\n%s";
    table->strings[0x51] = "%s%s%s";
    table->strings[0x86] = "\n-Blocked";
    table->strings[0x4A] = "%s%s %s \n%sravity\nMineral %s\nPop (%d/%d)\n%s%+dk %s";
    table->strings[0x76] = "%sRes: %s%d";
    table->strings[0x6A] = "%sInc: %s%s%+d";
    table->strings[0x72] = "%sPop: %s%d";
    table->strings[0x67] = "%sFrt: %s%d";
    table->strings[0x66] = "%sFood: %s%+d";
    table->strings[0x75] = "%sRsr: %s%d";
    table->strings[0x21D] = "Trade";
    table->strings[0x142] = "Housing";
    table->strings[0x1BD] = "Refit";
    table->strings[683] = "Tiny";
    table->strings[719] = "Radiated";
    table->strings[687] = "Light G";
    table->strings[684] = "Poor";
    t.e = table;
    auto tech = std::make_shared<std::vector<std::string>>(400);
    (*tech)[295 + 1] = "Barracks";
    (*tech)[295 + 20] = "Dome";
    t.tech = tech;
    return t;
}

// A list row with a planet name and the item being built.
sim::ColoniesListRow row(std::uint16_t colony, std::string name, std::int16_t item = -2) {
    sim::ColoniesListRow r;
    r.colony = colony;
    r.planet_name = std::move(name);
    r.item = item;
    r.turns = 5;
    return r;
}

// The control codes of a string, as given.
std::string codes(std::string_view s) {
    return std::string{s};
}

}  // namespace

TEST_CASE("colonies list texts: queue item names come from the tech names, the E strings and the save",
          "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    CHECK(t.item_name(row(0, "A", 1)) == "Barracks");
    CHECK(t.item_name(row(0, "A", 20)) == "Dome");
    CHECK(t.item_name(row(0, "A", -2)) == "Trade");
    CHECK(t.item_name(row(0, "A", -3)) == "Housing");
    CHECK(t.item_name(row(0, "A", -1)).empty());
    sim::ColoniesListRow design = row(0, "A", -51);
    design.item_label = "Boat";
    CHECK(t.item_name(design) == "Boat");
    // A ship that is being refitted is named with the word for it (#273).
    design.item = -120;
    CHECK(t.item_name(design) == "Boat");
    design.refit = true;
    CHECK(t.item_name(design) == "Refit Boat");
    design.turns = 1;
    CHECK(ui::colonies_list_queue_text(t, design) == "Refit Boat - 1t");
    // The name of a mod for a support ship that is still built (#2769).
    ui::ColoniesListTexts own = t;
    own.queued.own.transport = "Bus";
    design.ship_kind = 2;
    CHECK(own.item_name(design) == "Refit Boat");
    design.refit = false;
    CHECK(own.item_name(design) == "Bus");
    CHECK(t.item_name(design) == "Boat");
    CHECK(own.item_name(row(0, "A", -11)) == "Bus");
}

TEST_CASE("colonies list texts: the queue text of a row", "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListRow r = row(0, "A", 1);
    CHECK(ui::colonies_list_queue_text(t, r) == "Barracks - 5t");
    r.turns = sim::kNoTurns;
    CHECK(ui::colonies_list_queue_text(t, r) == "Barracks");
    r.turns = 5;
    r.autobuild = true;
    CHECK(ui::colonies_list_queue_text(t, r) == codes(kSet1) + "Auto" + kSet0 + "\nBarracks - 5t");
    r.turns = sim::kNoTurns;
    CHECK(ui::colonies_list_queue_text(t, r) == codes(kSet1) + "Auto" + kSet0 + "\nBarracks");
    // an empty slot shows nothing, unless autobuild is on
    sim::ColoniesListRow empty = row(0, "A", sim::kNoQueueItem);
    CHECK(ui::colonies_list_queue_text(t, empty).empty());
    empty.autobuild = true;
    CHECK(ui::colonies_list_queue_text(t, empty) == codes(kSet1) + "Auto" + kSet0 + "\n");
}

TEST_CASE("colonies list: the Remake tells counts of 10000 and more and sorts a stalled colony last (#2205)",
          "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListView view;
    view.rows = {row(0, "a", 1), row(1, "b", 1), row(2, "c", 1), row(3, "d", 1)};
    const std::int16_t counts[] = {sim::kStalledTurns, 10001, 9999, 10000};
    for (std::size_t i = 0; i < view.rows.size(); ++i) {
        view.rows[i].turns = counts[i];
        view.rows[i].long_turns = true;
    }
    CHECK(ui::colonies_list_queue_text(t, view.rows[0]) == "Barracks");
    CHECK(ui::colonies_list_queue_text(t, view.rows[1]) == "Barracks - 10001t");
    CHECK(ui::colonies_list_queue_text(t, view.rows[3]) == "Barracks - 10000t");
    auto order = ui::colonies_list_order(view, t);
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::producing);
    CHECK(order == std::vector<std::size_t>{2, 3, 1, 0});
    view.rows[1].long_turns = false;  // the original shows 1 to 9999
    CHECK(ui::colonies_list_queue_text(t, view.rows[1]) == "Barracks");
}

TEST_CASE("colonies list texts: the name of a blockaded colony is red with a second line", "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListRow r = row(0, "Sol I");
    CHECK(ui::colonies_list_name_text(t, r) == "Sol I");
    r.blockaded = true;
    CHECK(ui::colonies_list_name_text(t, r) == codes(kSet2) + "Sol I\n-Blocked");
}

TEST_CASE("colonies list texts: the scan text and the empire readout", "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListRow r = row(0, "A");
    r.planet = {.size = 0, .climate = 1, .gravity = 0, .mineral = 0};
    r.population = 5;
    r.max_population = 12;
    r.growth = 73;
    CHECK(ui::colonies_list_scan_text(t, r) ==
          "Tiny Radiated \nLight Gravity\nMineral Poor\nPop (5/12)\n+73k " + codes(kSet0));
    r.growth = -3;
    CHECK(ui::colonies_list_scan_text(t, r) ==
          "Tiny Radiated \nLight Gravity\nMineral Poor\nPop (5/12)\n-3k " + codes(kSet0));  // not red

    const sim::EmpireReadout empire{
        .reserve = 62, .income = -4, .population = 8, .freighters = 0, .food = 0, .research = 9};
    const std::string text = ui::colonies_list_empire_text(t, empire);
    const std::string left =
        "\x1a"
        "0";
    const std::string right =
        "\x1a"
        "1";
    CHECK(text == left + "Res: " + right + "62\n" + left + "Inc: " + right + "-4\n" + left + "Pop: " + right + "8\n" +
                      left + "Frt: " + right + "0\n" + left + "Food: " + right + "+0\n" + left + "Rsr: " + right + "9");
}

TEST_CASE("colonies list sort: the name order is case blind, number columns descend, equal rows keep the order",
          "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListView view;
    view.rows = {row(0, "beta II"), row(1, "Alpha I"), row(2, "alpha I"), row(3, "Zed")};
    view.rows[0].population = 3;
    view.rows[1].population = 7;
    view.rows[2].population = 7;
    view.rows[3].population = 5;
    auto order = ui::colonies_list_order(view, t);
    // "Alpha I" and "alpha I" are equal when the case is ignored: slot order
    CHECK(order == std::vector<std::size_t>{1, 2, 0, 3});
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::population);
    CHECK(order == std::vector<std::size_t>{1, 2, 3, 0});
    // sorting again by a key where everything is equal keeps the order the last sort left (not the slot order)
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::food);
    CHECK(order == std::vector<std::size_t>{1, 2, 3, 0});
    view.rows[0].food = 9;
    view.rows[3].food = -1;
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::food);
    CHECK(order == std::vector<std::size_t>{0, 1, 2, 3});
    view.rows[2].industry = 4;
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::industry);
    CHECK(order == std::vector<std::size_t>{2, 0, 1, 3});
    view.rows[1].science = 2;
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::science);
    CHECK(order.front() == 1);
    view.rows[3].bc = 6;
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::bc);
    CHECK(order.front() == 3);
}

TEST_CASE("colonies list sort: producing orders by item kind, then name, then turns", "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListView view;
    view.rows = {row(0, "a", 1), row(1, "b", 1), row(2, "c", 20), row(3, "d", -2)};
    view.rows[0].item_sort_type = 30;
    view.rows[1].item_sort_type = 30;
    view.rows[2].item_sort_type = 40;
    view.rows[3].item_sort_type = -2;
    view.rows[0].turns = 9;
    view.rows[1].turns = 4;
    auto order = ui::colonies_list_order(view, t);
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::producing);
    // kind descending (40, 30, 30, -2); the two kind-30 rows have the same name: turns ascending
    CHECK(order == std::vector<std::size_t>{2, 1, 0, 3});
    // a different name decides before the turns, descending (strcmp)
    view.rows[1].item = 20;  // "Dome" against "Barracks"
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::producing);
    CHECK(order == std::vector<std::size_t>{2, 1, 0, 3});
}

TEST_CASE("colonies list: the list opens scrolled to its end", "[ui][colonies]") {
    ui::ColonyScroll scroll;  // at the end of the list
    CHECK(scroll.first(0, ui::kListRows) == 0);
    CHECK(scroll.first(9, ui::kListRows) == 0);
    CHECK(scroll.first(10, ui::kListRows) == 0);
    CHECK(scroll.first(13, ui::kListRows) == 3);
    // The box with six rows opens as far from the end as the list was left, and the other way round.
    scroll.keep(13, ui::kListRows, 1);
    CHECK(scroll.first(13, 6) == 5);
    scroll.keep(13, 6, 0);
    CHECK(scroll.first(13, ui::kListRows) == 0);
    CHECK(scroll.first(13, 6) == 4);
    CHECK(scroll.first(9, ui::kListRows) == 0);  // everything fits: back to the end
    CHECK(scroll.first(13, 6) == 7);
}

namespace {

// A one-colour picture.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// Made-up art of the screen.
std::shared_ptr<const ui::ColoniesListArt> test_art() {
    auto art = std::make_shared<ui::ColoniesListArt>();
    art->texts = texts();
    art->background = block(640, 480, 5);
    art->return_button = block(85, 26, 6);
    art->scroll_up = block(10, 20, 7);
    art->scroll_down = block(11, 22, 8);
    const std::int32_t widths[] = {50, 78, 42, 63, 66, 86, 36};
    for (std::size_t i = 0; i < ui::kSortCount; ++i) {
        art->sort_normal[i] = block(widths[i], 24, 9);
        art->sort_selected[i] = block(widths[i], 24, 10);
    }
    for (std::size_t i = 0; i < ui::kListRows; ++i) {
        art->buy[i] = block(19, 29, 11);
        art->buy_locked[i] = block(19, 29, 12);
    }
    for (std::size_t race = 0; race < 13; ++race) {
        for (std::size_t job = 0; job < 3; ++job) {
            art->race_icons[race * 13 + 2 * job + 1] = block(28, 28, static_cast<std::uint8_t>(40 + job));
        }
    }
    return art;
}

// More colonies than fit on one page.
sim::ColoniesListView twelve_colonies() {
    sim::ColoniesListView view;
    for (std::uint16_t i = 0; i < 12; ++i) {
        view.rows.push_back(
            row(static_cast<std::uint16_t>(100 + i), std::string(1, static_cast<char>('A' + i)) + " I"));
    }
    view.rows[11].population = 9;
    view.rows[11].view.pops = {{.race = 0, .job = 0}, {.race = 0, .job = 0}, {.race = 0, .job = 1}};
    return view;
}

// Key presses: a character, and a named key.
ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}
// Input events for the screen under test.
ui::InputEvent key_named(ui::Key k) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    return e;
}
// Mouse events of the screen.
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    return e;
}

}  // namespace

TEST_CASE("colonies list screen: opens scrolled to the end with the first colony selected", "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    openmoo2::test::walk_held(screen);
    CHECK(screen.state().first == 2);
    CHECK(screen.state().sort == ui::ColoniesSort::name);
    CHECK(screen.state().selected == 100);
}

TEST_CASE("colonies list screen: sort hotkeys re-sort the current order and scroll to the top", "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    CHECK(screen.handle(key('p')).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().sort == ui::ColoniesSort::population);
    CHECK(screen.state().first == 0);
    CHECK(screen.state().order.front() == 11);  // the colony with 9 pop
    screen.handle(key('r'));
    CHECK(screen.state().sort == ui::ColoniesSort::producing);
    screen.handle(key('n'));
    CHECK(screen.state().sort == ui::ColoniesSort::name);
    CHECK(screen.state().order.front() == 0);
}

TEST_CASE("colonies list screen: the chosen order stays for the next opening and is made anew on the way back (#235)",
          "[ui][colonies]") {
    const auto scroll = std::make_shared<ui::ColonyScroll>();
    ui::ColoniesListScreen first(twelve_colonies(), test_art(), nullptr);
    first.share_scroll(scroll);
    first.handle(key('p'));
    ui::ColoniesListScreen second(twelve_colonies(), test_art(), [](std::uint16_t) { return ui::Transition::stay(); });
    second.share_scroll(scroll);
    CHECK(second.state().sort == ui::ColoniesSort::population);
    CHECK(second.state().order.front() == 11);
    CHECK(second.state().selected == second.view().rows[11].colony);

    // The biggest colony lost its people while another screen stood over the list.
    auto changed = twelve_colonies();
    changed.rows[11].population = 0;
    ui::ColoniesListScreen third(
        twelve_colonies(), test_art(), [](std::uint16_t) { return ui::Transition::stay(); }, nullptr,
        [&] { return ui::ColoniesListScreen::Update{.view = changed, .art = test_art()}; });
    third.share_scroll(scroll);
    third.tick();
    CHECK(third.state().order.front() == 11);
    third.handle(mouse(ui::InputEvent::Type::mouse_down, 40, 50));
    third.handle(mouse(ui::InputEvent::Type::mouse_up, 40, 50));
    third.tick();
    CHECK(third.state().order.front() != 11);
}

TEST_CASE("colonies list screen: the scroll keys stop at both ends", "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    screen.handle(key_named(ui::Key::up));
    screen.handle(key_named(ui::Key::up));
    screen.handle(key_named(ui::Key::up));
    CHECK(screen.state().first == 0);
    screen.handle(key_named(ui::Key::down));
    CHECK(screen.state().first == 1);
    screen.handle(key_named(ui::Key::page_down));
    CHECK(screen.state().first == 2);  // twelve colonies show ten rows: the end is row 2
    screen.handle(key_named(ui::Key::page_up));
    CHECK(screen.state().first == 0);
}

TEST_CASE("colonies list screen: hovering a row selects its colony, a click on its name opens it", "[ui][colonies]") {
    std::uint16_t opened = 0xFFFF;
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), [&](std::uint16_t colony) {
        opened = colony;
        return ui::Transition::stay();
    });
    // first = 2: row 0 shows the third colony (slot 102)
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 300, 40));
    CHECK(screen.state().selected == 102);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 300, 66 + 31));  // row 2
    CHECK(screen.state().selected == 104);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 330, 10));  // outside the rows: unchanged
    CHECK(screen.state().selected == 104);
    // a click on the queue text or between the columns opens nothing; the name does
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 520, 40));
    CHECK(opened == 0xFFFF);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 50, 40));
    CHECK(opened == 102);
}

// Seen in the original (2026-12-29): in a job column the line of pixels between two rows belongs to the lower one.
TEST_CASE("colonies list screen: the line between two rows is the lower one's in a job column (#2424)",
          "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    const ui::ColoniesListLayout& layout = screen.layout();
    for (std::size_t row = 1; row < 10; ++row) {
        const std::int32_t line = ui::kListFieldTop - 1 + ui::kListRowPitch * static_cast<std::int32_t>(row);
        CAPTURE(row, line);
        for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
            const std::int32_t x = layout.pop_x[job] + 40;
            CHECK(ui::list_row_at({x, line}, layout) == row);
            CHECK(ui::list_row_at({x, line - 1}, layout) == row - 1);
            CHECK(ui::list_job_field(row, job, layout).contains({x, line}));
            screen.handle(mouse(ui::InputEvent::Type::mouse_move, x, line));
            CHECK(screen.state().selected == static_cast<std::int32_t>(102 + row));
        }
        for (const std::int32_t x : {50, 550}) {  // the name and the build item
            CHECK(ui::list_row_at({x, line}, layout) == row - 1);
            CHECK(ui::list_row_at({x, line + 1}, layout) == row);
            screen.handle(mouse(ui::InputEvent::Type::mouse_move, x, line));
            CHECK(screen.state().selected == static_cast<std::int32_t>(101 + row));
        }
    }
    CHECK_FALSE(ui::list_row_at({50, ui::kListFieldTop - 1}, layout).has_value());
}

// The table of the click fields read in the running original (2026-12-29): BUY's begin at the buttons, whether a row
// has one or not; between the columns there is nothing.
TEST_CASE("colonies list screen: Classic's fields of BUY and the gaps between the columns (#2424)", "[ui][colonies]") {
    const auto pointed = [](bool classic, std::int32_t x, std::int32_t y) {
        ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
        screen.set_original(classic);
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, 50, 45));  // row 0
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, x, y));
        return screen.state().selected;
    };
    constexpr std::int32_t kBuy = ui::kListBuyX + 5;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        for (std::size_t row = 1; row < ui::kListRows; ++row) {
            CAPTURE(row);
            CHECK(ui::list_row_at({kBuy, ui::kListBuyY[row]}, {}) == row);
            CHECK(ui::list_row_at({kBuy, ui::kListBuyY[row] - 1}, {}) == row - 1);
            CHECK(pointed(classic, kBuy, ui::kListBuyY[row]) == static_cast<std::int32_t>(102 + row));
        }
        CHECK(pointed(classic, 235, 100) == (classic ? 102 : 104));  // between farmers and workers
        CHECK(pointed(classic, kBuy, 400) == 102);                   // below the last row
    }
}

TEST_CASE("colonies list screen: RETURN and Escape leave, the sort buttons and arrows are clickable",
          "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    CHECK(screen.handle(key_named(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(mouse(ui::InputEvent::Type::mouse_down, 540, 450)).kind == ui::Transition::Kind::pop);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 150, 452));  // the population button
    CHECK(screen.state().sort == ui::ColoniesSort::population);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 624, 326));  // scroll down
    CHECK(screen.state().first == 1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 624, 25));  // scroll up
    CHECK(screen.state().first == 0);
}

TEST_CASE("colonies list screen: pop icons are drawn per job column at the original's places", "[ui][colonies]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    art->background = nullptr;
    sim::ColoniesListView view = twelve_colonies();
    ui::ColoniesListScreen screen(view, art, nullptr);
    ui::Surface surface;
    ui::ColoniesListState state = screen.state();
    state.first = 11;  // the last colony is the first visible row (its two farmers and one worker)
    ui::draw_colonies_list(surface, *art, view, state);
    const auto& fb = surface.pixels();
    // first row y = 38; farmers from x = 101 with pitch 30, workers from x = 236
    CHECK(fb.at({101, 38}) == 40);
    CHECK(fb.at({131, 38}) == 40);
    CHECK(fb.at({236, 38}) == 41);
    CHECK(fb.at({378, 38}) == 0);       // no scientist
    CHECK(fb.at({101, 38 + 31}) == 0);  // no second row (only one colony left)
}

TEST_CASE("colonies list screen: many pops are squeezed into their column", "[ui][colonies]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    art->background = nullptr;
    sim::ColoniesListView view;
    view.rows.push_back(row(5, "A I"));
    for (int i = 0; i < 4; ++i) {
        view.rows[0].view.pops.push_back({.race = 0, .job = 0});
    }
    ui::ColoniesListScreen screen(view, art, nullptr);
    ui::Surface surface;
    ui::draw_colonies_list(surface, *art, view, screen.state());
    // 4 icons in a column 236 - 10 - 101 - 10 = 115 wide: pitch 28 (verified against a capture)
    CHECK(surface.pixels().at({101 + 28 * 3, 38}) == 40);
    CHECK(surface.pixels().at({213, 38}) == 0);  // a pitch of 30 would put the fourth icon here
}

TEST_CASE("colonies list screen: BUY buttons show their state", "[ui][colonies]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    art->background = nullptr;
    sim::ColoniesListView view;
    view.rows.push_back(row(5, "A I"));
    view.rows.push_back(row(6, "B I"));
    view.rows[0].buyable = true;
    view.rows[1].bought = true;
    ui::ColoniesListScreen screen(view, art, nullptr);
    ui::Surface surface;
    ui::draw_colonies_list(surface, *art, view, screen.state());
    CHECK(surface.pixels().at({599, 35}) == 11);  // BUY frame 0
    CHECK(surface.pixels().at({599, 65}) == 12);  // locked frame
}

TEST_CASE("colonies list screen: the scroll thumb follows the first row", "[ui][colonies]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    art->background = nullptr;
    const sim::ColoniesListView view = twelve_colonies();
    ui::ColoniesListScreen screen(view, art, nullptr);
    ui::Surface surface;
    ui::ColoniesListState state = screen.state();
    state.first = 0;
    ui::draw_colonies_list(surface, *art, view, state);
    // 12 colonies, first 0: from y 40 to 10 * 271 / 12 + 40 = 265
    CHECK(surface.pixels().at({623, 100}) == 0xE5);
    CHECK(surface.pixels().at({621, 100}) == 0xE6);
    CHECK(surface.pixels().at({626, 100}) == 0xE4);
    CHECK(surface.pixels().at({623, 265}) == 0xE4);
    CHECK(surface.pixels().at({623, 270}) == 0);
    // fewer than ten colonies: no thumb
    sim::ColoniesListView few;
    few.rows.push_back(row(1, "A I"));
    ui::ColoniesListScreen small(few, art, nullptr);
    ui::Surface other;
    ui::draw_colonies_list(other, *art, few, small.state());
    CHECK(other.pixels().at({623, 100}) == 0);
}

TEST_CASE("colonies list screen: the scroll bar is clicked and dragged (#275)", "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    CHECK(screen.state().first == 2);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 623, 100));
    CHECK(screen.state().first == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 623, 280));  // (311 - 280) * 12 / 271 = 1 row below
    CHECK(screen.state().first == 1);
    const std::int32_t selected = screen.state().selected;
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 60, 45));
    CHECK(screen.state().first == 1);
    CHECK(screen.state().selected == selected);  // the rows do not react to a held bar
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 623, 311));
    CHECK(screen.state().first == 2);
    screen.handle(mouse(ui::InputEvent::Type::mouse_up, 623, 311));
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 623, 100));
    CHECK(screen.state().first == 2);
}

TEST_CASE("colonies list overlay: the growth line joins population, maximum and growth (#170)",
          "[ui][colonies][overlay]") {
    sim::ColoniesListRow r = row(0, "A");
    r.population = 5;
    r.max_population = 12;
    r.growth = 73;
    CHECK(ui::colonies_list_growth_text(r) == "5/12 +73k");
    r.growth = -3;
    CHECK(ui::colonies_list_growth_text(r) == "5/12 -3k");
    r.growth = 0;
    CHECK(ui::colonies_list_growth_text(r) == "5/12 +0k");
}

TEST_CASE("colonies list screen: the wheel scrolls by rows and selects the row under the pointer (#234)",
          "[ui][colonies][comforts]") {
    const sim::ColoniesListView view = twelve_colonies();
    ui::ColoniesListScreen screen(view, test_art(), nullptr);
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.pos = {20, 40};  // the first visible row
    wheel.wheel = 1;
    screen.handle(wheel);
    CHECK(screen.state().first == 1);
    CHECK(screen.state().selected == static_cast<std::int32_t>(view.rows[screen.state().order[1]].colony));
    wheel.wheel = 50;
    screen.handle(wheel);
    CHECK(screen.state().first == 0);
    wheel.wheel = -50;
    screen.handle(wheel);
    CHECK(screen.state().first == 2);
}

namespace {

// Input events for the screen under test.
ui::InputEvent right_click(std::int32_t x, std::int32_t y) {
    ui::InputEvent e = mouse(ui::InputEvent::Type::mouse_down, x, y);
    e.button = ui::MouseButton::right;
    return e;
}

// Twelve colonies whose third visible row (slot 104) has three farmers, a conquered one and a worker.
sim::ColoniesListView colonies_with_people() {
    sim::ColoniesListView view = twelve_colonies();
    view.rows[4].view.pops = {{.race = 0, .job = 0},
                              {.race = 0, .job = 0},
                              {.race = 0, .job = 1},
                              {.race = 0, .job = 0, .conquered = true},
                              {.race = 0, .job = 0}};
    return view;
}

}  // namespace

// Seen in the original (2026-12-29): a click on the line between two rows takes the colonist of the lower one.
TEST_CASE("colonies list screen: a click on the line between two rows picks up the colonist below (#2424)",
          "[ui][colonies]") {
    constexpr std::size_t kRow = 2;  // colony 104, the one with people
    for (const std::uint8_t job : {std::uint8_t{0}, std::uint8_t{1}}) {
        CAPTURE(job);
        const auto art = test_art();
        ui::ColoniesListScreen screen(colonies_with_people(), art, nullptr);
        screen.set_colonist_handlers({.pick_up = [&](ui::CarriedColonists) {
            return std::optional{ui::ColoniesListScreen::Update{.view = colonies_with_people(), .art = art}};
        }});
        const std::int32_t line = ui::kListFieldTop - 1 + ui::kListRowPitch * static_cast<std::int32_t>(kRow);
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, screen.layout().pop_x[job] + 5, line));
        REQUIRE(screen.state().carried.has_value());
        CHECK(screen.state().carried->colony == 104);
    }
}

TEST_CASE("colonies list screen: every visible row reacts, also after scrolling and sorting (#251)", "[ui][colonies]") {
    std::vector<std::uint16_t> opened;
    std::vector<std::uint16_t> built;
    std::vector<std::uint16_t> bought;
    ui::ColoniesListScreen screen(
        twelve_colonies(), test_art(),
        [&](std::uint16_t c) {
            opened.push_back(c);
            return ui::Transition::stay();
        },
        [&](std::uint16_t c) {
            bought.push_back(c);
            return ui::Transition::stay();
        },
        {},
        [&](std::uint16_t c) {
            built.push_back(c);
            return ui::Transition::stay();
        });
    const auto click_all = [&] {
        opened.clear();
        built.clear();
        bought.clear();
        for (std::int32_t r = 0; r < 10; ++r) {
            screen.handle(mouse(ui::InputEvent::Type::mouse_down, 50, 50 + 31 * r));
            screen.handle(mouse(ui::InputEvent::Type::mouse_down, 550, 50 + 31 * r));
            screen.handle(mouse(ui::InputEvent::Type::mouse_down, 605, 45 + 31 * r));
        }
    };
    click_all();  // opened at the end: the colonies 3 to 12
    CHECK(opened == std::vector<std::uint16_t>{102, 103, 104, 105, 106, 107, 108, 109, 110, 111});
    CHECK(built == opened);
    CHECK(bought == opened);
    screen.handle(key('p'));  // by population: the last colony first, from the top
    click_all();
    CHECK(opened == std::vector<std::uint16_t>{111, 100, 101, 102, 103, 104, 105, 106, 107, 108});
    CHECK(built == opened);
    screen.handle(key('-'));  // one row down
    click_all();
    CHECK(opened.front() == 100);
    CHECK(opened.back() == 109);
    screen.handle(key('+'));
    CHECK(screen.state().first == 0);
}

TEST_CASE("colonies list screen: colonists are picked up in a job cell and put down in another one (#251)",
          "[ui][colonies]") {
    struct Drop {
        ui::CarriedColonists carried;
        std::uint16_t to = 0;
        std::int8_t job = 0;
        bool operator==(const Drop&) const = default;
    };
    std::vector<Drop> drops;
    std::optional<ui::CarriedColonists> left;
    std::size_t noticed = 0;
    std::vector<ui::CarriedColonists> back;
    const auto art = test_art();
    ui::ColoniesListScreen screen(colonies_with_people(), art, [](std::uint16_t) { return ui::Transition::pop(); });
    screen.set_colonist_handlers(
        {.pick_up = [&](ui::CarriedColonists c) -> std::optional<ui::ColoniesListScreen::Update> {
             sim::ColoniesListView view = colonies_with_people();
             auto& pops = view.rows[c.colony - 100U].view.pops;
             for (const std::uint8_t k : ui::pops_picked_up(pops, c.pop)) {
                 pops[k].employed = false;
             }
             return ui::ColoniesListScreen::Update{.view = std::move(view), .art = art};
         },
         .drop =
             [&](ui::CarriedColonists c, std::uint16_t to, std::int8_t job,
                 const ui::ColoniesListScreen::ColonistHandlers::Done& done, const auto&) {
                 drops.push_back({c, to, job});
                 done(left);
                 return ui::Transition::stay();
             },
         .notice =
             [&](std::size_t number) {
                 noticed = number;
                 return ui::Transition::stay();
             },
         .leave = [&](ui::CarriedColonists c) { back.push_back(c); }});
    // Row 2 = colony 104: its second farmer, the one under the pointer and the identical ones after it.
    CHECK(screen.pointer_cursor({135, 110}) == ui::kPointerNormal);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));
    REQUIRE(screen.state().carried);
    CHECK(*screen.state().carried == ui::CarriedColonists{.colony = 104, .pop = 1});
    CHECK(screen.pointer_cursor({135, 110}) == ui::kPointerNone);
    // A drop on the workers of the same colony.
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 300, 110));
    REQUIRE(drops.size() == 1);
    CHECK(drops[0] == Drop{{.colony = 104, .pop = 1}, 104, 1});
    CHECK_FALSE(screen.state().carried);
    // Again, to the scientists of another row; one colonist stays in hand.
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 105, 110));
    CHECK(*screen.state().carried == ui::CarriedColonists{.colony = 104, .pop = 0});
    left = ui::CarriedColonists{.colony = 104, .pop = 0};
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 400, 50));
    CHECK(drops[1] == Drop{{.colony = 104, .pop = 0}, 102, 2});
    CHECK(screen.state().carried == left);
    // A click on a name sends them there with their job instead of opening the colony.
    left.reset();
    CHECK(screen.handle(mouse(ui::InputEvent::Type::mouse_down, 50, 50 + 31 * 5)).kind == ui::Transition::Kind::stay);
    CHECK(drops[2] == Drop{{.colony = 104, .pop = 0}, 107, sim::kKeepJob});
    CHECK_FALSE(screen.state().carried);
    // An empty job cell gives nothing to pick up.
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 400, 110));
    CHECK_FALSE(screen.state().carried);
    CHECK(noticed == 0);
    // Escape with nobody in hand tells nothing, with colonists in hand it tells who was put back (#235).
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
    CHECK(back.empty());
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
    REQUIRE(back.size() == 1);
    CHECK(back[0] == ui::CarriedColonists{.colony = 104, .pop = 1});
}

TEST_CASE("colonies list screen: Classic opens with the first line in sight lit, or the one under the pointer (#1754)",
          "[ui][colonies][classic]") {
    const auto scroll = std::make_shared<ui::ColonyScroll>();
    const auto opened = [&scroll](bool classic) {
        auto list = std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(),
                                                             [](std::uint16_t) { return ui::Transition::stay(); });
        list->set_original(classic);
        list->share_scroll(scroll);
        return list;
    };
    // The third line is opened (colony 104) and closed again; the pointer rests on no line.
    const auto visit = [](ui::ColoniesListScreen& list, render::Point pointer) {
        list.handle(mouse(ui::InputEvent::Type::mouse_down, 50, 50 + 2 * 31));
        list.look_back(pointer);
        list.tick();
        return list.state().selected;
    };
    auto classic = opened(true);
    CHECK(classic->state().selected == 100);  // the first time the first of all, which is not in sight
    CHECK(classic->state().first == 2);
    CHECK(visit(*classic, {600, 400}) == 102);
    CHECK(visit(*classic, {50, 50 + 4 * 31}) == 106);
    CHECK(opened(true)->state().selected == 102);  // and when it opens the next time
    for (const bool original : {true, false}) {    // with the pointer resting on the fifth line since the map
        auto list = opened(original);
        const std::int32_t before = list->state().selected;
        list->first_look({50, 50 + 4 * 31});
        CHECK(list->state().selected == (original ? 106 : before));
    }
    // The other list was left further down: its line does not fit here, so the first of all is lit.
    scroll->top = 6;
    CHECK(opened(true)->state().selected == 100);
    // The Remake keeps the colony that was visited.
    auto remake = opened(false);
    CHECK(remake->state().selected == 100);
    CHECK(visit(*remake, {600, 400}) == 104);
    CHECK(visit(*remake, {50, 50 + 4 * 31}) == 104);
}

TEST_CASE("colonies list screen: under the box of a departure Classic keeps the empire's figures of before (#1755)",
          "[ui][colonies][classic]") {
    const auto art = test_art();
    const auto with_income = [](std::int16_t income) {
        sim::ColoniesListView view = colonies_with_people();
        view.empire.income = income;
        return view;
    };
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        bool sent = false;
        ui::ColoniesListScreen screen(with_income(-18), art, nullptr, nullptr,
                                      [&]() -> std::optional<ui::ColoniesListScreen::Update> {
                                          if (!std::exchange(sent, false)) {
                                              return std::nullopt;
                                          }
                                          return ui::ColoniesListScreen::Update{.view = with_income(-19), .art = art};
                                      });
        screen.set_original(classic);
        screen.set_colonist_handlers(
            {.pick_up = [&](ui::CarriedColonists) { return ui::ColoniesListScreen::Update{with_income(-18), art}; },
             .drop =
                 [&](ui::CarriedColonists, std::uint16_t, std::int8_t,
                     const ui::ColoniesListScreen::ColonistHandlers::Done& done, const auto&) {
                     sent = true;
                     done(std::nullopt);
                     return ui::Transition::push(
                         std::make_unique<ui::ColoniesListScreen>(with_income(0), art, nullptr));
                 }});
        ui::Surface surface;
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));  // colony 104
        REQUIRE(screen.state().carried);
        CHECK(screen.handle(mouse(ui::InputEvent::Type::mouse_down, 400, 50)).kind == ui::Transition::Kind::push);
        CHECK_FALSE(screen.state().carried);
        screen.draw(surface);
        CHECK(screen.view().empire.income == (classic ? -18 : -19));
        screen.tick();  // the box is closed
        CHECK(screen.view().empire.income == -19);
        // On the own colony the figures are new at once.
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));
        REQUIRE(screen.state().carried);
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 300, 110));
        CHECK(screen.view().empire.income == -19);
    }
}

TEST_CASE("colonies list screen: after a box Classic's colonists in hand are at the pointer at once (#1755)",
          "[ui][colonies][classic]") {
    const auto art = test_art();
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ColoniesListScreen screen(colonies_with_people(), art, nullptr);
        screen.set_original(classic);
        screen.set_colonist_handlers({.pick_up = [&](ui::CarriedColonists) {
            return ui::ColoniesListScreen::Update{colonies_with_people(), art};
        }});
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));
        REQUIRE(screen.state().carried);
        screen.look_back({300, 200});  // a box over the list is gone, the mouse has not moved since
        CHECK(screen.state().pointer == (classic ? render::Point{300, 200} : render::Point{135, 110}));
    }
}

TEST_CASE("colonies list screen: no refusal of a journey shows the colonists in hand (#2126)", "[ui][colonies]") {
    // Stands for a box by its name; the list asks for nothing else.
    struct Named final : ui::Screen {
        explicit Named(std::string_view n) : called(n) {}
        [[nodiscard]] std::string_view name() const noexcept override { return called; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::pop(); }
        void draw(ui::Surface&) override {}
        std::string_view called;
    };
    using Box = ui::ColoniesListState::Box;
    std::string_view opens;
    std::function<void()> refused;
    const auto art = test_art();
    ui::ColoniesListScreen screen(colonies_with_people(), art, nullptr);
    screen.set_colonist_handlers(
        {.pick_up = [&](ui::CarriedColonists) -> std::optional<ui::ColoniesListScreen::Update> {
             return ui::ColoniesListScreen::Update{.view = colonies_with_people(), .art = art};
         },
         .drop =
             [&](ui::CarriedColonists, std::uint16_t, std::int8_t, const auto&,
                 const ui::ColoniesListScreen::ColonistHandlers::Told& told) {
                 refused = told;
                 return ui::Transition::push(std::make_unique<Named>(opens));
             }});
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));
    REQUIRE(screen.state().carried);
    // A question over a job cell of another colony leaves them where they were put down ...
    opens = "confirm-box";
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 400, 50));
    CHECK(screen.state().box == Box::question);
    // ... until a refusal follows its YES.
    refused();
    CHECK(screen.state().box == Box::message);
    // The notice without a reason (an event holds the star or the colony).
    opens = "notice-box";
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 400, 50));
    CHECK(screen.state().box == Box::message);
    screen.tick();  // the notice is closed: they are in hand again
    CHECK(screen.state().box == Box::none);
    // The notice about a job of their own colony is no journey.
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 300, 110));
    CHECK(screen.state().box == Box::none);
}

TEST_CASE("colonies list screen: under a question Classic's lines lie over the colonists in hand (#2126)",
          "[ui][colonies][classic]") {
    struct Question final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "confirm-box"; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::pop(); }
        void draw(ui::Surface&) override {}
    };
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    art->carry_cursor = block(5, 5, 50);  // the arrow of the hand
    sim::ColoniesListView all = colonies_with_people();
    for (sim::ColoniesListRow& line : all.rows) {
        if (line.colony != 104) {
            line.view.pops = {{.race = 0, .job = 1}};
        }
    }
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ColoniesListScreen screen(all, art, nullptr);
        screen.set_original(classic);
        screen.set_colonist_handlers(
            {.pick_up = [&](ui::CarriedColonists c) -> std::optional<ui::ColoniesListScreen::Update> {
                 sim::ColoniesListView view = all;
                 view.rows[4].view.pops[c.pop].employed = false;
                 return ui::ColoniesListScreen::Update{.view = std::move(view), .art = art};
             },
             .drop = [](ui::CarriedColonists, std::uint16_t, std::int8_t, const auto&,
                        const auto&) { return ui::Transition::push(std::make_unique<Question>()); }});
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 135, 110));
        REQUIRE(screen.state().carried);
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, 240, 50));
        ui::Surface surface;
        screen.draw(surface);
        CHECK(surface.pixels().at({255, 50}) == 40);  // in hand he is over the worker of the line
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 240, 50));
        REQUIRE(screen.state().box == ui::ColoniesListState::Box::question);
        screen.draw(surface);
        CHECK(surface.pixels().at({255, 50}) == (classic ? 41 : 40));
        CHECK(surface.pixels().at({270, 50}) == 40);  // beside the worker he stays visible
        // Put down on a free place of the cell: Classic shows him with the arrow, the Remake without.
        screen.look_back({300, 50});
        screen.tick();
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, 300, 50));
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 300, 50));
        REQUIRE(screen.state().box == ui::ColoniesListState::Box::question);
        screen.draw(surface);
        CHECK(surface.pixels().at({310, 50}) == 40);
        CHECK((surface.pixels().at({302, 52}) == 50) == classic);
    }
}

TEST_CASE("colonies list screen: the help of every place; the Remake keeps the names for the planet (#251, #258)",
          "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    const auto record = [&screen](std::int32_t x, std::int32_t y) { return screen.help().record_at({x, y}); };
    CHECK(record(50, 50) == std::size_t{515});
    CHECK(record(300, 200) == std::size_t{517});
    CHECK(record(570, 458) == std::size_t{500});
    CHECK(record(150, 460) == std::size_t{528});
    CHECK(record(30, 470) == std::size_t{513});  // beside everything: the whole screen
    screen.set_hidden_features(true);
    CHECK_FALSE(record(50, 50));
    CHECK(record(300, 200) == std::size_t{517});
}

TEST_CASE("colonies list screen: in the Remake a right click on a name shows the planet until the next click (#251)",
          "[ui][colonies]") {
    int opened = 0;
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), [&](std::uint16_t) {
        ++opened;
        return ui::Transition::stay();
    });
    screen.handle(right_click(50, 50 + 31 * 3));
    CHECK_FALSE(screen.state().summary);  // Classic, as the original
    screen.set_hidden_features(true);
    screen.handle(right_click(50, 50 + 31 * 3));
    CHECK(screen.state().summary);
    CHECK(screen.state().selected == 105);
    // the net figures of the overlay do not print over the summary
    ui::Surface plain;
    screen.draw(plain);
    OverlaySettings overlays;
    overlays.list_net = true;
    screen.set_overlays(&overlays);
    ui::Surface with_overlay;
    screen.draw(with_overlay);
    bool same = true;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            same = same && plain.pixels().at({x, y}) == with_overlay.pixels().at({x, y});
        }
    }
    CHECK(same);
    screen.set_overlays(nullptr);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 50, 50));
    CHECK(screen.state().selected == 105);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 50, 50));
    CHECK_FALSE(screen.state().summary);
    CHECK(opened == 0);
    screen.handle(right_click(300, 50));  // a job cell
    CHECK_FALSE(screen.state().summary);
}

TEST_CASE("colonies list screen: a right click on the open planet summary closes it and opens no help (#1325)",
          "[ui][colonies][help]") {
    ui::ScreenStack stack;
    auto owned = std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(), nullptr);
    const ui::ColoniesListScreen& screen = *owned;
    owned->set_hidden_features(true);
    stack.push(std::move(owned));
    std::vector<std::size_t> opened;
    stack.set_help_opener([&opened](std::size_t record, ui::HelpLook) -> std::unique_ptr<ui::Screen> {
        opened.push_back(record);
        return nullptr;
    });
    stack.handle(right_click(50, 50));
    REQUIRE(screen.state().summary);
    stack.handle(right_click(300, 200));  // over a column that has a help text
    CHECK_FALSE(screen.state().summary);
    CHECK(opened.empty());
    stack.handle(right_click(300, 200));
    CHECK(opened == std::vector<std::size_t>{517});
}

TEST_CASE("colonies list screen: in the Remake the stars of the small map select and scroll (#251)", "[ui][colonies]") {
    sim::ColoniesListView view = twelve_colonies();
    view.map_scale = 10;
    view.stars = {{.name = "A", .x = 100, .y = 100, .picture = 0, .colony = 101},
                  {.name = "B", .x = 300, .y = 200, .picture = 8, .colony = sim::kMapStarKeepsColony}};
    ui::ColoniesListScreen screen(view, test_art(), nullptr);
    const render::Rect a = ui::list_map_star_field(view, 0);
    const render::Rect b = ui::list_map_star_field(view, 1);
    CHECK(ui::kListMapBox.contains(ui::list_map_star_at(view, 0)));
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, a.x, a.y));
    CHECK(screen.state().selected == 100);  // Classic: they do nothing, as in the original
    screen.set_hidden_features(true);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, a.x, a.y));
    CHECK(screen.state().selected == 101);
    CHECK(screen.state().scanned_star == 0);
    CHECK(screen.state().first == 2);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, b.x + 4, b.y + 4));
    CHECK(screen.state().selected == 101);
    CHECK(screen.state().scanned_star == 1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, a.x + 2, a.y + 2));
    CHECK(screen.state().first == 1);  // colony 101 is the first visible row
}

TEST_CASE("pop icons: the order of a row and the colonist under the pointer (#251)", "[ui][colonies]") {
    const std::vector<sim::PopSight> pops = {{.race = 3, .job = 0, .conquered = true, .empire = 3},
                                             {.race = 0, .job = 0, .empire = 8, .kind = sim::PopKind::android},
                                             {.race = 0, .job = 0, .empire = 9, .kind = sim::PopKind::native},
                                             {.race = 2, .job = 0, .empire = 2},
                                             {.race = 1, .job = 0, .empire = 1},
                                             {.race = 1, .job = 1, .empire = 1}};
    const std::vector<std::uint8_t> row = ui::pops_in_row(pops, 0);
    CHECK(row == std::vector<std::uint8_t>{4, 3, 0, 2, 1});
    CHECK(ui::pop_icon_entry(pops[4]) == 13 + 1);
    CHECK(ui::pop_icon_entry(pops[5]) == 13 + 3);
    CHECK(ui::pop_icon_entry(pops[0]) == 3 * 13 + 12);
    CHECK(ui::pop_icon_entry(pops[1]) == 169);
    CHECK(ui::pop_icon_entry(pops[2]) == 170);
    CHECK(ui::pop_under(row, 101, 20, 101) == 4);
    CHECK(ui::pop_under(row, 101, 20, 121) == 4);
    CHECK(ui::pop_under(row, 101, 20, 122) == 3);
    CHECK(ui::pop_under(row, 101, 20, 400) == 1);
    CHECK_FALSE(ui::pop_under({}, 101, 20, 101));
}

TEST_CASE("pop icons: with 13 empires the people of the ninth and tenth are no androids or natives",
          "[ui][colonies][empires]") {
    // There the empires 8 and 9 have the numbers that the androids and natives have in a game of eight.
    const std::vector<sim::PopSight> pops = {{.race = 5, .job = 1, .empire = 8},
                                             {.race = 6, .job = 2, .empire = 9},
                                             {.race = 5, .job = 1, .empire = 13, .kind = sim::PopKind::android},
                                             {.race = 5, .job = 0, .empire = 14, .kind = sim::PopKind::native},
                                             {.race = 5, .job = 0, .empire = 8}};
    CHECK(ui::pop_icon_entry(pops[0]) == 5 * 13 + 3);
    CHECK(ui::pop_icon_entry(pops[1]) == 6 * 13 + 5);
    CHECK(ui::pop_icon_entry(pops[2]) == 169);
    CHECK(ui::pop_icon_entry(pops[3]) == 170);
    CHECK(ui::pops_in_row(pops, 0) == std::vector<std::uint8_t>{4, 3});  // the natives behind the farmers
}

TEST_CASE("colonies list screen: natives stay, with 13 empires too, and the people of the tenth empire do not",
          "[ui][colonies][empires]") {
    for (const bool native : {false, true}) {
        sim::ColoniesListView view = twelve_colonies();
        const sim::PopSight who =
            native ? sim::PopSight{.empire = 14, .kind = sim::PopKind::native} : sim::PopSight{.empire = 9};
        view.rows[4].view.pops = {who};
        const auto art = test_art();
        int noticed = 0;
        ui::ColoniesListScreen screen(view, art, [](std::uint16_t) { return ui::Transition::pop(); });
        screen.set_colonist_handlers(
            {.pick_up = [&](ui::CarriedColonists) -> std::optional<ui::ColoniesListScreen::Update> {
                 return ui::ColoniesListScreen::Update{.view = view, .art = art};
             },
             .drop = {},
             .notice =
                 [&](std::size_t) {
                     ++noticed;
                     return ui::Transition::stay();
                 },
             .leave = {}});
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, 105, 110));
        CHECK(screen.state().carried.has_value() == !native);
        CHECK(noticed == (native ? 1 : 0));
    }
}

TEST_CASE("morale faces: one face per two steps, none for the governments without morale (#251)", "[ui][colonies]") {
    CHECK(ui::morale_faces(6, 2).count == 3);
    CHECK(ui::morale_faces(6, 2).good);
    CHECK(ui::morale_faces(-5, 2).count == 2);
    CHECK_FALSE(ui::morale_faces(-5, 2).good);
    CHECK(ui::morale_faces(100, 0).count == 20);
    CHECK(ui::morale_faces(10, 6).count == 0);
    CHECK(ui::squeezed_step(106, 366, 30, 3) == 30);
    CHECK(ui::squeezed_step(106, 366, 30, 20) == 12);
}

TEST_CASE("colonies list: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][colonies][speed]") {
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(), nullptr); });
}

TEST_CASE("colonies list screen: a German farming note of one line stands in the middle of a wide row (#164)",
          "[ui][colonies][wide]") {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.hspace = 1;
        for (std::size_t code = 33; code < 127; ++code) {
            face.advance[code] = 3;
            face.glyphs[code].push_back({.x = 0, .y = 0, .slot = 1});
        }
    }
    sim::ColoniesListView view;
    view.rows.push_back(row(5, ""));
    view.rows[0].grows_food = false;
    // The first changed row in the farmers' column when the note is drawn, at a canvas of `width` columns.
    const auto top = [&](std::int32_t width, bool german) {
        const auto picture = [&](std::string_view note) {
            auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
            art->background = nullptr;
            art->fonts = fonts;
            art->german = german;
            auto table = std::make_shared<formats::StringTable>(*art->texts.e);
            table->strings[ui::kNoFarmingText] = note;
            art->texts.e = table;
            ui::ScreenStack stack;
            stack.set_canvas_width(width);
            stack.push(std::make_unique<ui::ColoniesListScreen>(view, art, nullptr));
            ui::Surface surface;
            stack.draw(surface);
            return surface.pixels();
        };
        const render::Framebuffer8 with = picture("aaaaaaaaaaaaaaa bbbbbbbbbbbbbbbbbbbb");
        const render::Framebuffer8 without = picture("");
        for (std::int32_t y = 30; y < 70; ++y) {
            for (std::int32_t x = 101; x < 220; ++x) {
                if (with.at({x, y}) != without.at({x, y})) {
                    return y;
                }
            }
        }
        return 0;
    };
    // The row begins at y 38. Two lines start one above it (German), one line five below (all languages).
    CHECK(top(640, true) == 37);
    CHECK(top(1280, true) == 43);
    CHECK(top(1280, false) == 43);
}

namespace {

// Three colonies that differ in morale, growth and distance.
sim::ColoniesListView three_colonies() {
    sim::ColoniesListView view;
    view.rows = {row(0, "a"), row(1, "b"), row(2, "c")};
    view.rows[0].morale = 1;
    view.rows[1].morale = 4;
    view.rows[2].morale = 1;
    view.rows[0].growth = -5;
    view.rows[1].growth = 20;
    view.rows[2].growth = 90;
    view.rows[0].distance = 7;
    view.rows[1].distance = 7;
    view.rows[2].distance = 0;
    return view;
}

// The art with pictures for the three further buttons too.
std::shared_ptr<const ui::ColoniesListArt> art_with_extra_sorts() {
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    for (std::size_t i = 0; i < ui::kExtraSortWidth.size(); ++i) {
        art->sort_normal[ui::kSortCount + i] = block(ui::kExtraSortWidth[i], 24, 9);
        art->sort_selected[ui::kSortCount + i] = block(ui::kExtraSortWidth[i], 24, 10);
    }
    return art;
}

void click_at(ui::ColoniesListScreen& screen, std::int32_t x, std::int32_t y) {
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, x, y));
}

}  // namespace

TEST_CASE("colonies list: the lit further sort buttons leave the bar's frame of the name button out",
          "[ui][colonies]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*test_art());
    art->palette.emplace();
    art->fonts = std::make_shared<render::FontSet>();
    // The lit "name" picture: three columns of frame, then the plate.
    auto name = std::make_shared<render::Sprite>(*block(50, 24, 10));
    for (std::size_t y = 0; y < 24; ++y) {
        std::fill_n(name->bytes.begin() + static_cast<std::ptrdiff_t>(y * 50), 3, std::uint8_t{20});
    }
    art->sort_selected[0] = name;
    ui::make_extra_sort_buttons(*art);
    const auto& lit = art->sort_selected[ui::kSortCount];
    REQUIRE(lit);
    ui::Surface surface;
    surface.draw(*lit, {0, 0});
    CHECK(surface.pixels().row(12)[0] == 10);
}

TEST_CASE("colonies list sort: morale and growth descend, distance ascends, equal rows keep the order",
          "[ui][colonies]") {
    const ui::ColoniesListTexts t = texts();
    sim::ColoniesListView view = three_colonies();
    std::vector<std::size_t> order{0, 1, 2};
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::morale);
    CHECK(order == std::vector<std::size_t>{1, 0, 2});
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::growth);
    CHECK(order == std::vector<std::size_t>{2, 1, 0});
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::distance);
    CHECK(order == std::vector<std::size_t>{2, 1, 0});  // 1 and 0 are as far: the growth order stays
    // Governments without morale: nothing to sort by.
    view.government = 6;
    order = {2, 0, 1};
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::morale);
    CHECK(order == std::vector<std::size_t>{2, 0, 1});
}

TEST_CASE("colonies list sort: by people, own first, others by name, the largest group counts", "[ui][colonies]") {
    ui::ColoniesListTexts t = texts();
    auto e = std::make_shared<formats::StringTable>(*t.e);
    e->strings[ui::kAndroidWord] = "Robot";
    e->strings[ui::kNativeWord] = "Local";
    t.e = e;
    // `count` inhabitants of an empire (or of a special kind).
    const auto live = [](sim::ColoniesListRow& r, int count, std::uint8_t empire, std::uint8_t race,
                         sim::PopKind kind = sim::PopKind::ordinary) {
        for (int i = 0; i < count; ++i) {
            r.view.pops.push_back({.race = race, .empire = empire, .kind = kind});
        }
    };
    sim::ColoniesListView view;
    view.viewer = 1;
    view.races = {"Zed", "Own", "Abc"};
    view.rows = {row(0, "f"), row(1, "e"), row(2, "d"), row(3, "c"), row(4, "b"), row(5, "a")};
    live(view.rows[0], 2, 0, 3);  // Zed
    live(view.rows[0], 1, 1, 5);
    live(view.rows[1], 2, 2, 7);  // as many of Abc as own ones: own
    live(view.rows[1], 2, 1, 5);
    live(view.rows[2], 1, 1, 5);
    live(view.rows[2], 3, 2, 7);  // Abc
    live(view.rows[3], 2, 0, 9);  // Zed and Abc as large: the smaller race number, Abc (7)
    live(view.rows[3], 2, 2, 7);
    live(view.rows[4], 3, std::uint8_t{sim::kLayout8.native()}, 5, sim::PopKind::native);    // Local
    live(view.rows[5], 1, std::uint8_t{sim::kLayout8.android()}, 5, sim::PopKind::android);  // Robot
    CHECK(ui::colony_people(view, view.rows[1], t).own);
    CHECK(ui::colony_people(view, view.rows[3], t).name == "Abc");
    std::vector<std::size_t> order{0, 1, 2, 3, 4, 5};
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::people);
    // own (e), Abc (c, d), Local (b), Robot (a), Zed (f)
    CHECK(order == std::vector<std::size_t>{1, 3, 2, 4, 5, 0});
    ui::colonies_list_sort(order, view, t, ui::ColoniesSort::people);
    CHECK(order == std::vector<std::size_t>{1, 3, 2, 4, 5, 0});
}

TEST_CASE("colonies list sorts: Classic has no further keys, buttons or plate", "[ui][colonies][classic]") {
    ui::ColoniesListScreen screen(three_colonies(), art_with_extra_sorts(), nullptr);
    openmoo2::test::walk_held(screen);
    for (const char c : {'m', 'g', 'd', 'v'}) {
        screen.handle(key(c));
        CHECK(screen.state().sort == ui::ColoniesSort::name);
    }
    click_at(screen, ui::kListSortPlate.x + 4, ui::kListSortPlate.y + 4);
    CHECK_FALSE(screen.state().more_sorts);
    CHECK_FALSE(screen.layout().extra_sorts);
    for (std::size_t i = ui::kSortCount; i < ui::kAllSortCount; ++i) {
        CHECK_FALSE(ui::sort_shown(i, screen.layout(), false));
        CHECK_FALSE(ui::sort_shown(i, screen.layout(), true));
    }
    // A Remake order left in the shared position is not taken over.
    auto scroll = std::make_shared<ui::ColonyScroll>();
    scroll->list_sort = static_cast<std::uint8_t>(ui::ColoniesSort::growth);
    screen.share_scroll(scroll);
    CHECK(screen.state().sort == ui::ColoniesSort::name);
}

TEST_CASE("colonies list sorts: keys and the plate at 640 columns", "[ui][colonies]") {
    ui::ColoniesListScreen screen(three_colonies(), art_with_extra_sorts(), nullptr);
    // Before anything is used the Remake's picture is the original's.
    ui::ColoniesListScreen original(three_colonies(), art_with_extra_sorts(), nullptr);
    screen.set_extra_sorts(true);
    {
        ui::Surface before;
        ui::Surface after;
        original.draw(before);
        screen.draw(after);
        for (std::int32_t y = 0; y < ui::kScreenSize.h; ++y) {
            REQUIRE(std::ranges::equal(before.pixels().row(y), after.pixels().row(y)));
        }
    }
    screen.handle(key('g'));
    CHECK(screen.state().sort == ui::ColoniesSort::growth);
    CHECK(screen.state().order == std::vector<std::size_t>{2, 1, 0});
    CHECK(screen.state().more_sorts);  // the chosen button is on show
    screen.handle(key('v'));
    CHECK(screen.state().sort == ui::ColoniesSort::people);
    CHECK(screen.state().more_sorts);
    screen.handle(key('n'));
    CHECK_FALSE(screen.state().more_sorts);
    click_at(screen, ui::kListSortPlate.x + 4, ui::kListSortPlate.y + 4);
    CHECK(screen.state().more_sorts);
    CHECK(screen.state().sort == ui::ColoniesSort::name);  // turning the bar sorts nothing
    click_at(screen, ui::page_sort_x(2, 0) + 4, ui::kListSortY + 4);
    CHECK(screen.state().sort == ui::ColoniesSort::distance);
    openmoo2::test::walk_held(screen);
    ui::Surface surface;
    screen.draw(surface);
    CHECK(surface.pixels().at({ui::page_sort_x(2, 0) + 1, ui::kListSortY + 1}) == 10);  // lit
}

TEST_CASE("colonies list sorts: a wide canvas holds all eleven buttons side by side", "[ui][colonies][wide]") {
    for (const std::int32_t width : {640, 700, 854, 900, 916, 960, 1066, 1280}) {
        CAPTURE(width);
        const auto layout = ui::ColoniesListLayout::for_width(width, true);
        CHECK(layout.sorts_in_one_row() == (width >= 852));
        for (const bool more : {false, true}) {
            std::int32_t end = ui::kListSortX.front();
            const bool one_row = layout.sorts_in_one_row();  // there the last original one is narrower
            const bool bold = layout.extra() >= ui::kBoldRowNeed;
            const auto& further = !one_row ? ui::kExtraSortWidth : bold ? ui::kRowSortWidth : ui::kNarrowSortWidth;
            std::array<std::int32_t, ui::kAllSortCount> widths{50, 78, 42, 63, 66, 86, one_row ? 32 : 36};
            std::ranges::copy(further, widths.begin() + ui::kSortCount);
            for (std::size_t i = 0; i < ui::kAllSortCount; ++i) {
                if (ui::sort_shown(i, layout, more)) {
                    CHECK(layout.sort_x(i) >= end);
                    end = layout.sort_x(i) + widths[i];
                }
            }
            CHECK(end <= 89 + (one_row ? 423 : 427) + layout.extra());
        }
    }
    // Without the further keys everything stands where it stood.
    for (const std::int32_t width : {640, 854}) {
        const auto classic = ui::ColoniesListLayout::for_width(width);
        for (std::size_t i = 0; i < ui::kSortCount; ++i) {
            CHECK(classic.sort_x(i) == classic.spread_sort_x(i));
        }
    }
    CHECK(ui::ColoniesListLayout::for_width(640, true).sort_x(3) == ui::kListSortX[3]);
}

// #1131: two German words ran together in the narrow row. A word that fits in no tier would come back too wide.
TEST_CASE("colonies list sorts: a gap stands between neighbouring words in both languages", "[ui][colonies][wide]") {
    for (const bool german : {false, true}) {
        for (const auto& widths : {ui::kExtraSortWidth, ui::kRowSortWidth, ui::kNarrowSortWidth}) {
            for (std::size_t i = 0; i < widths.size(); ++i) {
                const std::string word(ui::further_sort_word(i, german));
                CAPTURE(word, widths[i]);
                const std::int32_t room = widths[i] - ui::kSortWordRoom;
                CHECK(ui::fitted_word(word, ui::kTabLetters, room).size.w <= room);
                // Not in the two narrowest tiers either, whose strokes are thinner than those beside them.
                CHECK(ui::letter_word(word, ui::kTabLetters, 2).size.w <= room);
            }
        }
    }
}

TEST_CASE("colonies list sorts: in one row every button reacts over its whole width", "[ui][colonies][wide]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*art_with_extra_sorts());
    // The original's buttons at their widths in one row, as they are made from the player's pictures.
    constexpr std::array<std::int32_t, ui::kSortCount> kWords{50, 78, 42, 63, 66, 86, 32};
    for (std::size_t i = 0; i < ui::kSortCount; ++i) {
        art->sort_words[i] = block(kWords[i], 24, 9);
    }
    for (std::size_t i = 0; i < ui::kRowSortWidth.size(); ++i) {
        art->row_normal[i] = block(ui::kRowSortWidth[i], 24, 9);
        art->row_selected[i] = block(ui::kRowSortWidth[i], 24, 10);
        art->narrow_normal[i] = block(ui::kNarrowSortWidth[i], 24, 9);
        art->narrow_selected[i] = block(ui::kNarrowSortWidth[i], 24, 10);
    }
    for (const std::int32_t width : {854, 960, 1280}) {
        CAPTURE(width);
        const auto layout = ui::ColoniesListLayout::for_width(width, true);
        for (std::size_t i = 0; i < ui::kRowSortWidth.size(); ++i) {
            const std::size_t button = ui::kSortCount + i;
            const auto& picture = ui::sort_picture(*art, button, layout, false);
            REQUIRE(picture);
            CHECK(picture->size.w == (width == 854 ? ui::kNarrowSortWidth[i] : ui::kRowSortWidth[i]));
            for (const std::int32_t x : {0, picture->size.w - 1}) {
                ui::ColoniesListScreen screen(three_colonies(), art, nullptr);
                screen.set_extra_sorts(true);
                screen.set_canvas_width(width);
                click_at(screen, layout.sort_x(button) + x, ui::kListSortY + 4);
                CHECK(screen.state().sort == static_cast<ui::ColoniesSort>(button));
            }
        }
    }
}

TEST_CASE("colonies list: opened, built, bought and sorted with keys alone in the Remake (#1441)",
          "[ui][colonies][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<std::string> asked;
        const auto note = [&](const char* what) {
            return [&asked, what](std::uint16_t colony) {
                asked.push_back(what + std::to_string(colony));
                return ui::Transition::stay();
            };
        };
        auto made = std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(), note("open "), note("buy "),
                                                             nullptr, note("build "));
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        if (classic) {  // only the original's keys, Enter is a click where the pointer is
            const std::size_t first = screen.state().first;
            walk.press({Key::tab, Key::home, Key::end, Key::space, Key::right, Key::enter});
            walk.explain();
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(screen.state().first == first);
            CHECK(asked.empty());
            continue;
        }
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.press({Key::home});
        CHECK(screen.state().first == 0);
        CHECK(screen.state().selected == 100);
        walk.press({Key::down, Key::down});
        CHECK(screen.state().selected == 102);
        walk.wait(ui::kMarkRestTicks);
        walk.press({Key::enter, Key::right, Key::enter, Key::right, Key::enter});
        CHECK(asked == std::vector<std::string>{"open 102", "build 102", "buy 102"});
        // Sorted by people: the marked colony is looked for, also when it is out of sight.
        walk.press({Key::left, Key::left, Key::end});
        CHECK(screen.state().selected == 111);
        walk.letter('p');  // the biggest one goes to the top
        walk.wait(1);
        CHECK(screen.state().order.front() == 11);
        CHECK(screen.state().selected == 111);
        CHECK(walk.stack.marked_place()->y == ui::list_name_field(0).y);
        walk.press({Key::escape});
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("lost press: colonies list (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::ColoniesListScreen>(
        [] { return std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(), nullptr); });
}

TEST_CASE("colonies list sorts: an order of the Remake stays for the next opening (#1480)", "[ui][colonies]") {
    const auto scroll = std::make_shared<ui::ColonyScroll>();
    // As the program opens it: the shared position first, then what the Remake adds.
    const auto open = [&scroll](bool remake) {
        auto list = std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), art_with_extra_sorts(), nullptr);
        list->share_scroll(scroll);
        list->set_hidden_features(remake);
        list->set_extra_sorts(remake);
        return list;
    };
    for (const auto& [hotkey, sort] :
         {std::pair{'m', ui::ColoniesSort::morale}, std::pair{'g', ui::ColoniesSort::growth},
          std::pair{'d', ui::ColoniesSort::distance}, std::pair{'v', ui::ColoniesSort::people}}) {
        INFO("key " << hotkey);
        const auto first = open(true);
        first->handle(key(hotkey));
        REQUIRE(first->state().sort == sort);
        const auto second = open(true);
        CHECK(second->state().sort == sort);
        CHECK(second->state().more_sorts);
        CHECK(second->state().order == first->state().order);
        CHECK(open(false)->state().sort == ui::ColoniesSort::name);  // Classic has no such order
    }
    open(true)->handle(key('p'));
    CHECK(open(true)->state().sort == ui::ColoniesSort::population);
    CHECK_FALSE(open(true)->state().more_sorts);
}

TEST_CASE("colonies list sort: a race named like the natives or androids is no part of them (#1481)",
          "[ui][colonies]") {
    ui::ColoniesListTexts t = texts();
    auto e = std::make_shared<formats::StringTable>(*t.e);
    e->strings[ui::kAndroidWord] = "Robot";
    e->strings[ui::kNativeWord] = "Local";
    t.e = e;
    sim::ColoniesListView view;
    view.viewer = 0;
    for (const auto& [name, special, kind] : {std::tuple{"Local", sim::kLayout8.native(), sim::PopKind::native},
                                              std::tuple{"Robot", sim::kLayout8.android(), sim::PopKind::android}}) {
        INFO(name);
        view.races = {name, "Abc", "Abc"};
        sim::ColoniesListRow r = row(0, "a");
        const auto live = [&r](int count, int empire, sim::PopKind who) {
            for (int i = 0; i < count; ++i) {
                r.view.pops.push_back({.race = 1, .empire = static_cast<std::uint8_t>(empire), .kind = who});
            }
        };
        live(1, 0, sim::PopKind::ordinary);  // the player's own race
        live(3, special, kind);
        live(2, 1, sim::PopKind::ordinary);  // two empires of one people count together, as before
        live(2, 2, sim::PopKind::ordinary);
        CHECK(ui::colony_people(view, r, t).name == "Abc");
        CHECK_FALSE(ui::colony_people(view, r, t).own);
        live(2, special, kind);  // now the largest group, and not the player's own
        CHECK(ui::colony_people(view, r, t).name == name);
        CHECK_FALSE(ui::colony_people(view, r, t).own);
    }
}

TEST_CASE("colonies list screen: Classic takes only the keys of the original (#1482)", "[ui][colonies][classic]") {
    for (const bool classic : {true, false}) {
        INFO("Classic " << classic);
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.set_original_keys([classic] { return classic; });
        stack.allow_mark(false);  // the window's own keys: with places the first key shows the mark (#1441)
        auto made = std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(), nullptr);
        const ui::ColoniesListScreen& list = *made;
        stack.push(std::move(made));
        REQUIRE(list.state().first == 2);
        for (const ui::Key back : {ui::Key::up, ui::Key::page_up}) {
            stack.handle(key_named(back));
            CHECK(list.state().first == (classic ? 2U : back == ui::Key::up ? 1U : 0U));
        }
        for (int n = 0; n < 3; ++n) {
            stack.handle(key('+'));
        }
        CHECK(list.state().first == 0);
        for (const ui::Key on : {ui::Key::down, ui::Key::page_down}) {
            stack.handle(key_named(on));
            CHECK(list.state().first == (classic ? 0U : on == ui::Key::down ? 1U : 2U));
        }
        stack.handle(key('+'));
        stack.handle(key('-'));
        CHECK(list.state().first == (classic ? 1U : 2U));
    }
}

TEST_CASE("colonies list: a planet's note shows half a unit of food with its switch (#1705)", "[ui][colonies]") {
    auto table = *texts().e;
    table.strings[0x5E] = "%sFood each%s%d\n";
    table.strings[0x5F] = "%sWork each%s%d\n";
    sim::ColoniesListRow row;
    row.summary.food_x2 = 3;
    row.summary.industry = 4;
    const auto line = [&](bool half_food) {
        const std::string note = ui::planet_note_text(table, row, "Race", half_food);
        const std::size_t from = note.find("Food each");
        REQUIRE(from != std::string::npos);
        const std::string rest = note.substr(from, note.find('\n', from) - from);
        CHECK(note.find("Work each") != std::string::npos);
        return rest.substr(rest.size() - 3);  // the last characters: the number stands behind its alignment code
    };
    CHECK(line(true) == "1.5");
    CHECK(line(false).ends_with("1"));  // the original cuts it off
    CHECK_FALSE(line(false).ends_with("1.5"));
    row.summary.food_x2 = 4;
    CHECK(line(true).ends_with("2"));
}

TEST_CASE("colonies list with keys: a colonist goes to another job and to another colony (#1788)",
          "[ui][colonies][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        sim::ColoniesListView view = twelve_colonies();
        for (sim::ColoniesListRow& row : view.rows) {
            row.view.pops.assign(3, sim::PopSight{.job = 0, .employed = true});
            row.view.pops[2].job = 1;
        }
        std::vector<std::string> asked;
        auto made = std::make_unique<ui::ColoniesListScreen>(view, test_art(), nullptr);
        made->set_hidden_features(!classic);
        made->set_colonist_handlers({
            .pick_up =
                [&](const ui::CarriedColonists& c) {
                    sim::ColoniesListView without = view;
                    for (sim::ColoniesListRow& row : without.rows) {
                        if (row.colony == c.colony) {
                            row.view.pops[c.pop].employed = false;
                        }
                    }
                    return std::optional{ui::ColoniesListScreen::Update{.view = without, .art = test_art()}};
                },
            .drop =
                [&](const ui::CarriedColonists& c, std::uint16_t to, std::int8_t job, const auto& done, const auto&) {
                    asked.push_back(std::to_string(c.pop) + " of " + std::to_string(c.colony) + " to " +
                                    std::to_string(to) + " job " + std::to_string(job));
                    done(std::nullopt);
                    return ui::Transition::stay();
                },
            .leave = [&](const ui::CarriedColonists&) { asked.push_back("back"); },
        });
        const ui::ColoniesListScreen& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        if (classic) {
            walk.press({Key::tab, Key::right, Key::down, Key::space});
            CHECK_FALSE(walk.stack.marked_place());
            CHECK_FALSE(screen.state().carried);
            continue;
        }
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.press({Key::home, Key::right, Key::enter});
        REQUIRE(screen.state().carried);
        CHECK(screen.state().carried->colony == 100);
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.press_quickly(Key::enter);  // too soon: he stays in hand
        CHECK(asked.empty());
        walk.press({Key::right, Key::right, Key::enter});
        CHECK(asked == std::vector<std::string>{"0 of 100 to 100 job 2"});
        CHECK_FALSE(screen.state().carried);
        asked.clear();
        walk.press({Key::home, Key::right, Key::enter, Key::down, Key::enter});
        CHECK(asked == std::vector<std::string>{"0 of 100 to 101 job 0"});
        asked.clear();
        walk.press({Key::enter, Key::escape});
        CHECK(asked == std::vector<std::string>{"back"});
        CHECK_FALSE(screen.state().carried);
        CHECK(walk.stack.size() == 1);
        walk.press({Key::escape});
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("colonies list screen: the wheel leaves the open planet summary its colony (#2206)", "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
    screen.set_hidden_features(true);
    screen.handle(right_click(50, 50 + 31 * 3));
    REQUIRE(screen.state().summary);
    const auto first = screen.state().first;
    const auto selected = screen.state().selected;
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.pos = {20, 40};  // another row
    wheel.wheel = 1;
    screen.handle(wheel);
    CHECK(screen.state().summary);
    CHECK(screen.state().first == first);
    CHECK(screen.state().selected == selected);
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 50, 50));
    REQUIRE_FALSE(screen.state().summary);
    screen.handle(wheel);
    CHECK(screen.state().first == first - 1);  // the list opened at its end
}

// Seen in the original on 2026-12-29 (#2437).
TEST_CASE("colonies list screen: Classic takes colonists when the button is let go",
          "[ui][colonies][classic][clicks]") {
    const auto art = test_art();
    test::counts_at_release(
        "colonist",
        [&](ui::ScreenStack& stack) {
            const auto log = std::make_shared<std::string>();
            auto made = std::make_unique<ui::ColoniesListScreen>(colonies_with_people(), art,
                                                                 [](std::uint16_t) { return ui::Transition::stay(); });
            made->set_colonist_handlers(
                {.pick_up = [log, art](ui::CarriedColonists c) -> std::optional<ui::ColoniesListScreen::Update> {
                    *log += std::to_string(c.colony) + ":" + std::to_string(c.pop) + " ";
                    return ui::ColoniesListScreen::Update{.view = colonies_with_people(), .art = art};
                }});
            stack.push(std::move(made));
            return [log] { return *log; };
        },
        {135, 110}, {60, 400});
}

// Seen in the original on 2026-12-29 (#2437): a bar follows a button that went down elsewhere.
TEST_CASE("colonies list screen: Classic's bar takes a held button", "[ui][colonies][classic][clicks]") {
    test::bar_takes_hold("bar",
                         [](ui::ScreenStack& stack) {
                             auto made =
                                 std::make_unique<ui::ColoniesListScreen>(twelve_colonies(), test_art(), nullptr);
                             const ui::ColoniesListScreen& s = *made;
                             stack.push(std::move(made));
                             return [&s] { return std::to_string(s.state().first); };
                         },
                         {60, 400}, {623, 100});
}

TEST_CASE("colonies list sorts: a right click explains the buttons that are on show (#2573)", "[ui][colonies][help]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{640, 960}}) {
        CAPTURE(canvas.h);
        ui::ColoniesListScreen screen(three_colonies(), art_with_extra_sorts(), nullptr);
        screen.set_extra_sorts(true);
        screen.set_canvas(canvas);
        const std::int32_t down = screen.layout().down();  // the list may take fewer rows than there are
        CHECK((down > 0) == (canvas.h > ui::kScreenSize.h));
        const auto record = [&](std::int32_t x) { return screen.help().record_at({x, ui::kListSortY + 4 + down}); };
        const auto turn = [&] { click_at(screen, ui::kListSortPlate.x + 4, ui::kListSortPlate.y + 4 + down); };
        CHECK(record(150) == std::size_t{528});
        turn();
        REQUIRE(screen.state().more_sorts);
        for (std::size_t k = 0; k < ui::kAllSortCount - ui::kSortCount; ++k) {
            CAPTURE(k);
            CHECK(record(ui::page_sort_x(k, 0) + 4) == std::size_t{513});  // the whole screen, as beside the buttons
        }
        CHECK(screen.help().record_at({570, 458 + down}) == std::size_t{500});  // RETURN keeps its own
        turn();
        CHECK(record(150) == std::size_t{528});
    }
}

// The wide list shows what is left of an output after its upkeep, and sorts by that number (#2208).
TEST_CASE("colonies list sorts: a wide list goes by the numbers of its columns, not in Classic (#2208)",
          "[ui][colonies][wide][classic]") {
    using Sort = ui::ColoniesSort;
    // Whole outputs 5, 9, 7; after the upkeep 5, 0, 3.
    sim::ColoniesListView view = three_colonies();
    constexpr std::array<int, 3> kWhole{5, 9, 7}, kSpent{0, 9, 4};
    for (std::size_t i = 0; i < 3; ++i) {
        sim::ColoniesListRow& r = view.rows[i];
        r.food = r.industry = r.science = r.bc = static_cast<std::int16_t>(kWhole[i]);
        for (sim::ProductionRow& made : r.view.production) {
            made.total = static_cast<std::uint16_t>(kWhole[i]);
            made.spent = static_cast<std::uint8_t>(kSpent[i]);
        }
    }
    const std::vector<std::size_t> by_whole{1, 2, 0}, by_column{0, 2, 1};
    constexpr std::array<std::pair<char, Sort>, 4> kKeys{
        {{'f', Sort::food}, {'i', Sort::industry}, {'s', Sort::science}, {'b', Sort::bc}}};
    for (const auto& [letter, sort] : kKeys) {
        CAPTURE(letter);
        for (const std::int32_t width : {640, 800, 854, 1280}) {
            for (const bool original : {false, true}) {
                CAPTURE(width, original);
                ui::ColoniesListScreen screen(view, art_with_extra_sorts(), nullptr);
                screen.set_original(original);
                screen.set_canvas_width(width);
                const bool columns = screen.layout().column(ui::ColonyColumn::food) != nullptr;
                CHECK(columns == (width >= 854));
                screen.handle(key(letter));
                REQUIRE(screen.state().sort == sort);
                CHECK(screen.state().order == (columns && !original ? by_column : by_whole));
            }
        }
        // Opened with that order from the last time, and the window changed while the list is open.
        auto scroll = std::make_shared<ui::ColonyScroll>();
        scroll->list_sort = static_cast<std::uint8_t>(sort);
        ui::ColoniesListScreen screen(view, art_with_extra_sorts(), nullptr);
        screen.share_scroll(scroll);
        CHECK(screen.state().order == by_whole);
        CHECK(screen.state().selected == 1);
        screen.set_canvas_width(1280);
        CHECK(screen.state().order == by_column);
        CHECK(screen.state().selected == 0);  // the first line is lit, as at every opening
        screen.set_canvas_width(640);
        CHECK(screen.state().order == by_whole);
    }
}
