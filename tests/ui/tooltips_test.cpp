// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The texts of the tooltips (#234) and when the layer shows one. Synthetic data.
#include "openmoo2/ui/tooltips.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/comfort_layer.hpp"

using namespace openmoo2;

namespace {

// A made-up colony.
sim::ColonyView colony() {
    sim::ColonyView v;
    v.pops = {{.job = 0}, {.job = 0}, {.job = 2}, {.job = 0, .employed = false}};
    v.production[0] = {.total = 16, .spent = 15, .net = -1};
    v.production[1] = {.total = 9, .spent = 0, .net = 0};
    v.production[2] = {.total = 5, .spent = 0, .net = 0};
    v.production[3] = {.total = 12, .spent = 3, .net = -9};
    v.pollution = 2;
    return v;
}

}  // namespace

TEST_CASE("tooltips: the pictures of the map's panel name their figure, at any canvas width", "[ui][comforts]") {
    sim::MapValues e;
    e.treasury = 200;
    e.income = -4;
    e.food = 3;
    e.freighters = 13;
    e.freighters_free = 10;
    e.research = 44;
    e.command_points = 7;
    e.command_used = 5;
    for (const std::int32_t width : {640, 854}) {
        const std::int32_t x = width - 60;
        CHECK(ui::map_panel_tooltip({x, 80}, {width, 480}, e, Language::english) == "Treasury: 200 BC\n-4 BC a turn");
        CHECK(ui::map_panel_tooltip({x, 150}, {width, 480}, e, Language::english) == "Command points: 5 of 7 used");
        CHECK(ui::map_panel_tooltip({x, 230}, {width, 480}, e, Language::german) == "Nahrung: +3 pro Spielzug");
        CHECK(ui::map_panel_tooltip({x, 300}, {width, 480}, e, Language::german) == "Frachtschiffe: 10 von 13 frei");
        CHECK(ui::map_panel_tooltip({x, 380}, {width, 480}, e, Language::english).starts_with("Research: 44 points"));
        CHECK(ui::map_panel_tooltip({x, 30}, {width, 480}, e, Language::english).empty());   // the stardate
        CHECK(ui::map_panel_tooltip({x, 450}, {width, 480}, e, Language::english).empty());  // TURN
        CHECK(ui::map_panel_tooltip({300, 80}, {width, 480}, e, Language::english).empty());
    }
}

TEST_CASE("tooltips: a fleet says whose it is, how many ships and when it arrives", "[ui][comforts]") {
    sim::FleetSight f;
    f.owner = 2;
    f.ships = 1;
    CHECK(ui::fleet_tooltip(f, 2, Language::english) == "Your fleet: 1 ship");
    f.ships = 4;
    f.eta = 1;
    CHECK(ui::fleet_tooltip(f, 0, Language::english) == "Foreign fleet: 4 ships\nArrives in 1 turn");
    f.eta = 6;
    CHECK(ui::fleet_tooltip(f, 2, Language::german) == "Eigene Flotte: 4 Schiffe\nAnkunft in 6 Spielzügen");
}

TEST_CASE("tooltips: the rows of the colony screen", "[ui][comforts]") {
    const sim::ColonyView v = colony();
    CHECK(ui::colony_tooltip({150, 40}, v, Language::english) == "Money: 12 BC earned, 3 BC upkeep");
    CHECK(ui::colony_tooltip({150, 70}, v, Language::english) == "Food: 16 made, 15 eaten");
    CHECK(ui::colony_tooltip({150, 100}, v, Language::english) == "Industry: 9 made\n2 lost to pollution");
    CHECK(ui::colony_tooltip({150, 130}, v, Language::german) == "Forschung: 5 Punkte");
    const auto wide = ui::ColonyPlaces::for_width(1066);
    CHECK(ui::colony_tooltip({290 + wide.colonists_x(), 70}, v, Language::english, wide) == "Food: 16 made, 15 eaten");
    CHECK(ui::colony_tooltip({320 + wide.colonists_x(), 70}, v, Language::english, wide) ==
          ui::colony_tooltip({320, 70}, v, Language::english));
    CHECK(ui::colony_tooltip({320, 70}, v, Language::english) == "Farmers: 2");  // the unemployed one does not count
    CHECK(ui::colony_tooltip({320, 130}, v, Language::english) == "Scientists: 1");
    CHECK(ui::colony_tooltip({320, 300}, v, Language::english).empty());
}

TEST_CASE("tooltips: the colonies list follows its scroll position", "[ui][comforts]") {
    sim::ColoniesListView list;
    list.rows.resize(2);
    list.rows[0].colony = 4;
    list.rows[1].colony = 7;
    list.rows[1].view = colony();
    ui::ColoniesListState state;
    state.order = {1, 0};
    state.selected = 7;
    CHECK(ui::colonies_list_tooltip({150, 40}, state, list, Language::english) ==
          "Farmers: 2\nFood: 16 made, 15 eaten");
    CHECK(ui::colonies_list_tooltip({400, 40}, state, list, Language::english) == "Scientists: 1\nResearch: 5 points");
    CHECK(ui::colonies_list_tooltip({150, 70}, state, list, Language::english) == "Farmers: 0\nFood: 0 made, 0 eaten");
    CHECK(ui::colonies_list_tooltip({150, 100}, state, list, Language::english).empty());  // no third colony
    CHECK(ui::colonies_list_tooltip({150, 405}, state, list, Language::english) == "Money: 12 BC earned, 3 BC upkeep");
    state.selected = -1;
    CHECK(ui::colonies_list_tooltip({150, 405}, state, list, Language::english).empty());
}

TEST_CASE("tooltips: no morale under a government without it, as in the column", "[ui][comforts][wide]") {
    sim::ColoniesListView list;
    list.rows.resize(1);
    list.rows[0].morale = 4;
    ui::ColoniesListState state;
    state.order = {0};
    const ui::ColoniesListLayout layout = ui::ColoniesListLayout::for_width(1280);
    const ui::ColoniesListLayout::Column* const column = layout.column(ui::ColonyColumn::morale);
    REQUIRE(column != nullptr);
    const render::Point at{column->x + 5, 40};
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::english, layout) == "Morale: +20%");
    list.government = 6;
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::english, layout) == "Morale: -");
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::german, layout) == "Moral: -");
}

TEST_CASE("tooltips: shown after the pointer has rested, gone with another text, a key or a click", "[ui][comforts]") {
    ui::ComfortLayer layer;
    layer.set_source([](render::Point at) { return at.x < 100 ? std::string{"left"} : std::string{}; });
    layer.pointer({10, 10});
    for (int i = 1; i < ui::kTooltipDelayTicks; ++i) {
        layer.tick();
    }
    CHECK(layer.shown_tooltip().empty());
    layer.tick();
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({20, 10});  // still the same thing
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({200, 10});
    CHECK(layer.shown_tooltip().empty());
    layer.pointer({10, 10});
    layer.message("saved");
    layer.dismiss();
    CHECK(layer.shown_message().empty());
    for (int i = 0; i < 2 * ui::kTooltipDelayTicks; ++i) {
        layer.tick();
    }
    CHECK(layer.shown_tooltip().empty());  // not again before the pointer moves
}
