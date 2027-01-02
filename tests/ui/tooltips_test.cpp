// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The texts of the tooltips (#234) and when the layer shows one. Synthetic data.
#include "openmoo2/ui/tooltips.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <string>
#include <string_view>

#include "../sim/economy_support.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/comfort_layer.hpp"
#include "openmoo2/ui/units.hpp"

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
    e.freighters_to_scrap = 13;
    e.research = 44;
    e.command_points = 7;
    e.command_used = 5;
    for (const std::int32_t width : {640, 854}) {
        const std::int32_t x = width - 60;
        CHECK(ui::map_panel_tooltip({x, 80}, {width, 480}, e, Language::english, 0) ==
              "Treasury: 200 BC\n-4 BC a turn\nClick: change the tax rate");
        CHECK(ui::map_panel_tooltip({x, 150}, {width, 480}, e, Language::english, 0) ==
              "Command points: 5 of 7 used\nClick: overview");
        CHECK(ui::map_panel_tooltip({x, 230}, {width, 480}, e, Language::german, 1) == "Nahrung: +3 pro Spielzug");
        CHECK(ui::map_panel_tooltip({x, 300}, {width, 480}, e, Language::german, 1) ==
              "Frachter: 10 von 13 frei\nKlick: einige verschrotten");
        CHECK(
            ui::map_panel_tooltip({x, 380}, {width, 480}, e, Language::english, 0).starts_with("Research: 44 points"));
        CHECK(ui::map_panel_tooltip({x, 30}, {width, 480}, e, Language::english, 0).empty());   // the stardate
        CHECK(ui::map_panel_tooltip({x, 450}, {width, 480}, e, Language::english, 0).empty());  // TURN
        CHECK(ui::map_panel_tooltip({300, 80}, {width, 480}, e, Language::english, 0).empty());
    }
    e.show_tax_rate = true;  // #701
    e.tax_rate = 30;
    CHECK(ui::map_panel_tooltip({580, 80}, {640, 480}, e, Language::english, 0) ==
          "Treasury: 200 BC\n-4 BC a turn\nTax rate: 30%\nClick: change the tax rate");
    CHECK(ui::map_panel_tooltip({580, 80}, {640, 480}, e, Language::german, 1).ends_with("Klick: Steuersatz ändern"));
}

TEST_CASE("tooltips: large numbers of the map's boxes have their thousands set apart (#1843)", "[ui][comforts]") {
    sim::MapValues e;
    e.treasury = 1234567;
    e.income = -1234;
    e.food = 2500;
    e.research = 12000;
    const auto tip = [&e](std::int32_t y, unsigned data) {
        return ui::map_panel_tooltip({580, y}, {640, 480}, e, Language::english, data);
    };
    CHECK(tip(80, 0).starts_with("Treasury: 1,234,567 BC\n-1,234 BC a turn\n"));
    CHECK(tip(80, 1).starts_with("Treasury: 1 234 567 MC\n-1 234 MC a turn\n"));
    CHECK(tip(230, 0) == "Food: +2,500 a turn");
    CHECK(tip(380, 0).starts_with("Research: 12,000 points"));
    e.income = 0;
    CHECK(tip(80, 0).find("\n+0 BC a turn\n") != std::string::npos);
}

TEST_CASE("tooltips: money has the unit of the box, whatever the program's language (#885)", "[ui][comforts]") {
    sim::MapValues e;
    e.treasury = 200;
    e.income = -4;
    const sim::ColonyView v = colony();
    sim::ColoniesListView list;
    list.rows.resize(1);
    list.rows[0].colony = 7;
    list.rows[0].view = v;
    ui::ColoniesListState state;
    state.order = {0};
    state.selected = 7;
    for (const unsigned data : {0U, 1U}) {
        const std::string unit{data == 1 ? "MC" : "BC"};
        CHECK(ui::money_unit(data) == unit);  // what the map's box shows
        for (const Language language : {Language::english, Language::german}) {
            const bool de = language == Language::german;
            INFO("data " << data << ", program " << (de ? "German" : "English"));
            CHECK(ui::map_panel_tooltip({580, 80}, {640, 480}, e, language, data)
                      .starts_with(de ? "Staatskasse: 200 " + unit + "\n-4 " + unit + " pro Spielzug\n"
                                      : "Treasury: 200 " + unit + "\n-4 " + unit + " a turn\n"));
            const std::string money = de ? "Geld: 12 " + unit + " eingenommen, 3 " + unit + " Unterhalt"
                                         : "Money: 12 " + unit + " earned, 3 " + unit + " upkeep";
            CHECK(ui::colony_tooltip({150, 40}, v, language, data).starts_with(money + "\n"));
            CHECK(ui::colonies_list_tooltip({150, 405}, state, list, language, data) == money);
        }
    }
}

TEST_CASE("units: one word for each language of the data (#885)", "[ui][comforts]") {
    constexpr std::array<std::string_view, 5> kResearch{"RP", "FP", "PR", "PI", "PR"};
    for (unsigned data = 0; data < kResearch.size(); ++data) {
        CHECK(ui::research_unit(data) == kResearch[data]);
        CHECK(ui::money_unit(data) == (data == 1 ? "MC" : "BC"));
    }
    CHECK(ui::research_unit(9) == "RP");  // unknown: English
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

TEST_CASE("tooltips: one research point is one point", "[ui][comforts]") {
    sim::MapValues one{};
    one.research = 1;
    CHECK(ui::map_panel_tooltip({580, 380}, {640, 480}, one, Language::english, 0)
              .starts_with("Research: 1 point a turn"));
    CHECK(ui::map_panel_tooltip({580, 380}, {640, 480}, one, Language::german, 1)
              .starts_with("Forschung: 1 Punkt pro Spielzug"));
}

TEST_CASE("tooltips: the rows of the colony screen", "[ui][comforts]") {
    const sim::ColonyView v = colony();
    CHECK(ui::colony_tooltip({150, 40}, v, Language::english, 0) ==
          "Money: 12 BC earned, 3 BC upkeep\nClick: how it adds up");
    CHECK(ui::colony_tooltip({150, 70}, v, Language::english, 0) == "Food: 16 made, 15 eaten\nClick: how it adds up");
    // 9 are left of 11: the colony's number comes after the pollution (#1701).
    CHECK(ui::colony_tooltip({150, 100}, v, Language::english, 0) ==
          "Industry: 11 made\n2 lost to pollution\n9 left to build with\nClick: how it adds up");
    CHECK(ui::colony_tooltip({150, 130}, v, Language::german, 1) ==
          "Forschung: 5 Punkte\nKlick: wie es zustande kommt");
    const auto wide = ui::ColonyPlaces::for_width(1066);
    CHECK(ui::colony_tooltip({290 + wide.colonists_x(), 70}, v, Language::english, 0, wide)
              .starts_with("Food: 16 made, 15 eaten"));
    CHECK(ui::colony_tooltip({320 + wide.colonists_x(), 70}, v, Language::english, 0, wide) ==
          ui::colony_tooltip({320, 70}, v, Language::english, 0));
    CHECK(ui::colony_tooltip({320, 70}, v, Language::english, 0) == "Farmers: 2");  // the unemployed one does not count
    CHECK(ui::colony_tooltip({320, 130}, v, Language::english, 0) == "Scientists: 1");
    CHECK(ui::colony_tooltip({320, 300}, v, Language::english, 0).empty());
}

// The click is named where it opens the box: with every freighter carrying food, too, but not when settlers have them
// all, when there are none, or when some are missing.
TEST_CASE("tooltips: the freighters name their click only when it scraps some (#2382)", "[ui][comforts]") {
    struct Case {
        std::int16_t owned, free;
        std::int32_t to_scrap;
        bool named;
    };
    for (const Case& c : {Case{5, 2, 5, true}, Case{5, 0, 5, true}, Case{5, 0, 0, false}, Case{0, 0, 0, false},
                          Case{5, -3, 5, false}}) {
        CAPTURE(c.owned, c.free, c.to_scrap);
        sim::MapValues v;
        v.freighters = c.owned;
        v.freighters_free = c.free;
        v.freighters_to_scrap = c.to_scrap;
        CHECK(ui::map_panel_tooltip({580, 300}, {640, 480}, v, Language::english, 0).ends_with("\nClick: scrap some") ==
              c.named);
        CHECK(ui::map_panel_tooltip({580, 300}, {640, 480}, v, Language::german, 1)
                  .ends_with("\nKlick: einige verschrotten") == c.named);
    }
}

TEST_CASE("tooltips: the morale faces of the colony screen have a number and name their click (#2382)",
          "[ui][comforts]") {
    sim::ColonyView v = colony();
    CHECK(ui::colony_tooltip({320, 40}, v, Language::english, 0, {}, 3) == "Morale: +15%\nClick: how it adds up");
    CHECK(ui::colony_tooltip({320, 40}, v, Language::german, 1, {}, -2) ==
          "Moral: -10 %\nKlick: wie es zustande kommt");
    CHECK(ui::colony_tooltip({320, 40}, v, Language::english, 0).empty());  // not known
    const auto wide = ui::ColonyPlaces::for_width(1066);
    CHECK(ui::colony_tooltip({320 + wide.colonists_x(), 40}, v, Language::english, 0, wide, 3).starts_with("Morale: "));
    v.government = 6;  // knows no morale
    CHECK(ui::colony_tooltip({320, 40}, v, Language::english, 0, {}, 0).starts_with("Morale: -\n"));
}

TEST_CASE("tooltips: food and freighters that are missing are called missing (#1764)", "[ui][comforts]") {
    sim::ColonyView v;
    v.production[0] = {.total = 0, .spent = 4, .net = 0};
    CHECK(ui::production_line(v, 0, Language::english, 0) == "Food: 0 made, 4 needed, 4 missing");
    v.production[0] = {.total = 1, .spent = 4, .net = 2};
    CHECK(ui::production_line(v, 0, Language::german, 1) == "Nahrung: 1 erzeugt, 4 benötigt, 1 fehlt, 2 geliefert");
    v.production[0] = {.total = 9, .spent = 4, .net = -5};  // what an exporter does not eat it gives away
    CHECK(ui::production_line(v, 0, Language::english, 0) == "Food: 9 made, 4 eaten");
    v.production[0] = {.total = 0, .spent = 0, .net = -5};  // a blackout: what was given away the turn before
    CHECK(ui::production_line(v, 0, Language::english, 0) == "Food: 0 made, 0 eaten");
    sim::MapValues m;
    m.freighters = 5;
    m.freighters_free = -3;
    const render::Size canvas{640, 480};
    CHECK(ui::map_panel_tooltip({580, 300}, canvas, m, Language::english, 0) == "Freighters: 3 missing");
    CHECK(ui::map_panel_tooltip({580, 300}, canvas, m, Language::german, 1) == "Frachter: 3 fehlen");
}

TEST_CASE("tooltips: the industry adds up from what is made to what is left (#1701)", "[ui][comforts]") {
    sim::ColonyView v;
    v.production[1] = {.total = 9, .spent = 0, .net = 0};
    CHECK(ui::production_line(v, 1, Language::english, 0) == "Industry: 9 made");
    v.pollution = 2;
    v.replicated = 3;
    v.replicator_industry = 2;
    v.industry_taxed = 4;
    v.production[1].spent = 1;
    CHECK(
        ui::production_line(v, 1, Language::english, 0) ==
        "Industry: 21 made\n2 lost to pollution\n6 turned into 3 food\n4 paid as tax\n1 upkeep\n8 left to build with");
    CHECK(ui::production_line(v, 1, Language::german, 1) ==
          "Industrie: 21 erzeugt\n2 durch Verschmutzung verloren\n6 in 3 Nahrung umgewandelt\n4 als Steuer gezahlt\n"
          "1 Unterhalt\n8 bleiben zum Bauen");
    v.replicator_industry = 5;  // the price of a mod (#2943)
    CHECK(ui::production_line(v, 1, Language::english, 0).find("30 made\n2 lost to pollution\n15 turned into 3 food") !=
          std::string::npos);
    // Less than the upkeep: what is missing.
    sim::ColonyView poor;
    poor.production[1] = {.total = 1, .spent = 3, .net = 0};
    CHECK(ui::production_line(poor, 1, Language::english, 0) == "Industry: 1 made\n3 upkeep\n2 missing");
    CHECK(ui::production_line(poor, 1, Language::german, 1) == "Industrie: 1 erzeugt\n3 Unterhalt\n2 fehlen");
    poor.production[1].spent = 2;
    CHECK(ui::production_line(poor, 1, Language::german, 1) == "Industrie: 1 erzeugt\n2 Unterhalt\n1 fehlt");
    poor.production[1] = {.total = 3, .spent = 2, .net = 0};
    CHECK(ui::production_line(poor, 1, Language::german, 1) == "Industrie: 3 erzeugt\n2 Unterhalt\n1 bleibt zum Bauen");
    // A blackout: the record keeps the pollution of the turn before, nothing is made and nothing is lost.
    sim::ColonyView dark;
    dark.pollution = 5;
    dark.at_rest = true;
    CHECK(ui::production_line(dark, 1, Language::english, 0) == "Industry: 0 made");
    // No blackout: pollution took all of it, as a mod can have it (#3031).
    dark.at_rest = false;
    CHECK(ui::production_line(dark, 1, Language::english, 0) ==
          "Industry: 5 made\n5 lost to pollution\n0 left to build with");
    CHECK(ui::production_line(dark, 1, Language::german, 1) ==
          "Industrie: 5 erzeugt\n5 durch Verschmutzung verloren\n0 bleiben zum Bauen");
}

// The colonies of the generated cases with a tax and with building 16, against the same colonies without anything that
// takes industry away: what the tooltip calls "made" is what they make then.
TEST_CASE("tooltips: \"made\" is the industry before pollution, food and tax (#1701)", "[ui][comforts][economy]") {
    constexpr int kTaxPercent = 0x31, kBuildings = 0x136, kFoodMaker = 16, kNoPollution = 13;
    const sim::EconomyRules rules = sim::test::classic_economy_rules();
    int polluted = 0;
    int replicated = 0;
    int taxed = 0;
    for (const auto& c : sim::economy_cases::all()) {
        const auto calculated = [&](bool takes) {
            sim::EconomyState s = sim::test::make_state(c);
            for (int p = 0; p < s.num_players; ++p) {
                s.players.w8(p, kTaxPercent, takes ? 30 : 0);
            }
            for (int col = 0; col < s.num_colonies; ++col) {
                s.colonies.w8(col, kBuildings + kFoodMaker, takes ? 1 : 0);
                s.colonies.w8(col, kBuildings + kNoPollution, takes ? 0 : 1);
            }
            sim::Economy(s, rules).all_colony_calculations();
            return s;
        };
        sim::EconomyState with = calculated(true);
        sim::EconomyState without = calculated(false);
        const sim::Economy economy(with, rules);
        for (const int col : economy.live_colonies()) {
            if (with.colonies.u8(col, 0x0A) == 0 || economy.production_blackout(col)) {
                continue;
            }
            INFO(c.name << " colony " << col);
            sim::ColonyView v;
            v.production[1].total = static_cast<std::uint16_t>(with.colonies.u16(col, 0xE9));
            v.production[1].spent = static_cast<std::uint8_t>(with.colonies.u8(col, 0xF0));
            v.pollution = static_cast<std::int16_t>(with.colonies.i16(col, 0x08));
            v.replicated = static_cast<std::uint8_t>(with.colonies.u8(col, 0x114));
            v.replicator_industry = rules.replicator_industry;
            v.industry_taxed = static_cast<std::int16_t>(with.colonies.i16(col, 0x127));
            polluted += v.pollution > 0 ? 1 : 0;
            replicated += v.replicated > 0 ? 1 : 0;
            taxed += v.industry_taxed > 0 ? 1 : 0;
            const std::string first = std::format("Industry: {} made", without.colonies.i16(col, 0xE9));
            const std::string text = ui::production_line(v, 1, Language::english, 0);
            CHECK(text.substr(0, text.find('\n')) == first);
        }
    }
    CHECK(polluted > 0);
    CHECK(replicated > 0);
    CHECK(taxed > 0);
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
    CHECK(ui::colonies_list_tooltip({150, 40}, state, list, Language::english, 0) ==
          "Farmers: 2\nFood: 16 made, 15 eaten");
    CHECK(ui::colonies_list_tooltip({400, 40}, state, list, Language::english, 0) ==
          "Scientists: 1\nResearch: 5 points");
    CHECK(ui::colonies_list_tooltip({150, 70}, state, list, Language::english, 0) ==
          "Farmers: 0\nFood: 0 made, 0 eaten");
    CHECK(ui::colonies_list_tooltip({150, 100}, state, list, Language::english, 0).empty());  // no third colony
    CHECK(ui::colonies_list_tooltip({150, 405}, state, list, Language::english, 0) ==
          "Money: 12 BC earned, 3 BC upkeep");
    state.selected = -1;
    CHECK(ui::colonies_list_tooltip({150, 405}, state, list, Language::english, 0).empty());
    state.summary = true;  // the planet's box lies over the rows (#2206)
    CHECK(ui::colonies_list_tooltip({150, 40}, state, list, Language::english, 0).empty());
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
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::english, 0, layout) == "Morale: +20%");
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::german, 0, layout) == "Moral: +20 %");
    list.government = 6;
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::english, 0, layout) == "Morale: -");
    CHECK(ui::colonies_list_tooltip(at, state, list, Language::german, 0, layout) == "Moral: -");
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
