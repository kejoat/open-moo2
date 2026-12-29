// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The second group of overlays (#170): each changes only its own places and nothing while it is off. Synthetic data:
// a font whose printable characters are 3 x 3 blocks.
#include "openmoo2/ui/more_overlays.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "galaxy_fixture.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/fleet_figures.hpp"
#include "openmoo2/ui/fleets_panel.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/score_screen.hpp"

using namespace openmoo2;

namespace {

// Fonts whose glyphs are solid blocks.
render::FontSet block_font() {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 5;
        face.hspace = 1;
        for (std::size_t code = 33; code < 127; ++code) {
            face.advance[code] = 3;
            for (std::int16_t y = 0; y < 3; ++y) {
                for (std::int16_t x = 0; x < 3; ++x) {
                    face.glyphs[code].push_back({.x = x, .y = y, .slot = 1});
                }
            }
        }
    }
    return fonts;
}

// The smallest rectangle that holds every changed pixel; w = 0 when nothing changed.
render::Rect changed(ui::Surface& a, ui::Surface& b) {
    std::int32_t x1 = 9999;
    std::int32_t y1 = 9999;
    std::int32_t x2 = -1;
    std::int32_t y2 = -1;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (a.pixels().at({x, y}) != b.pixels().at({x, y})) {
                x1 = std::min(x1, x);
                y1 = std::min(y1, y);
                x2 = std::max(x2, x);
                y2 = std::max(y2, y);
            }
        }
    }
    return x2 < 0 ? render::Rect{} : render::Rect{x1, y1, x2 - x1 + 1, y2 - y1 + 1};
}

// A surface whose palette has greys and the three mark colours, filled with a colour no overlay uses.
void prepare(ui::Surface& s) {
    formats::Vga6Palette palette{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        palette[i] = {v, v, v};
    }
    palette[100] = {16, 52, 16};
    palette[101] = {58, 52, 12};
    palette[102] = {60, 14, 10};
    palette[200] = {5, 10, 60};
    s.set_palette(palette);
    s.clear_clip();
    s.pixels().fill_rect({0, 0, 640, 480}, 200);
}

}  // namespace

TEST_CASE("more overlays: the marks of a star stay beside it and nothing is drawn while they are off",
          "[ui][overlay]") {
    ui::GalaxyMapArt art;
    art.fonts = std::make_shared<render::FontSet>(block_font());
    sim::GalaxyView view;
    view.stars.push_back({.x = 300, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    view.stars.push_back({.x = 600, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    view.stars[0].name_tone = sim::NameTone::owner;
    view.stars[0].explored = true;
    view.stars[1].name_tone = sim::NameTone::hidden;
    const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    const render::Point own = viewport.to_screen(300, 300);
    const render::Point far = viewport.to_screen(600, 300);
    ui::MapOverlays overlays;
    overlays.data.colonies = {{.colonies = 1, .idle = 0, .turns = 12, .growth = sim::GrowthMark::shrinking}, {}};
    const auto draw = [&](ui::Surface& s) {
        prepare(s);
        s.set_clip(ui::MapLayout{}.area());
        ui::draw_star_marks(s, art, view, viewport, overlays);
    };
    ui::Surface plain;
    prepare(plain);
    ui::Surface off;
    overlays.settings.scan_range = true;  // a layer of the first group: not drawn here
    draw(off);
    CHECK(changed(plain, off).w == 0);

    ui::Surface growth;
    overlays.settings = {.colony_state = true};
    draw(growth);
    const render::Rect mark = changed(plain, growth);
    CHECK(mark.w == 9);  // seven pixels and the outline
    CHECK(mark.x + mark.w < own.x);
    CHECK(std::abs(mark.y + mark.h / 2 - own.y) <= 2);
    CHECK(growth.pixels().at({mark.x + 1, mark.y + 1}) == 102);  // red: the colony shrinks

    ui::Surface work;
    overlays.settings = {.production = true};
    draw(work);
    const render::Rect turns = changed(plain, work);
    CHECK(turns.y > own.y);
    CHECK(std::abs(turns.x + turns.w / 2 - own.x) <= 3);

    ui::Surface unknown;
    overlays.settings = {.unexplored = true};
    draw(unknown);
    const render::Rect question = changed(plain, unknown);
    CHECK(question.w == 4);  // the 3 pixel block and its shadow
    CHECK(std::abs(question.x + 2 - far.x) <= 2);
    CHECK(question.y > far.y);

    // #2221: a star known by its owner only shows its name and gets the mark under it.
    view.stars[0].explored = false;
    view.stars[1].explored = true;
    ui::Surface named;
    draw(named);
    const render::Rect under = changed(plain, named);
    CHECK(under.w == 4);
    CHECK(std::abs(under.x + 2 - own.x) <= 2);
    CHECK(under.y > question.y);
    view.stars[0].foreign_unexplored = true;  // the name stands in brackets and says it already
    ui::Surface bracket;
    draw(bracket);
    CHECK(changed(plain, bracket).w == 0);
    view.stars[0].foreign_unexplored = false;
    view.stars[0].spectral = sim::StarClass::black_hole;
    ui::Surface hole;
    draw(hole);
    CHECK(changed(plain, hole).w == 0);
}

// #890: under the name of a star at the lower edge of the window there is no room for the figures.
TEST_CASE("more overlays: the figures at a star are whole up to every edge of the map", "[ui][overlay]") {
    ui::GalaxyMapArt art;
    art.fonts = std::make_shared<render::FontSet>(block_font());
    // How many pixels the figures at one star change, and whether one of them is on the star or its name.
    struct Drawn {
        int pixels = 0;
        bool covers = false;
    };
    const auto drawn = [&](render::Size canvas, std::uint16_t scale, render::Point at, bool named, bool explored) {
        const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(scale, 1);
        const render::Point place = viewport.to_galaxy(at);
        sim::GalaxyView view;
        view.stars.push_back({.x = static_cast<std::uint16_t>(place.x),
                              .y = static_cast<std::uint16_t>(place.y),
                              .size = 0,
                              .spectral = sim::StarClass::yellow});
        view.stars[0].name = "ABCD";
        view.stars[0].name_tone = named ? sim::NameTone::owner : sim::NameTone::hidden;
        view.stars[0].explored = explored;
        ui::MapOverlays overlays;
        overlays.settings = {.unexplored = true, .colony_state = true, .production = true};
        overlays.data.colonies = {{.colonies = static_cast<std::uint8_t>(explored ? 1 : 0),
                                   .idle = 1,
                                   .turns = 12,
                                   .growth = sim::GrowthMark::shrinking}};
        ui::Surface s;
        s.set_size(canvas);
        prepare(s);
        s.pixels().fill_rect({0, 0, canvas.w, canvas.h}, 200);
        s.set_clip(ui::MapLayout::for_canvas(canvas).area());
        ui::draw_star_marks(s, art, view, viewport, overlays);
        const render::Point c = viewport.to_screen(view.stars[0].x, view.stars[0].y);
        const std::int32_t under = c.y + ui::star_sprite_width(viewport.sprite_step(), 0) / 2;
        Drawn out;
        for (std::int32_t y = 0; y < canvas.h; ++y) {
            for (std::int32_t x = 0; x < canvas.w; ++x) {
                if (s.pixels().at({x, y}) != 200) {
                    ++out.pixels;
                    const bool name = named && x >= c.x - 4 && x <= c.x + 4 && y >= under && y < under + 5;
                    out.covers = out.covers || name || (std::abs(x - c.x) <= 3 && std::abs(y - c.y) <= 3);
                }
            }
        }
        return out;
    };
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1280, 720}}) {
        const render::ClipRect area = ui::MapLayout::for_canvas(canvas).area();
        const render::Point middle{(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
        for (const int scale : {10, 15, 20, 30}) {
            // Explored, unknown, and named by its owner but unexplored (#2221).
            for (const auto [named, explored] :
                 {std::pair{true, true}, std::pair{false, false}, std::pair{true, false}}) {
                const auto of = static_cast<std::uint16_t>(scale);
                const Drawn free = drawn(canvas, of, middle, named, explored);
                REQUIRE(free.pixels > 0);
                for (std::int32_t in = 6; in <= 40; in += 2) {
                    for (const render::Point at :
                         {render::Point{middle.x, area.y2 - in}, render::Point{middle.x, area.y1 + in},
                          render::Point{area.x1 + in, middle.y}, render::Point{area.x2 - in, middle.y},
                          render::Point{area.x2 - in, area.y2 - in}, render::Point{area.x1 + in, area.y2 - in}}) {
                        const Drawn edge = drawn(canvas, of, at, named, explored);
                        INFO("canvas " << canvas.w << "x" << canvas.h << " scale " << scale << " at " << at.x << ","
                                       << at.y << " named " << named << " explored " << explored);
                        CHECK(edge.pixels == free.pixels);
                        CHECK_FALSE(edge.covers);
                    }
                }
            }
        }
    }
}

TEST_CASE("more overlays: net output in the corner of each job column", "[ui][overlay]") {
    const render::FontSet fonts = block_font();
    sim::ColoniesListView view;
    view.rows.resize(1);
    view.rows[0].view.production[0] = {.total = 3, .spent = 5};
    view.rows[0].view.production[1] = {.total = 9, .spent = 1};
    ui::ColoniesListState state;
    state.order = {0};
    ui::Surface plain;
    prepare(plain);
    ui::Surface net;
    prepare(net);
    ui::draw_net_output(net, fonts, view, state);
    const render::Rect area = changed(plain, net);
    CHECK(area.x > ui::kListPopLimit[0] - 30);
    CHECK(area.x + area.w < ui::kListPopLimit[2]);
    CHECK(area.y >= ui::kListRowTop);
    CHECK(area.y + area.h <= ui::kListRowTop + ui::kListRowPitch);
    CHECK(net.pixels().at({ui::kListPopLimit[0] - 10, ui::kListRowTop + 20}) == 102);  // red: more eaten than made
    CHECK(net.pixels().at({ui::kListPopLimit[1] - 10, ui::kListRowTop + 20}) != 102);
}

TEST_CASE("score screen: the points for time are below 0 in a long game (#1312)", "[ui][score]") {
    ui::ScoreArt art;
    art.fonts = std::make_shared<const render::FontSet>(block_font());
    const auto page = [&](int time) {
        auto s = std::make_unique<ui::Surface>();
        prepare(*s);
        sim::ScoreView view;
        view.parts.time = time;
        ui::draw_score(*s, art, view);
        return s;
    };
    // The rules keep the word of 16 bits: 65486 is -50, three signs wide and not five.
    CHECK(changed(*page(65486), *page(-50)).w == 0);
    CHECK(changed(*page(65486), *page(200)).w == 0);  // the blocks of the font are all alike
    CHECK(changed(*page(65486), *page(12345)).w > 0);
}

TEST_CASE("more overlays: distances only where an own colony exists", "[ui][overlay]") {
    const render::FontSet fonts = block_font();
    sim::PlanetsListView view;
    view.planets.resize(2);
    view.planets[0].star = 0;
    view.planets[1].star = 1;
    ui::PlanetsListState state;
    state.list.order = {0, 1};
    ui::Surface plain;
    prepare(plain);
    ui::Surface drawn;
    prepare(drawn);
    ui::draw_distances(drawn, fonts, view, state, {-1, 4});
    const render::Rect area = changed(plain, drawn);
    CHECK(area.y > ui::kPlanetRowTop + ui::kPlanetRowDelta[1]);  // the second row only
    CHECK(area.y + area.h < ui::kPlanetRowTop + ui::kPlanetRowDelta[2]);
    ui::Surface none;
    prepare(none);
    ui::draw_distances(none, fonts, view, state, {});
    CHECK(changed(plain, none).w == 0);
}

TEST_CASE("more overlays: the planets list takes new distances with a new view (#1317)", "[ui][overlay]") {
    auto art = std::make_shared<ui::PlanetsListArt>();
    art->fonts = std::make_shared<const render::FontSet>(block_font());
    sim::PlanetsListView view;
    view.planets.resize(2);
    view.planets[0].star = 0;
    view.planets[1].star = 1;
    for (sim::PlanetsListPlanet& p : view.planets) {
        p.in_range = true;
    }
    OverlaySettings on;
    on.distances = true;
    const auto picture = [](ui::PlanetsListScreen& screen) {
        auto s = std::make_unique<ui::Surface>();
        prepare(*s);
        screen.draw(*s);
        return s;
    };
    ui::PlanetsListScreen screen(view, art);
    screen.set_overlays(&on, {-1, 400});
    bool changes = false;
    screen.set_refresh([&]() -> std::optional<ui::PlanetsListScreen::Update> {
        if (!changes) {
            return std::nullopt;
        }
        changes = false;
        return ui::PlanetsListScreen::Update{.view = view, .art = art, .parsecs = {3, 4}};
    });
    ui::PlanetsListScreen opened(view, art);
    opened.set_overlays(&on, {3, 4});
    screen.tick();
    opened.tick();
    CHECK(changed(*picture(screen), *picture(opened)).w > 0);
    changes = true;
    screen.tick();
    opened.tick();
    CHECK(changed(*picture(screen), *picture(opened)).w == 0);
}

TEST_CASE("fleet line: an empire with a new colour is written in its own (#1316)", "[ui][overlay][fleets]") {
    ui::FleetsTexts texts;
    texts.fonts = std::make_shared<const render::FontSet>(block_font());
    texts.h = std::make_shared<const formats::StringTable>();
    texts.tech = std::make_shared<const std::vector<std::string>>(600, "SHIP");
    sim::FleetsView view;
    view.race_names.assign(13, "RACE");
    view.icons.resize(1);
    view.icons[0].owner = 0;
    view.icons[0].counts.by_hull[0] = 3;
    ui::Surface base;
    prepare(base);
    formats::Vga6Palette palette = base.palette();
    // docs/re/star-system-popup.md: the ramp of each old colour begins here, the body of the text is entry 7.
    constexpr std::array<int, 8> kRamps{73, 98, 110, 32, 62, 148, 45, 85};
    constexpr std::array<std::array<int, 3>, 8> kHues{
        {{63, 0, 0}, {63, 63, 0}, {0, 63, 0}, {60, 60, 60}, {0, 0, 63}, {50, 30, 10}, {50, 0, 50}, {63, 30, 0}}};
    for (std::size_t old = 0; old < kRamps.size(); ++old) {
        for (int shade = 0; shade < 8; ++shade) {
            const auto part = [&](std::size_t c) {
                return static_cast<std::uint8_t>(kHues[old][c] * (shade + 3) / 10);
            };
            palette[static_cast<std::size_t>(kRamps[old] + shade)] = {part(0), part(1), part(2)};
        }
    }
    ui::add_empire_colours(palette, ui::kMapEmpires);
    // The inks of the line for a picture number: every colour that is not the ground.
    const auto inks_of = [&](int picture) {
        view.icons[0].picture = static_cast<std::uint8_t>(picture);
        ui::Surface s;
        prepare(s);
        s.set_palette(palette);
        ui::draw_fleets_icon_line(s, texts, view, 0);
        std::set<int> inks;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (const int p = s.pixels().at({x, y}); p != 200) {
                    inks.insert(p);
                }
            }
        }
        return inks;
    };
    for (int colour = 0; colour < sim::kEmpireColours; ++colour) {
        const ui::EmpireInk ink(palette, ui::kMapEmpires, static_cast<std::size_t>(colour));
        const std::set<int> inks = inks_of(sim::colour_picture(colour));
        INFO("colour " << colour << ", ink " << int{ink(kRamps[ink.row()] + 7)});
        CHECK(inks.contains(ink(kRamps[ink.row()] + 7)));
        for (std::size_t old = 0; old < kRamps.size(); ++old) {
            CHECK(inks.contains(kRamps[old] + 7) == (static_cast<int>(old) == colour));
        }
    }
}

TEST_CASE("more overlays: research turns only in slots with a figure", "[ui][overlay]") {
    const render::FontSet fonts = block_font();
    ui::ResearchTurns turns{};
    ui::Surface plain;
    prepare(plain);
    ui::Surface drawn;
    prepare(drawn);
    ui::draw_research_turns(drawn, fonts, turns, Language::english);
    CHECK(changed(plain, drawn).w == 0);
    turns[3] = 12;
    ui::draw_research_turns(drawn, fonts, turns, Language::german);
    const render::Rect area = changed(plain, drawn);
    const render::Rect slot = ui::research_slot_box(ui::kResearchSlotOrigin[3]);
    CHECK(area.x >= slot.x);
    CHECK(area.y >= slot.y);
    CHECK(area.x + area.w <= slot.x + slot.w);
    CHECK(area.y + area.h <= slot.y + slot.h);
}

// #703
TEST_CASE("more overlays: the chance of a breakthrough stands left of the points, only above 0", "[ui][overlay]") {
    ui::ResearchBoxArt art;
    art.fonts = std::make_shared<const render::FontSet>(block_font());
    for (std::size_t p = 0; p < 3; ++p) {
        art.slots[p].present = true;
        art.slots[p].cost = "0 RP";
    }
    ui::Surface plain;
    prepare(plain);
    ui::Surface drawn;
    prepare(drawn);
    ui::ResearchChances chances{};
    chances[1] = 0;
    chances[5] = 40;  // an empty slot
    ui::draw_research_chances(drawn, art, {}, chances);
    CHECK(changed(plain, drawn).w == 0);
    chances[2] = 100;
    ui::draw_research_chances(drawn, art, {}, chances);
    const render::Rect area = changed(plain, drawn);
    const render::Point slot = ui::kResearchSlotOrigin[2];
    REQUIRE(area.w > 0);
    CHECK(area.y >= slot.y + ui::kResearchCostDy);
    CHECK(area.y + area.h <= slot.y + ui::kResearchTitleDy);  // the row of the points
    render::TextStyle style;
    style.font = ui::kResearchTextFont;
    CHECK(area.x == slot.x + ui::kResearchChanceLeft);  // at the left edge, however few the points are
    CHECK(area.x + area.w <= slot.x + ui::kResearchCostRight - render::text_width(*art.fonts, style, "0 RP"));
}

TEST_CASE("more overlays: the range of the ships is one outline around all supply stars", "[ui][overlay]") {
    sim::GalaxyView view;
    view.viewer = 1;
    view.stars.push_back({.x = 300, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    view.stars.push_back({.x = 360, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    ui::MapOverlays overlays;
    overlays.settings.ship_range = true;
    overlays.data.supply = {0, 1};
    overlays.data.ship_range = 4;  // 120 galaxy units
    const auto draw = [&](ui::Surface& s) {
        prepare(s);
        s.set_clip(ui::MapLayout{}.area());
        ui::draw_ship_range(s, view, viewport, overlays);
    };
    ui::Surface plain;
    prepare(plain);
    ui::Surface both;
    draw(both);
    const render::Rect all = changed(plain, both);
    const render::Point left = viewport.to_screen(300 - 120, 300);
    const render::Point right = viewport.to_screen(360 + 120, 300);
    CHECK(std::abs(all.x - left.x) <= 2);
    CHECK(std::abs(all.x + all.w - 1 - right.x) <= 2);
    // Nothing inside: the right end of the first circle lies in the second one.
    const render::Point a = viewport.to_screen(300, 300);
    const render::Point b = viewport.to_screen(360, 300);
    for (std::int32_t x = a.x - 40; x <= b.x + 40; ++x) {
        CHECK(both.pixels().at({x, a.y}) == plain.pixels().at({x, a.y}));
    }
    // An own fleet whose panel is open shows its own range, a foreign one does not.
    view.fleets.push_back({.owner = 1, .range = 6, .selected = true});
    ui::Surface fleet;
    draw(fleet);
    CHECK(changed(plain, fleet).w > all.w + 50);
    view.fleets[0].owner = 2;
    ui::Surface foreign;
    draw(foreign);
    CHECK(changed(both, foreign).w == 0);
    // No limit, no line; switched off, no line.
    overlays.data.ship_range = sim::kUnlimitedRange;
    ui::Surface unlimited;
    draw(unlimited);
    CHECK(changed(plain, unlimited).w == 0);
    overlays.data.ship_range = 4;
    overlays.settings.ship_range = false;
    ui::Surface off;
    draw(off);
    CHECK(changed(plain, off).w == 0);
}

TEST_CASE("more overlays: the figures of the shown fleet stand between the grid and the buttons", "[ui][overlay]") {
    CHECK(ui::fleet_figures_text({.speed = 4, .range = 6, .command = 8}, Language::english) ==
          "Speed 4   Range 6 pc   Command 8");
    CHECK(ui::fleet_figures_text({.speed = 4, .range = 6, .command = 8}, Language::german) ==
          "Tempo 4   Reichweite 6 pc   Kommando 8");
    CHECK(ui::fleet_figures_text({.speed = 9, .range = 383, .command = 1}, Language::german) ==
          "Tempo 9   Reichweite unbegrenzt   Kommando 1");
    const render::FontSet fonts = block_font();
    sim::FleetsView view;
    view.viewer = 0;
    view.icons.resize(1);
    view.ships.resize(1);
    view.ships[0].resize(1);
    view.ships[0][0].travel = sim::ShipTravel{.speed = 2, .range = 4, .command = 1};
    ui::FleetsState state;
    ui::Surface plain;
    prepare(plain);
    const auto draw = [&](ui::Surface& s) {
        prepare(s);
        ui::draw_fleet_figures(s, fonts, view, state, Language::english);
    };
    ui::Surface none;
    draw(none);  // no fleet shown
    CHECK(changed(plain, none).w == 0);
    state.icon = 0;
    ui::Surface own;
    draw(own);
    const render::Rect line = changed(plain, own);
    CHECK(line.x >= ui::kFleetsCellLeft);
    CHECK(line.x + line.w <= ui::kFleetsCellLeft + ui::kFleetsGridColumns * ui::kFleetsCellStepX);
    CHECK(line.y > ui::fleets_cell_at(ui::kFleetsGridShips - 1).y + ui::kFleetsCellSize - 5);
    CHECK(line.y + line.h < ui::kFleetsAllAt.y);
    view.icons[0].owner = 3;
    ui::Surface foreign;
    draw(foreign);
    CHECK(changed(plain, foreign).w == 0);
}

TEST_CASE("more overlays: the turns of an order given while the map is open (#170)", "[ui][overlay]") {
    const auto dir = test::make_galaxy_data("openmoo2-overlay-order");
    auto strings = test::galaxy_h_strings();
    strings[307] = "AB%d";  // the synthetic fonts have only these two letters
    test::write_h_strings(dir, strings);
    content::DataFiles files(dir);
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.viewer = 0;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    view.stars.push_back({.x = 600, .y = 450, .size = 0, .spectral = sim::StarClass::yellow});
    view.fleets.push_back(
        {.owner = 0, .picture = 0, .spot = sim::FleetSpot::in_transit, .x = 300, .y = 300, .selected = false});
    auto art = ui::load_galaxy_map_art(assets, view);  // no fleet has a destination yet
    REQUIRE(art);
    CHECK_FALSE((*art)->eta_format.empty());
    view.fleets[0].line_to = 1;
    view.fleets[0].route_to = 1;
    view.fleets[0].order_eta = 4;
    const auto draw = [&](bool on) {
        ui::MapOverlays overlays;
        overlays.settings.order_turns = on;
        overlays.settings.arrivals = true;  // another layer: the overlays are drawn in both pictures
        auto s = std::make_unique<ui::Surface>();
        ui::draw_galaxy_map(*s, **art, view, ui::MapViewport::whole_galaxy(15, 1), {}, &overlays);
        return s;
    };
    const auto off = draw(false);
    CHECK(changed(*off, *draw(true)).w > 0);
    view.fleets[0].order_eta = -1;
    CHECK(changed(*off, *draw(true)).w == 0);
}
