// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The read-only colony screen with synthetic pictures (colony_fixture.hpp): the building grid (golden vectors from an
// independent Python reference of the original's algorithm), layer order, places, palette, the production icon rows
// and the screen's input. Data-gated comparison with captures of the original: colony_screen_data_test.cpp.
#include "openmoo2/ui/colony_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "colony_fixture.hpp"
#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

using Grid = std::array<std::array<std::uint8_t, 6>, 6>;

// A made-up colony with the given buildings.
sim::ColonyView view_of(std::uint16_t colony, std::initializer_list<std::size_t> ids, std::uint8_t population) {
    sim::ColonyView v;
    v.colony = colony;
    v.population = population;
    for (const std::size_t id : ids) {
        v.buildings[id] = true;
    }
    return v;
}

}  // namespace

TEST_CASE("colony layout: the building grid equals the reference of the original's algorithm", "[ui][colony]") {
    // Golden grids: tests/ui/colony_screen_test.cpp's inputs run through a separate Python model of the placement
    // (random draws seeded with the colony index, houses, sort, house jitter, replacement slots).
    CHECK(ui::build_colony_layout(view_of(2, {1, 5}, 7)).cell == Grid{{{14, 0, 0, 0, 0, 0},
                                                                       {3, 0, 0, 0, 0, 0},
                                                                       {0, 0, 0, 0, 0, 0},
                                                                       {0, 0, 1, 41, 0, 0},
                                                                       {0, 0, 0, 0, 5, 0},
                                                                       {0, 0, 0, 0, 0, 0}}});
    CHECK(ui::build_colony_layout(view_of(7, {1, 2, 4, 5, 6, 7, 9, 10, 11, 12, 13, 15, 16, 17, 18}, 8)).cell ==
          Grid{{{0, 0, 12, 11, 0, 14},
                {6, 9, 0, 2, 7, 0},
                {0, 0, 0, 16, 0, 3},
                {0, 13, 17, 4, 5, 1},
                {10, 15, 0, 0, 40, 0},
                {0, 18, 0, 0, 0, 0}}});
    CHECK(ui::build_colony_layout(view_of(0, {9, 2}, 2)).cell == Grid{{{0, 0, 0, 0, 0, 0},
                                                                       {0, 0, 0, 0, 0, 0},
                                                                       {0, 0, 0, 0, 0, 0},
                                                                       {0, 0, 0, 0, 0, 0},
                                                                       {0, 2, 0, 0, 0, 0},
                                                                       {0, 0, 9, 0, 0, 14}}});
}

// A sale leaves a ruin in the placing the open screen keeps; taken back, the building needs its place again (#1257).
TEST_CASE("colony layout: a building that came back is noticed, a sold one is not", "[ui][colony]") {
    const sim::ColonyView whole = view_of(2, {1, 5, 40}, 7);
    const sim::ColonyView sold = view_of(2, {1, 40}, 7);
    CHECK_FALSE(ui::building_came_back(whole, whole));
    CHECK_FALSE(ui::building_came_back(whole, sold));
    CHECK(ui::building_came_back(sold, whole));
    CHECK(ui::building_came_back(view_of(2, {1, 5}, 7), whole));  // a satellite
}

TEST_CASE("colony layout: a full grid uses the replacement slots, satellites are listed and hide each other",
          "[ui][colony]") {
    std::initializer_list<std::size_t> all = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16,
                                              17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
                                              33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48};
    const ui::ColonyLayout l = ui::build_colony_layout(view_of(11, all, 20));
    CHECK(l.cell == Grid{{{48, 10, 42, 39, 25, 20},
                          {31, 9, 28, 38, 16, 18},
                          {2, 45, 37, 33, 34, 24},
                          {43, 44, 12, 4, 11, 5},
                          {13, 47, 17, 29, 26, 19},
                          {46, 6, 27, 23, 30, 36}}});
    // Satellite ids 3, 8, 14, 40, 41: 40 is hidden by 8 / 41, 8 by 41.
    CHECK(l.satellites == std::vector<std::uint8_t>{3, 14, 41});
    CHECK(ui::build_colony_layout(view_of(0, {40, 3}, 0)).satellites == std::vector<std::uint8_t>{3, 40});
    CHECK(ui::build_colony_layout(view_of(0, {8, 40}, 0)).satellites == std::vector<std::uint8_t>{8});
}

TEST_CASE("colony layout: the battlefield fills the cells in drawing order, at most 18 of them",
          "[ui][colony][ground]") {
    const auto occupied = [](const Grid& cell) {
        int n = 0;
        for (const auto& row : cell) {
            n += static_cast<int>(std::count_if(row.begin(), row.end(), [](std::uint8_t id) { return id != 0; }));
        }
        return n;
    };
    const Grid three = ui::build_battlefield_layout(view_of(0, {}, 7)).cell;  // the houses of the captures
    CHECK(occupied(three) == 3);
    CHECK(three[5][5] != 0);
    CHECK(three[5][4] != 0);
    CHECK(three[4][5] != 0);
    const Grid full =
        ui::build_battlefield_layout(view_of(7, {1, 2, 4, 5, 6, 7, 9, 10, 11, 12, 13, 15, 16, 17, 18}, 42)).cell;
    CHECK(occupied(full) == ui::kBattlefieldBuildings);
    for (std::size_t k = 0; k < 36; ++k) {
        const auto& [a, b] = ui::cell_draw_order()[k];
        CHECK((full[a][b] != 0) == (k < 18));
    }
    CHECK(ui::ground_horizon(ui::build_battlefield_layout(view_of(7, {1, 2, 4, 5, 6, 7, 9, 10, 11, 12}, 42))) ==
          ui::kGroundHorizon);
}

TEST_CASE("colony layout: the front cells of the colony shown last hold the troops of a ground combat back (#2142)",
          "[ui][colony]") {
    CHECK(ui::ground_horizon({}) == 381);
    for (std::size_t a = 0; a < 6; ++a) {
        for (std::size_t b = 0; b < 6; ++b) {
            ui::ColonyLayout shown;
            shown.cell[a][b] = 9;
            CHECK(ui::ground_horizon(shown) == (a < 2 && b < 2 ? 430 : a < 3 && b < 3 ? 404 : 381));
        }
    }
}

TEST_CASE("colony layout: roads follow the grid, the plants need the picture sizes", "[ui][colony]") {
    // The start colony of the sample save (buildings 9 and 22, population 8): its grid and the road pictures seen on
    // the original's screen (the segments' flags equal the original's memory; entry 75 is set there and not shown).
    const sim::ColonyView view = view_of(2, {9, 22}, 8);
    const ui::ColonyLayout layout = ui::build_colony_layout(view);
    CHECK(layout.cell == Grid{{{14, 0, 0, 0, 0, 0},
                               {3, 0, 0, 0, 0, 0},
                               {0, 0, 0, 0, 0, 0},
                               {0, 0, 9, 41, 0, 0},
                               {0, 0, 0, 0, 22, 0},
                               {0, 0, 0, 0, 0, 0}}});
    CHECK(layout.roads == std::vector<std::uint16_t>{34, 74, 67, 66, 26, 20, 50, 43, 6, 49, 42});
    for (const auto& row : layout.plants) {
        for (const auto& cell : row) {
            CHECK(cell.empty());  // no picture sizes given: no plants
        }
    }
    // With sizes the plants sit only in empty cells, at most two per cell, and the entries follow type * 8 + size.
    const ui::ColonyLayout planted =
        ui::build_colony_layout(view, [](std::size_t) { return std::pair<int, int>{20, 30}; });
    CHECK(planted.roads == layout.roads);  // the road draws come first
    int plants = 0;
    for (std::size_t a = 0; a < 6; ++a) {
        for (std::size_t b = 0; b < 6; ++b) {
            CHECK(planted.plants[a][b].size() <= 2);
            CHECK((planted.cell[a][b] == 0 || planted.plants[a][b].empty()));
            for (const ui::Plant& plant : planted.plants[a][b]) {
                CHECK(plant.entry < 104);
                ++plants;
            }
        }
    }
    CHECK(plants > 0);
}

TEST_CASE("colony screen: roads and plants are drawn from the layout", "[ui][colony]") {
    const auto dir = test::make_colony_data("colony_decoration");
    content::DataFiles files{dir};
    ui::Assets assets(files);
    const sim::ColonyView view = view_of(2, {9, 22}, 8);
    auto art = ui::load_colony_screen_art(assets, view);
    REQUIRE(art);
    ui::Surface surface;
    ui::draw_colony_screen(surface, **art);
    const ui::ColonyLayout& layout = (*art)->layout;
    REQUIRE(!layout.roads.empty());
    for (const std::uint16_t road : layout.roads) {
        CHECK(surface.pixels().at({road, 460}) == 170 + road % 60);
    }
    // Every plant's picture (8 x 10) stands bottom-centred at its point, unless something later covers a pixel.
    int checked = 0;
    for (const auto& row : layout.plants) {
        for (const auto& cell : row) {
            for (const ui::Plant& plant : cell) {
                const std::int32_t x = plant.x - 4 + 3;  // a pixel inside the picture
                const std::int32_t y = plant.y - 10 + 5;
                if (x >= 0 && x < 640 && y >= 150 && y < 480 && surface.pixels().at({x, y}) >= 30) {
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 0);
    std::filesystem::remove_all(dir);
}

TEST_CASE("colony layout: deterministic, depends on the colony index, never uses the simulation's generator",
          "[ui][colony]") {
    const sim::ColonyView a = view_of(5, {1, 2, 5}, 6);
    CHECK(ui::build_colony_layout(a).cell == ui::build_colony_layout(a).cell);
    CHECK(ui::build_colony_layout(a).cell != ui::build_colony_layout(view_of(6, {1, 2, 5}, 6)).cell);
    // Cells are drawn back to front: every pair exactly once.
    std::array<std::array<int, 6>, 6> seen{};
    for (const auto& [x, y] : ui::cell_draw_order()) {
        ++seen[x][y];
    }
    for (const auto& row : seen) {
        for (const int n : row) {
            CHECK(n == 1);
        }
    }
    CHECK(ui::cell_draw_order().front() == std::array<std::uint8_t, 2>{5, 5});
    CHECK(ui::cell_draw_order().back() == std::array<std::uint8_t, 2>{0, 0});
}

TEST_CASE("production rows: spent part, pollution, a gap, then the left-over part or the shipped-in food",
          "[ui][colony]") {
    using ui::IconSlot;
    using ui::IconStyle;
    const IconSlot gap{};
    const auto icon = [](IconStyle style, std::uint8_t kind, bool ten = false) { return IconSlot{style, kind, ten}; };
    const auto times = [](std::size_t n, IconSlot s) { return std::vector<IconSlot>(n, s); };
    const auto cat = [](std::vector<IconSlot> a, const std::vector<IconSlot>& b) {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    };
    const auto produced = [&](std::uint8_t kind, bool ten = false) { return icon(IconStyle::produced, kind, ten); };
    // BC row of the start colony: gross 15, upkeep 3, net -12 (verified against the original).
    sim::ColonyView v;
    v.production[3] = {.total = 15, .spent = 3, .net = -12};
    CHECK(ui::production_icons(v, 3).slots ==
          cat(cat(times(3, produced(3)), {gap}), cat({produced(3, true)}, times(2, produced(3)))));
    CHECK(ui::production_icons(v, 3).squeeze_count == 3 + 1 + 2 + 1);
    // Surplus with a ten icon (colony of pop 15: food 16, eaten 15, kept -1) and industry 16 with 1 pollution
    // (verified).
    v = {};
    v.production[0] = {.total = 16, .spent = 15, .net = -1};
    v.production[1] = {.total = 16, .spent = 0, .net = 0};
    v.pollution = 1;
    CHECK(ui::production_icons(v, 0).slots ==
          cat(cat(cat({produced(0, true)}, times(5, produced(0))), {gap}), {produced(0)}));
    CHECK(ui::production_icons(v, 1).slots ==
          cat(cat({produced(1, true)}, times(6, produced(1))), {icon(IconStyle::imported, 1), gap, gap}));
    // No split recorded (industry, research): the whole output; the gap after it is always there.
    v = {};
    v.production[2] = {.total = 12, .spent = 0, .net = 0};
    CHECK(ui::production_icons(v, 2).slots == std::vector<IconSlot>{produced(2, true), produced(2), produced(2), gap});
    CHECK(ui::production_icons(v, 2).squeeze_count == 3);
    CHECK(ui::production_icons({}, 2).slots == std::vector<IconSlot>{gap});
    // Food short of the upkeep: only the output is bright; shipped-in food (net > 0) is drawn dim after the gap.
    v = {};
    v.production[0] = {.total = 2, .spent = 4, .net = 0};
    CHECK(ui::production_icons(v, 0).slots == cat(times(2, produced(0)), {gap}));  // verified (pop 4, 2 made)
    v.production[0] = {.total = 3, .spent = 4, .net = 1};
    CHECK(ui::production_icons(v, 0).slots ==
          cat(cat(times(3, produced(0)), {gap}), {icon(IconStyle::imported, 0)}));  // verified
    // What the shipment still leaves missing is drawn outlined (hypothesis: not seen in a capture).
    v.production[0] = {.total = 1, .spent = 4, .net = 1};
    CHECK(
        ui::production_icons(v, 0).slots ==
        cat(cat(cat({produced(0), gap}, {icon(IconStyle::imported, 0)}), times(2, icon(IconStyle::shortage, 0))), {}));
    // A race with industry upkeep: the food row shows the industry used up as industry icons, the industry row the
    // output left after it (verified).
    v = {};
    v.production[0] = {.total = 5, .spent = 4, .net = -1};
    v.production[1] = {.total = 11, .spent = 4, .net = 4};
    CHECK(ui::production_icons(v, 0).slots ==
          cat(cat(cat(times(4, produced(0)), times(4, produced(1))), {gap, gap}), {produced(0)}));
    CHECK(ui::production_icons(v, 1).slots == cat(times(7, produced(1)), {gap}));
}

TEST_CASE("production rows: a surplus above 128 is drawn once with the whole value, twice by its low byte (#2254)",
          "[ui][colony]") {
    // The icons a row stands for: a ten icon counts ten.
    const auto value = [](const ui::ProductionIcons& icons) {
        int sum = 0;
        for (const ui::IconSlot& slot : icons.slots) {
            sum += slot.style == ui::IconStyle::gap ? 0 : (slot.ten ? 10 : 1);
        }
        return sum;
    };
    struct Row {
        std::size_t kind;
        int total;
        int kept;
        bool doubled;  // by the low byte: the whole output, then the surplus once more
    };
    for (const Row r : {Row{0, 200, 128, false}, Row{0, 200, 129, true}, Row{0, 200, 180, true}, Row{0, 300, 256, true},
                        Row{0, 300, 257, false}, Row{3, 160, 150, true}}) {
        CAPTURE(r.kind, r.total, r.kept);
        sim::ColonyView v;
        v.production[r.kind] = {.total = static_cast<std::uint16_t>(r.total),
                                .spent = static_cast<std::uint8_t>(r.total - r.kept > 255 ? 255 : r.total - r.kept),
                                .net = static_cast<std::int16_t>(-r.kept)};
        CHECK(value(ui::production_icons(v, r.kind)) == (r.doubled ? r.total + r.kept : r.total));
        v.whole_net = true;
        CHECK(value(ui::production_icons(v, r.kind)) == r.total);
    }
    // The squeeze counts the icons that are drawn: 2 tens eaten, 18 tens kept, one for the gap.
    sim::ColonyView v;
    v.production[0] = {.total = 200, .spent = 20, .net = -180};
    CHECK(ui::production_icons(v, 0).squeeze_count == 20 + 18 + 1);
    v.whole_net = true;
    CHECK(ui::production_icons(v, 0).squeeze_count == 2 + 18 + 1);
}

namespace {

// A colony with a bit of everything the screen draws.
sim::ColonyView drawn_colony() {
    sim::ColonyView v = view_of(2, {1, 5, 3, 41}, 7);
    v.planet_type = 5;
    v.scenery = 1;
    v.owner_race = 1;
    v.government = 2;
    v.pops = {{.race = 1, .job = 0, .employed = true, .conquered = false},
              {.race = 1, .job = 1, .employed = true, .conquered = false},
              {.race = 1, .job = 1, .employed = true, .conquered = true},
              {.race = 1, .job = 2, .employed = false, .conquered = false}};
    v.production[3] = {.total = 15, .spent = 3, .net = -12};
    v.production[0] = {.total = 2, .spent = 2, .net = 0};
    return v;
}

// The panel is the darkened background: in the synthetic palette colour n + 64 equals n, the mix finds 64 for black.
constexpr std::uint8_t kDarkBlack = 64;

}  // namespace

TEST_CASE("colony screen: layers, places and palette", "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-art"));
    ui::Assets assets(files);
    const sim::ColonyView view = drawn_colony();
    auto art = ui::load_colony_screen_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    s.fill(9);  // another screen's leftovers: the colony screen is opaque
    ui::draw_colony_screen(s, **art);
    const auto& px = s.pixels();
    // stars (under the panel at half their brightness), then the backdrop of planet type 5 scenery 1 = entry 16
    CHECK(px.at({10, 10}) == 10);
    CHECK(px.at({5, 200}) == 150 + 16);
    CHECK(px.at({300, 300}) == 0);
    // palette: base palette 1, stars colour 0, backdrop colour 1
    CHECK(s.palette()[7] == formats::Vga6{1, 2, 3});
    CHECK(s.palette()[0] == formats::Vga6{0, 0, 0});
    CHECK(s.palette()[1] == formats::Vga6{63, 0, 0});
    // an unemployed pop switches the panel frame to entry 6
    CHECK(px.at({0, 0}) == 81);
    // buildings: marker pixel of the cell's sprite. Colony 2, ids 1 and 5 and 7 / 3 houses: see the golden grid above.
    //   building 5 at cell (4,4): BLDG0 entry 28 + 4 * 36
    CHECK(px.at({10 * 28 + 0, 200 + 3 * 4}) == 125);
    //   building 1 at cell (3,2): frame 15, BLDG0 entry 15
    CHECK(px.at({10 * 15 + 0, 200}) == 121);
    //   picture id 41 at cell (3,3): odd column, frame 3 * 6 + 5 - 3 = 20, idv 40 = BLDG4 entry 20
    CHECK(px.at({10 * 20 + 4, 200}) == 120 + 40 + 1);
    // satellites 3 (anim 7 = entry 16) and 41 (anim 0 = entry 9): the first on the centre line, the next 50 px left
    CHECK(px.at({295, 162}) == 207);
    CHECK(px.at({245, 162}) == 200);
    // pops: RACEICON race 1: farmer = 14 at (310,62); workers 16 at (310,92) and the conquered one (entry 25) at 340
    CHECK(px.at({310, 62}) == 114);
    CHECK(px.at({310, 92}) == 116);
    CHECK(px.at({340, 92}) == 125);
    CHECK(px.at({310, 122}) == kDarkBlack);  // the unemployed scientist is not shown
    // production: BC row (y 32): 3 units, gap, ten, 2 units from x 128, pitch 20; food row (y 64): two units
    CHECK(px.at({128, 32}) == 43);
    CHECK(px.at({168, 32}) == 43);
    CHECK(px.at({188, 32}) == kDarkBlack);
    CHECK(px.at({208, 32}) == 47);
    CHECK(px.at({248, 32}) == 43);
    CHECK(px.at({128, 64}) == 40);
    CHECK(px.at({148, 64}) == 40);
    CHECK(px.at({168, 64}) == kDarkBlack);
    // government icon 19 + 2, buttons
    CHECK(px.at({310, 32}) == 62);
    CHECK(px.at({519, 123}) == 82);
    CHECK(px.at({556, 459}) == 83);
    CHECK(px.at({556, 427}) == 84);
}

TEST_CASE("colony screen: no unemployed pop keeps frame 5, an officer hides the LEADERS button", "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-officer"));
    ui::Assets assets(files);
    sim::ColonyView view = drawn_colony();
    view.pops.pop_back();
    view.officer_assigned = true;
    auto art = ui::load_colony_screen_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art);
    CHECK(s.pixels().at({0, 0}) == 80);
    CHECK(s.pixels().at({556, 427}) == 0);
}

TEST_CASE("colony screen: LEADERS, or the portrait of the leader in its place, opens the leaders screen",
          "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-leaders"));
    ui::Assets assets(files);
    for (const bool assigned : {false, true}) {
        sim::ColonyView view = drawn_colony();
        view.officer_assigned = assigned;
        view.colony = 7;
        auto art = ui::load_colony_screen_art(assets, view);
        REQUIRE(art);
        ui::ColonyScreen screen(view, *art);
        openmoo2::test::walk_held(screen);
        std::vector<int> opened;
        screen.set_actions({.leaders = [&](std::uint16_t colony) {
            opened.push_back(colony);
            return ui::Transition::stay();
        }});
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {556, 427};
        screen.handle(e);
        CHECK(opened == std::vector<int>{7});
        e.pos = {552, 360};  // only the portrait
        screen.handle(e);
        CHECK(opened.size() == (assigned ? 2U : 1U));
    }
}

TEST_CASE("colony screen: missing pictures are errors naming the archive", "[ui][colony]") {
    const auto dir = test::make_colony_data("openmoo2-colony-missing");
    std::filesystem::remove(dir / "PLANETS.LBX");
    content::DataFiles files(dir);
    ui::Assets assets(files);
    auto art = ui::load_colony_screen_art(assets, drawn_colony());
    REQUIRE_FALSE(art);
    CHECK(art.error().find("PLANETS.LBX") != std::string::npos);
}

TEST_CASE("colony screen: RETURN, Enter and Escape go back, nothing else changes anything", "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-input"));
    ui::Assets assets(files);
    auto art = ui::load_colony_screen_art(assets, drawn_colony());
    REQUIRE(art);
    ui::ColonyScreen screen(drawn_colony(), *art);
    CHECK(screen.opaque());
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {560, 464};  // inside the RETURN button (556,459) 20x10
    CHECK(screen.handle(click).kind == ui::Transition::Kind::pop);
    click.pos = {100, 100};
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    click.pos = {560, 464};
    click.button = ui::MouseButton::right;
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    ui::InputEvent key;
    key.key = ui::Key::enter;
    CHECK(screen.handle(key).kind == ui::Transition::Kind::pop);
    key.key = ui::Key::escape;
    CHECK(screen.handle(key).kind == ui::Transition::Kind::pop);
    key.key = ui::Key::space;
    CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
}

TEST_CASE("colony screen: leaving tells the app, once per way out (the empty-queue rule, #199)", "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-close"));
    ui::Assets assets(files);
    auto art = ui::load_colony_screen_art(assets, drawn_colony());
    REQUIRE(art);
    ui::ColonyScreen screen(drawn_colony(), *art);
    std::vector<std::uint16_t> closed;
    screen.set_close_handler([&closed](std::uint16_t colony) { closed.push_back(colony); });
    ui::InputEvent key;
    key.key = ui::Key::space;
    (void)screen.handle(key);
    CHECK(closed.empty());
    key.key = ui::Key::enter;
    (void)screen.handle(key);
    key.key = ui::Key::escape;
    (void)screen.handle(key);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {560, 464};
    (void)screen.handle(click);
    CHECK(closed.size() == 3);
}

TEST_CASE("colony screen: a production row of more than 8 icons is squeezed", "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-squeeze"));
    ui::Assets assets(files);
    sim::ColonyView view = drawn_colony();
    view.production[2] = {.total = 9, .spent = 0, .net = 0};  // research row (y 124): 9 icons, pitch 167 / 9 = 18
    view.production[1] = {.total = 8, .spent = 0, .net = 0};  // industry row (y 94): 8 icons keep pitch 20
    auto art = ui::load_colony_screen_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art);
    CHECK(s.pixels().at({128 + 18 * 8, 124}) == 42);
    CHECK(s.pixels().at({128 + 20 * 8, 124}) == kDarkBlack);  // not where an unsqueezed ninth icon would be
    CHECK(s.pixels().at({128 + 20 * 7, 94}) == 41);
}

TEST_CASE("colony screen: a population row of 8 icons is squeezed to pitch 23 (verified)", "[ui][colony]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-pop-squeeze"));
    ui::Assets assets(files);
    sim::ColonyView view = drawn_colony();
    view.pops.assign(8, {.race = 1, .job = 0, .employed = true, .conquered = false});
    auto art = ui::load_colony_screen_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art);
    CHECK(s.pixels().at({310 + 23 * 7, 62}) == 114);  // the eighth farmer, pitch 190 / 8 = 23
    CHECK(s.pixels().at({310 + 30 * 7, 62}) == kDarkBlack);
}

TEST_CASE("width change: the colony screen", "[ui][wide]") {
    content::DataFiles files(test::make_colony_data("openmoo2-colony-width"));
    ui::Assets assets(files);
    auto art = ui::load_colony_screen_art(assets, drawn_colony());
    REQUIRE(art);
    test::check_width_change([&] { return std::make_unique<ui::ColonyScreen>(drawn_colony(), *art); });
}
