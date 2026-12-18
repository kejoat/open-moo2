// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colonies list with synthetic data (no game data): the texts built from the string formats, the sort orders, the
// scroll position, the screen's input and the places of the pop icons. Data-gated comparison with captures of the
// original: colonies_list_data_test.cpp.
#include "openmoo2/ui/colonies_list_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/building_rules.hpp"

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

sim::ColoniesListRow row(std::uint16_t colony, std::string name, std::int16_t item = -2) {
    sim::ColoniesListRow r;
    r.colony = colony;
    r.planet_name = std::move(name);
    r.item = item;
    r.turns = 5;
    return r;
}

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
          codes(kSet2) + "Tiny Radiated \nLight Gravity\nMineral Poor\nPop (5/12)\n" + kSet2 + "-3k " + kSet0);

    const sim::EmpireReadout empire{
        .reserve = 62, .income = -4, .population = 8, .freighters = 0, .food = 0, .research = 9};
    const std::string text = ui::colonies_list_empire_text(t, empire);
    const std::string left =
        "\x1a"
        "0";
    const std::string right =
        "\x1a"
        "1";
    CHECK(text == left + "Res: " + right + "62\n" + left + "Inc: " + right + kSet2 + "-4\n" + left + "Pop: " + right +
                      "8\n" + left + "Frt: " + right + "0\n" + left + "Food: " + right + "+0\n" + left +
                      "Rsr: " + right + "9");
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
    CHECK(ui::colonies_list_first_row(0) == 0);
    CHECK(ui::colonies_list_first_row(9) == 0);
    CHECK(ui::colonies_list_first_row(10) == 0);
    CHECK(ui::colonies_list_first_row(13) == 3);
}

namespace {

std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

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

ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}
ui::InputEvent key_named(ui::Key k) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    return e;
}
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    return e;
}

}  // namespace

TEST_CASE("colonies list screen: opens scrolled to the end with the first colony selected", "[ui][colonies]") {
    ui::ColoniesListScreen screen(twelve_colonies(), test_art(), nullptr);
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
