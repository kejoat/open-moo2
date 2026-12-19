// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The texts and readouts of the colony screen (issue #244) with synthetic pictures and strings
// (colony_panel_fixture.hpp). The comparison with the original's pictures: colony_screen_data_test.cpp.
#include "openmoo2/ui/colony_panel.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "colony_panel_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

ui::ColonyPanelTexts texts() {
    ui::ColonyPanelTexts t;
    t.e = std::make_shared<const formats::StringTable>(formats::StringTable{.strings = test::panel_e_strings()});
    t.h = std::make_shared<const formats::StringTable>(formats::StringTable{.strings = test::numbered('h', 400)});
    t.tech = std::make_shared<const std::vector<std::string>>(test::numbered('t', 470));
    return t;
}

sim::PopSight pop(std::uint8_t empire, std::uint8_t job, bool employed = true, bool conquered = false) {
    return {.race = 1,
            .job = job,
            .employed = employed,
            .conquered = conquered,
            .empire = empire,
            .kind = empire == 9   ? sim::PopKind::native
                    : empire == 8 ? sim::PopKind::android
                                  : sim::PopKind::ordinary};
}

sim::ColonyView colony() {
    sim::ColonyView v;
    v.colony = 2;
    v.population = 4;
    v.planet_type = 5;
    v.owner_race = 2;
    v.buildings[1] = v.buildings[5] = v.buildings[41] = true;
    v.pops = {pop(0, 0), pop(8, 1), pop(0, 1, true, true), pop(9, 0)};
    return v;
}

sim::ColonyPanelView panel() {
    sim::ColonyPanelView v;
    v.colony = 2;
    v.star_name = "A";
    v.planet_numeral = "II";
    v.focus = 1;
    v.employed = 4;
    v.growth_store = 2075;
    v.growth = 61;
    v.marines = 2;
    v.armour = 1;
    v.morale = 5;
    v.races[0] = "R0";
    v.head = {.item = -3, .cost = 100, .progress = 50, .turns = 4};
    v.planets[0] = {.present = true, .planet = 1, .planet_type = 3, .size = 4, .gravity = 2, .richness = 0};
    v.planets[2] = {.present = true, .planet = 2, .kind = 1};
    v.planets[3] = {.present = true,
                    .planet = 3,
                    .colony = 2,
                    .own = true,
                    .population = 4,
                    .max_population = 9,
                    .owner_race = "R0"};
    v.own_slot = 3;
    return v;
}

}  // namespace

TEST_CASE("colony panel: the texts are filled from the player's strings", "[ui][colony]") {
    const ui::ColonyPanelTexts t = texts();
    sim::ColonyPanelView v = panel();
    CHECK(t.title(v) == "[e601] at A II");
    v.focus = 0xFF;
    CHECK(t.title(v) == "[] at A II");
    v.planet_numeral = "I";  // the first planet has a word of its own
    CHECK(t.title(v) == "[] at A h160");
    v.settled = false;
    CHECK(t.title(v) == "lost A h160");
    CHECK(t.population(v) == "P 6,075 (+61)");
    CHECK(t.planet_line(v.planets[0]) == "e607/e721/e603/e546");
    CHECK(t.planet_line(v.planets[2]) == "{e186}");
    CHECK(t.planet_line(v.planets[3]) == "R0:::<4 of 9>");
    CHECK(t.item_name({.item = 7}) == "t302");
    CHECK(t.item_name({.item = -120, .label = "S", .refit = true}) == "e445 S");
    CHECK(t.item_name({.item = -120, .label = "S"}) == "S");
    CHECK(t.cell_name(14) == "e322");  // houses and ruins have names of their own
    CHECK(t.cell_name(8) == "e452");
    CHECK(t.building_name(8) == "t303");
    CHECK(t.garrison(v, 0) == "2 of t457");
    CHECK(t.garrison(v, 1) == "1 of t458");
}

TEST_CASE("colony panel: a colonist is named by origin, race and job", "[ui][colony]") {
    ui::ColonyPanelTexts t = texts();
    const sim::ColonyPanelView v = panel();
    CHECK(t.colonist(v, pop(0, 0)) == "|R0||e291");
    CHECK(t.colonist(v, pop(0, 1, true, true)) == "e598|R0||e557");
    CHECK(t.colonist(v, pop(9, 0)) == "|e597||e291");
    CHECK(t.colonist(v, pop(8, 2)) == "|e179||e455");
    t.language = 4;  // the Italian data names the job first
    CHECK(t.colonist(v, pop(0, 1, true, true)) == "e557|R0|e598|");
}

TEST_CASE("colony panel: pictures and order of the colonists", "[ui][colony]") {
    CHECK(ui::colonist_picture(pop(0, 2)) == 13 + 5);
    CHECK(ui::colonist_picture(pop(0, 2, false)) == 13 + 4);
    CHECK(ui::colonist_picture(pop(0, 2, true, true)) == 13 + 12);
    CHECK(ui::colonist_picture(pop(9, 0)) == 0xAA);
    CHECK(ui::colonist_picture(pop(8, 1, false)) == 0xA9);
    // natives and androids last, conquered ones after the others of their kind, then by empire number
    const std::vector<sim::PopSight> pops = {pop(9, 0), pop(8, 0), pop(3, 0, true, true),
                                             pop(1, 0), pop(0, 0), pop(0, 1)};
    CHECK(ui::colonist_order(pops) == std::vector<std::size_t>{4, 5, 3, 2, 0, 1});
}

TEST_CASE("colony panel: the garrison row", "[ui][colony]") {
    const auto few = ui::garrison_row(3, 2);
    REQUIRE(few.size() == 2);
    CHECK((few[0].count == 3 && few[0].first == 0 && few[0].slots == 3 && !few[0].numbered));
    CHECK((few[1].kind == 1 && few[1].first == 3 && few[1].slots == 2));
    const auto many = ui::garrison_row(14, 7);  // no room for 21 icons: one icon and the number each
    REQUIRE(many.size() == 2);
    CHECK((many[0].numbered && many[0].count == 14 && many[0].slots == 3));
    CHECK((many[1].numbered && many[1].first == 3));
    const auto vehicles = ui::garrison_row(0, 2);
    REQUIRE(vehicles.size() == 1);
    CHECK((vehicles[0].kind == 1 && vehicles[0].first == 0));
    CHECK(ui::garrison_row(0, 0).empty());
}

TEST_CASE("colony panel: pictures and their places", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-panel"));
    ui::Assets assets(files);
    sim::ColonyView view = colony();
    sim::ColonyPanelView numbers = panel();
    numbers.head = {.item = -110, .cost = 2000, .progress = 500, .turns = 4, .ship_picture = 7, .ship_colour = 2};
    numbers.officer = 5;
    numbers.officer_portrait = 2;
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art);
    const auto& px = s.pixels();
    // system panel: planet pictures centred at x 22, the mark of every line at x 9, the own line's mark animated
    CHECK(px.at({22, 24 + 14}) == 40 + 11 + 5 * 3 + 4);
    CHECK(px.at({22, 24 + 48 + 14}) == 40 + 0x3F);
    CHECK(px.at({9, 24 + 24 + 12}) == 40 + 0x41);
    CHECK(px.at({9, 24 + 72 + 12}) == 110);
    ui::draw_colony_screen(s, **art, {.clock = 50});
    CHECK(px.at({9, 24 + 72 + 12}) == 111);
    // garrison: race 2 infantry at slots 0 and 1, the vehicle at slot 2, standing on line 479
    CHECK(px.at({0, 474}) == 100 + 2 * 13 + 7);
    CHECK(px.at({30, 478}) == 100 + 2 * 13 + 7);
    CHECK(px.at({60, 474}) == 100 + (2 * 13 + 9) % 150);
    CHECK(px.at({0, 479}) == 0);
    // officer frame and portrait
    CHECK(px.at({544, 351}) == 86);
    CHECK(px.at({550, 357}) == 92);
    // morale 5: two good faces; -5 below: two bad ones
    CHECK(px.at({340, 35}) == 48);
    CHECK(px.at({370, 35}) == 48);
    CHECK(px.at({400, 35}) == 64);  // the darkened background
    // the ship under construction: colour 2, picture 7, centred at (578, 77) and drawn in the ship icon colours
    CHECK(px.at({578, 77}) != 0);
    // progress 500 of 2000: the back picture at frame 12, the front one 50 - 37 at 43 + 48 - 64 + 10 - 7
    CHECK(px.at({606, 43}) == 160 + 12);
    CHECK(px.at({606, 30}) == 100 + 50 - 37);

    numbers.morale = -5;
    view.government = 1;
    art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    CHECK((*art)->panel->morale.size() == 2);
    view.government = 6;  // the last pair of governments have no morale
    art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    CHECK((*art)->panel->morale.empty());
}

TEST_CASE("colony panel: what is under the pointer", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-hover"));
    ui::Assets assets(files);
    const sim::ColonyView view = colony();
    const sim::ColonyPanelView numbers = panel();
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    using Kind = ui::ColonyHover::Kind;
    const auto name = [&](render::Point at) { return ui::colony_hover_text(**art, ui::colony_hover_at(**art, at)); };
    CHECK(ui::colony_hover_at(**art, {311, 63}) == ui::ColonyHover{Kind::pop, 0, 0});
    CHECK(ui::colony_hover_at(**art, {341, 63}) == ui::ColonyHover{Kind::pop, 3, 0});
    CHECK(ui::colony_hover_at(**art, {500, 63}) == ui::ColonyHover{Kind::pop, 3, 0});  // right of all: the last one
    CHECK(ui::colony_hover_at(**art, {311, 123}).kind == Kind::none);                  // nobody works there
    CHECK(name({311, 93}) == "e598|R0||e557");
    CHECK(name({5, 476}) == "2 of t457");
    CHECK(name({65, 476}) == "1 of t458");
    CHECK(name({297, 164}) == "t" + std::to_string(295 + 41));
    CHECK(name({5, 300}).empty());
    // every building answers at the middle of its cell
    int found = 0;
    for (std::uint8_t a = 0; a < 6; ++a) {
        for (std::uint8_t b = 0; b < 6; ++b) {
            found += (*art)->layout.cell[a][b] != 0 ? 1 : 0;
        }
    }
    CHECK(found > 2);
    ui::Surface still;
    ui::draw_colony_screen(still, **art);
    ui::Surface blinking;
    ui::draw_colony_screen(blinking, **art, {.clock = 30, .hover = {Kind::pop, 0, 0}});
    CHECK(still.pixels().at({310, 62}) == 114);
    CHECK(blinking.pixels().at({310, 62}) != 114);  // darkened in every other phase
}

TEST_CASE("colony layout: the building cell under the pointer", "[ui][colony]") {
    ui::ColonyLayout layout;
    layout.cell[0][0] = 5;
    layout.cell[1][1] = 7;
    // Cell (0, 0) spans the corners (316,492) .. (316,430): middle (316, 461); cell (1, 1): middle (316, 405).
    using Cell = std::pair<std::uint8_t, std::uint8_t>;
    CHECK(ui::building_cell_at(layout, 316, 461) == Cell{0, 0});
    CHECK(ui::building_cell_at(layout, 316, 431) == Cell{0, 0});  // the box reaches 30 up, over the cell behind
    CHECK(ui::building_cell_at(layout, 316, 400) == Cell{1, 1});
    CHECK(ui::building_cell_at(layout, 250, 461) == Cell{0, 0});  // outside the box, on the cell's ground
    CHECK_FALSE(ui::building_cell_at(layout, 100, 461));
    CHECK_FALSE(ui::building_cell_at(layout, 316, 300));
}

TEST_CASE("colony screen: carried colonists are drawn at the pointer, the send button appears", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-carried"));
    ui::Assets assets(files);
    sim::ColonyView view = colony();
    view.pops[0].employed = false;
    const sim::ColonyPanelView numbers = panel();
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art, {.carrying = true, .pointer = render::Point{200, 250}});
    CHECK(s.pixels().at({200, 250}) == 50);
    CHECK(s.pixels().at({205, 240}) == 100 + 13);  // the idle picture of a farmer
    CHECK(s.pixels().at({307, 159}) == 85);
    CHECK((*art)->pops.size() == 3);
}

TEST_CASE("colony screen: the pointer chooses what is named, the clock runs with the screen", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-clock"));
    ui::Assets assets(files);
    const sim::ColonyView view = colony();
    const sim::ColonyPanelView numbers = panel();
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    ui::ColonyScreen screen(view, *art);
    ui::Surface s;
    screen.draw(s);
    CHECK(s.pixels().at({9, 24 + 72 + 12}) == 110);
    for (int k = 0; k < ui::ScreenStack::kTicksPerSecond / 2; ++k) {
        (void)screen.tick();
    }
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {311, 63};
    (void)screen.handle(move);
    screen.draw(s);
    CHECK(s.pixels().at({9, 24 + 72 + 12}) == 111);  // half a second later
    CHECK(s.pixels().at({310, 62}) != 114);
}
