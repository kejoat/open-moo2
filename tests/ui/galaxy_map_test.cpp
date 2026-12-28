// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The read-only galaxy map with synthetic pictures (galaxy_fixture.hpp): layer order, positions, clipping, palette.
#include "openmoo2/ui/galaxy_map.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/access.hpp"
#include "speed_fixture.hpp"
#include "width_change.hpp"

using namespace openmoo2;

TEST_CASE("map viewport: the whole galaxy after a load, sprite step and screen positions", "[ui][galaxy]") {
    const ui::MapViewport v = ui::MapViewport::whole_galaxy(15, 1);
    CHECK(v.scale == 15);
    CHECK(v.x == 0);
    CHECK(v.y == 0);
    CHECK(v.sprite_step() == 1);
    CHECK(v.to_screen(0, 0) == render::Point{21, 21});
    CHECK(v.to_screen(759, 600) == render::Point{527, 421});  // the far corner lands on the map window's border
    CHECK(v.to_screen(150, 151) == render::Point{121, 121});  // 1510 / 15 = 100 (truncated)

    CHECK(ui::MapViewport{.scale = 10, .x = 0, .y = 0, .zoom_cap = 1}.sprite_step() == 0);
    CHECK(ui::MapViewport{.scale = 20, .x = 0, .y = 0, .zoom_cap = 3}.sprite_step() == 2);
    CHECK(ui::MapViewport{.scale = 30, .x = 0, .y = 0, .zoom_cap = 3}.sprite_step() == 3);
    CHECK(ui::MapViewport{.scale = 30, .x = 0, .y = 0, .zoom_cap = 1}.sprite_step() == 1);  // capped
    // Left of the view: truncation toward zero as the original's signed division ((5 - 10) * 10 / 15 = -3).
    CHECK(ui::MapViewport{.scale = 15, .x = 10, .y = 0, .zoom_cap = 1}.to_screen(5, 0).x == 18);
}

namespace {

// A small made-up galaxy view.
sim::GalaxyView test_view() {
    sim::GalaxyView v;
    v.width = 759;
    v.height = 600;
    v.nebulae.push_back({.x = 90, .y = 90, .kind = 3});
    // a yellow large star, a red small star inside the nebula, a black hole, a star on the window border (hidden) and
    // one just inside it (cut by the clip)
    v.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    v.stars.push_back({.x = 96, .y = 96, .size = 2, .spectral = sim::StarClass::blue});
    v.stars.push_back({.x = 300, .y = 300, .size = 1, .spectral = sim::StarClass::black_hole});
    v.stars.push_back({.x = 0, .y = 300, .size = 0, .spectral = sim::StarClass::red});
    v.stars.push_back({.x = 2, .y = 450, .size = 0, .spectral = sim::StarClass::red});
    return v;
}

}  // namespace

TEST_CASE("galaxy map: static layers in the original's order and places", "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-art"));
    ui::Assets assets(files);
    const sim::GalaxyView view = test_view();
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    s.fill(9);  // left over from another screen: the map is opaque and starts from black
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    const auto& px = s.pixels();
    CHECK(px.at({300, 400}) == 0);
    CHECK(px.at({600, 470}) == 0);
    // starfield layers, then the frame (bar at the top, outside the map window, drawn without the map clip)
    CHECK(px.at({30, 30}) == 10);
    CHECK(px.at({40, 30}) == 11);
    CHECK(px.at({50, 30}) == 12);
    CHECK(px.at({0, 0}) == 1);
    CHECK(px.at({639, 19}) == 1);
    // palette: base palette 0 of FONTS.LBX, then the frame's palette part (colour 1 = white)
    CHECK(s.palette()[1] == formats::Vga6{63, 63, 63});
    CHECK(s.palette()[5] == formats::Vga6{5, 10, 15});
    // nebula kind 3, step 1: top-left at the converted coordinates (81, 81), 10x10
    CHECK(px.at({81, 81}) == 50 + 12 + 1);
    CHECK(px.at({90, 90}) == 50 + 12 + 1);
    // stars are drawn over the nebula, centred: class 0 size 2 + step 1 = sprite 3, 7 wide, centre (85, 85)
    CHECK(px.at({85, 85}) == 100 + 3);
    CHECK(px.at({82, 82}) == 100 + 3);
    CHECK(px.at({89, 89}) == 50 + 12 + 1);
    // class 2 size 0 + step 1 = sprite 1, 5 wide, centre (121, 121)
    CHECK(px.at({121, 121}) == 100 + 12 + 1);
    CHECK(px.at({119, 119}) == 100 + 12 + 1);
    CHECK(px.at({118, 118}) == 0);
    // black hole, step 1: 9x9 centred on (221, 221)
    CHECK(px.at({217, 217}) == 201);
    CHECK(px.at({225, 225}) == 201);
    // star centre on the border (x 21): not drawn; centre x 22: drawn, its left part cut by the map window
    CHECK(px.at({23, 221}) == 0);
    CHECK(px.at({22, 321}) == 100 + 24 + 1);
    CHECK(px.at({21, 321}) == 0);
}

TEST_CASE("galaxy map: starfield layers follow their parallax offsets, tiled", "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-parallax"));
    ui::Assets assets(files);
    const sim::GalaxyView view;
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(10, 0), {{{5, 0}, {0, 0}, {639, 0}}});
    CHECK(s.pixels().at({35, 30}) == 10);
    CHECK(s.pixels().at({30, 30}) == 0);
    CHECK(s.pixels().at({49, 30}) == 12);  // shifted by 639: its tile at -1 shows the pixel at 50 - 1
}

TEST_CASE("galaxy map: missing pictures are errors naming the archive", "[ui][galaxy]") {
    const auto dir = test::make_galaxy_data("openmoo2-galaxy-missing");
    std::filesystem::remove(dir / "STARBG.LBX");
    content::DataFiles files(dir);
    ui::Assets assets(files);
    auto art = ui::load_galaxy_map_art(assets, sim::GalaxyView{});
    REQUIRE_FALSE(art);
    CHECK(art.error().find("STARBG.LBX") != std::string::npos);
}

TEST_CASE("galaxy map: in a running game Escape never leaves the map; G and the GAME button open the menu (#236, #242)",
          "[ui][galaxy]") {
    for (const bool escape_opens : {false, true}) {
        ui::GalaxyMapScreen screen(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
        int opened = 0;
        screen.set_game_handler(
            [&opened] {
                ++opened;
                return ui::Transition::stay();
            },
            escape_opens);
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::escape;
        CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
        CHECK(opened == (escape_opens ? 1 : 0));
        e.key = ui::Key::character;
        e.character = 'g';
        screen.handle(e);
        CHECK(opened == (escape_opens ? 2 : 1));
        e = {};
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {270, 12};
        screen.handle(e);
        CHECK(opened == (escape_opens ? 3 : 2));
    }
}

TEST_CASE("galaxy map screen: Escape closes it, other input keeps it", "[ui][galaxy]") {
    ui::GalaxyMapScreen screen(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {100, 100};
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    ui::InputEvent esc;
    esc.key = ui::Key::escape;
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::pop);
    ui::Surface s;
    screen.draw(s);  // without art: nothing to draw, no crash
}

namespace {

// A star with a name and, if wanted, an owner's colour.
sim::StarSight named_star(std::uint16_t x, std::uint16_t y, std::uint8_t size, std::string name, sim::NameTone tone,
                          std::uint8_t colour = 0) {
    sim::StarSight s;
    s.x = x;
    s.y = y;
    s.size = size;
    s.spectral = sim::StarClass::red;
    s.name = std::move(name);
    s.name_tone = tone;
    s.owner_colour = colour;
    return s;
}

}  // namespace

TEST_CASE("galaxy map: star names under the stars, colours by owner, outline, hidden stay hidden", "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-names"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    // Scale 15, step 1: star size 2 -> sprite width 23 (index 3); the name's top = y + 11 - 2, centred on x + 1.
    view.stars.push_back(named_star(300, 300, 2, "A", sim::NameTone::plain));      // screen (221, 221)
    view.stars.push_back(named_star(450, 300, 2, "AB", sim::NameTone::owner, 3));  // screen (321, 221)
    view.stars.push_back(named_star(150, 150, 2, "A", sim::NameTone::hidden));
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    const auto& px = s.pixels();
    // "A": width 3 + spacing 1 = 4, left = 221 + 1 - 2 = 220, top = 221 + 11 - 2 = 230. Plain colours: slot 0 -> 1,
    // slot 1 -> 12; outline colour 2 (style 4 = all eight neighbours).
    CHECK(px.at({220, 230}) == 1);
    CHECK(px.at({222, 230}) == 12);
    CHECK(px.at({222, 231}) == 1);
    CHECK(px.at({219, 229}) == 1);  // outline of a colour-slot-0 pixel: colour 1 (the others get 2)
    CHECK(px.at({223, 229}) == 2);  // outline of the slot-1 pixel at (222, 230)
    // "AB": width (3 + 1) + (2 + 1) = 7, left = 321 + 1 - 3 = 319; owner colour 3 -> slots 12 and 22, B uses slot 2 =
    // 22
    CHECK(px.at({319, 230}) == 12);
    CHECK(px.at({321, 230}) == 22);
    CHECK(px.at({323, 230}) == 22);
    // the hidden star has no name: nothing at its place but the star sprite
    CHECK(px.at({100 + 1, 160 + 5}) == 0);
}

TEST_CASE("galaxy map: in the whole view a name sticks to the window border, zoomed it is cut by the clip",
          "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-names-edge"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back(named_star(0, 300, 2, "AB", sim::NameTone::plain));    // screen x 21: left 21 + 1 - 3 = 19
    view.stars.push_back(named_star(759, 150, 2, "AB", sim::NameTone::plain));  // screen x 527: right of the window
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    {
        ui::Surface s;
        ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
        const auto& px = s.pixels();
        CHECK(px.at({22, 230}) == 1);   // left = 22 instead of 19: the first glyph pixel sits on the window border
        CHECK(px.at({520, 130}) == 1);  // right = 527: the 7 pixels wide name starts at 520
    }
    {
        // not the whole-galaxy scale: no sticking; the name starts at x 19 and the clip cuts everything left of 22
        ui::Surface s;
        ui::MapViewport zoomed = ui::MapViewport::whole_galaxy(15, 1);
        zoomed.whole_scale = 30;
        ui::draw_galaxy_map(s, **art, view, zoomed);
        const auto& px = s.pixels();
        CHECK(px.at({19, 230}) == 0);
        CHECK(px.at({21, 230}) == 0);
        CHECK(px.at({23, 230}) == 12);  // glyph B (slot 2) at 19 + 4
    }
}

TEST_CASE("galaxy map screen: a click on a star calls the star handler with its index", "[ui][galaxy]") {
    sim::GalaxyView v = test_view();
    ui::GalaxyMapScreen screen(v, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    std::size_t picked = 99;
    screen.set_star_handler([&](std::size_t star, render::Point) {
        picked = star;
        return ui::Transition::pop();
    });
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {121 + 3, 121 - 2};  // star 0 sits at screen (121, 121)
    CHECK(screen.handle(click).kind == ui::Transition::Kind::pop);
    CHECK(picked == 0);
    picked = 99;
    click.pos = {121 + 30, 121};  // far from every star: nothing
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(picked == 99);
}

TEST_CASE("galaxy map screen: the D key calls the design handler, other keys and a missing handler do nothing",
          "[ui][galaxy][ship_design]") {
    ui::GalaxyMapScreen screen(test_view(), ui::MapViewport::whole_galaxy(15, 1), nullptr);
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::character;
    key.character = 'd';
    CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);  // no handler yet
    int calls = 0;
    screen.set_design_handler([&]() {
        ++calls;
        return ui::Transition::pop();
    });
    CHECK(screen.handle(key).kind == ui::Transition::Kind::pop);
    CHECK(calls == 1);
    key.character = 'x';
    CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
    CHECK(calls == 1);
}

// #108: fleet icons. Fixture icon entry e is a square of side 3 + e % 5 and colour 20 + (e - 205).
TEST_CASE("fleet icon pictures by colour, owner and step", "[ui][galaxy][fleets]") {
    CHECK(ui::fleet_icon_entry(0, 3) == 205);
    CHECK(ui::fleet_icon_entry(0, 0) == 208);
    CHECK(ui::fleet_icon_entry(2, 1) == 215);
    CHECK(ui::fleet_icon_entry(7, 0) == 236);
    CHECK(ui::fleet_icon_entry(8, 3) == 237);
    CHECK(ui::fleet_icon_entry(8, 1) == 239);
    CHECK(ui::fleet_icon_entry(9, 0) == 241);   // the monster pictures count up with the step
    CHECK(ui::fleet_icon_entry(14, 1) == 262);  // seen in the original at step 1
}

TEST_CASE("galaxy map: fleet icons at a star, in the slots and in transit", "[ui][galaxy][fleets]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-fleets"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    // star at screen (121, 121), size 0 at step 1 = 29 wide: box 107..135; scale 15
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    const auto fleet = [&](std::uint8_t picture, sim::FleetSpot spot) {
        view.fleets.push_back({.owner = picture, .picture = picture, .spot = spot, .star = 0, .x = 150, .y = 150});
    };
    fleet(0, sim::FleetSpot::star_primary);  // entry 207: side 5 (half 2)
    fleet(1, sim::FleetSpot::star_ordered);  // entry 211: side 4 (half 2)
    fleet(2, sim::FleetSpot::star_second);   // entry 215: side 3
    fleet(3, sim::FleetSpot::star_third);    // entry 219: side 7
    view.fleets.push_back({.owner = 4, .picture = 4, .spot = sim::FleetSpot::in_transit, .x = 300, .y = 300});  // 223
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    const auto& px = s.pixels();
    const auto colour = [](std::size_t entry) { return static_cast<std::uint8_t>(20 + (entry - 205)); };
    // primary: x = c + left + width - w/2 = 0 + 107 + 29 - 2 = 134, y = top + c - 1 = 106
    CHECK(px.at({134, 106}) == colour(207));
    CHECK(px.at({138, 110}) == colour(207));
    CHECK(px.at({133, 106}) == 0);
    // ordered: x = left - w/2 - c + 2 = 107, y = top + c - 2 = 105
    CHECK(px.at({107, 105}) == colour(211));
    // second (side 3, half 1): x = ordered slot x - 1 with its own half width = 107 - 1 + 2 - 1 = 107, one row
    // spacing (11 - step = 10) below the ordered slot: y = 115
    CHECK(px.at({107, 115}) == colour(215));
    CHECK(px.at({109, 117}) == colour(215));
    CHECK(px.at({106, 115}) == 0);
    // third (side 7, half 3): x = 107 - 3 + 2 - 1 = 105, two row spacings below: y = 125
    CHECK(px.at({105, 125}) == colour(219));
    // in transit at galaxy (300, 300) = screen (221, 221), centred with the half size of entry 206 (side 4): 219
    CHECK(px.at({219, 219}) == colour(223));
    CHECK(px.at({218, 219}) == 0);
}

TEST_CASE("galaxy map: a wormhole line joins the two stars in colour 4, under the stars (#222)", "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-wormhole"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    // screen (121, 121) and (221, 221) at scale 15: a 45 degree line
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow, .wormhole_to = 1});
    view.stars.push_back({.x = 300, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    CHECK(s.pixels().at({171, 171}) == 4);
    CHECK(s.pixels().at({190, 190}) == 4);
    CHECK(s.pixels().at({171, 172}) == 0);
    CHECK(s.pixels().at({121, 121}) != 4);  // the star sprite is on top
    // without the wormhole nothing is drawn
    view.stars[0].wormhole_to = sim::kNoStar;
    ui::Surface t;
    ui::draw_galaxy_map(t, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    CHECK(t.pixels().at({171, 171}) == 0);
}

TEST_CASE("galaxy map: a relocation line runs to the star the new ships go to, with the switch on (#259)",
          "[ui][galaxy]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-relocation"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow, .relocation_to = 1});
    view.stars.push_back({.x = 300, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    bool lines = true;
    ui::GalaxyMapScreen screen(view, ui::MapViewport::whole_galaxy(15, 1), *art);
    screen.set_relocation_lines(&lines);
    ui::Surface s;
    screen.draw(s);
    for (std::int32_t k = 0; k < 8; ++k) {
        const int colour = s.pixels().at({160 + k, 160 + k});
        CHECK((colour >= 110 && colour <= 112));
    }
    lines = false;  // read at every drawing: the settings act at once
    screen.draw(s);
    CHECK(s.pixels().at({160, 160}) == 0);
}

TEST_CASE("galaxy map: behind the windows of a turn's battles Classic draws no line of a fleet under way (#1763)",
          "[ui][galaxy][classic]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-no-lines"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    view.stars.push_back({.x = 300, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    view.fleets.push_back(
        {.owner = 0, .picture = 0, .spot = sim::FleetSpot::in_transit, .x = 225, .y = 225, .line_to = 1, .eta = 3});
    // The art of a view without lines: the synthetic data has no text table for the "eta" texts.
    sim::GalaxyView plain = view;
    plain.fleets[0].line_to = sim::kNoStar;
    auto art = ui::load_galaxy_map_art(assets, plain);
    REQUIRE(art);
    const auto points = [&](const sim::GalaxyView& shown, bool hidden) {
        ui::GalaxyMapScreen screen(shown, ui::MapViewport::whole_galaxy(15, 1), *art);
        if (hidden) {
            screen.hide_movement();
        }
        ui::Surface with;
        screen.draw(with);
        int on_the_way = 0;  // from the fleet's icon to the star it goes to
        for (std::int32_t k = 184; k < 214; ++k) {
            on_the_way += with.pixels().at({k, k}) != 0 ? 1 : 0;
        }
        return on_the_way;
    };
    CHECK(points(view, false) > points(plain, false));
    CHECK(points(view, true) == points(plain, false));
}

TEST_CASE("galaxy map: the selected fleet shows its course, the others only what the viewer sees (#222)",
          "[ui][galaxy][fleets]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-selected"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    view.stars.push_back({.x = 300, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    // a foreign fleet in transit between them, heading for star 1: the line is hidden, the course is known
    view.fleets.push_back({.owner = 2,
                           .picture = 2,
                           .spot = sim::FleetSpot::in_transit,
                           .x = 225,
                           .y = 225,
                           .route_to = 1,
                           .route_eta = 3});
    // The art of a view without courses: the synthetic data has no text table for the "eta" texts.
    sim::GalaxyView plain = view;
    plain.fleets[0].route_to = sim::kNoStar;
    auto art = ui::load_galaxy_map_art(assets, plain);
    REQUIRE(art);
    const auto count_line = [&](const sim::GalaxyView& v) {
        ui::Surface s;
        ui::draw_galaxy_map(s, **art, v, ui::MapViewport::whole_galaxy(15, 1));
        int n = 0;
        for (std::int32_t y = 22; y < 421; ++y) {
            for (std::int32_t x = 22; x < 527; ++x) {
                const std::uint8_t c = s.pixels().at({x, y});
                n += (c == 73 || c == 74 || c == 77 || c == 79) ? 1 : 0;
            }
        }
        return n;
    };
    CHECK(count_line(view) == 0);
    view.fleets[0].selected = true;
    CHECK(count_line(view) > 20);  // the foreign pattern from the icon to the star
    // the screen sets the flag on the fleet whose panel is open, and keeps it when the view is replaced
    view.fleets[0].selected = false;
    ui::GalaxyMapScreen screen(view, ui::MapViewport::whole_galaxy(15, 1), *art);
    CHECK_FALSE(screen.view().fleets[0].selected);
    screen.set_selected_fleet(0);
    CHECK(screen.view().fleets[0].selected);
    screen.set_view(view);
    CHECK(screen.view().fleets[0].selected);
    screen.set_selected_fleet(std::nullopt);
    CHECK_FALSE(screen.view().fleets[0].selected);
}

TEST_CASE("galaxy map: the first fleet is on top, icons are cut by the map window", "[ui][galaxy][fleets]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-fleets-order"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    // two icons in transit at the same place: the first of the list is drawn last
    view.fleets.push_back({.owner = 0, .picture = 0, .spot = sim::FleetSpot::in_transit, .x = 300, .y = 300});
    view.fleets.push_back({.owner = 1, .picture = 1, .spot = sim::FleetSpot::in_transit, .x = 300, .y = 300});
    // and one at the left edge of the galaxy: screen (22, 154), centred with half of side 4: x = 20, the window cuts it
    view.fleets.push_back({.owner = 0, .picture = 0, .spot = sim::FleetSpot::in_transit, .x = 2, .y = 200});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_galaxy_map(s, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    CHECK(s.pixels().at({219, 219}) == 20 + (207 - 205));  // picture 0 on top
    CHECK(s.pixels().at({21, 154}) != 20 + (207 - 205));   // outside the window (x < 22): not drawn
    CHECK(s.pixels().at({22, 154}) == 20 + (207 - 205));
}

TEST_CASE("galaxy map screen: the sounds of the clicks are those of the original's fields (#1419)", "[ui][galaxy]") {
    const ui::GalaxyMapScreen screen(test_view(), ui::MapViewport::whole_galaxy(15, 1), nullptr);
    const auto sound = [&](render::Rect r) { return screen.click_sound({r.x + r.w / 2, r.y + r.h / 2}); };
    for (const render::Rect& button : ui::kMapButtonFields) {
        INFO(button.x << "," << button.y);
        CHECK(sound(button) == (button.x == ui::kGameButton.x ? ui::ClickSound::field : ui::ClickSound::button));
    }
    for (const render::Rect& box : ui::kValueBoxes) {
        CHECK(sound(box) == ui::ClickSound::field);
    }
    CHECK(screen.click_sound({121 + 3, 121 - 2}) == ui::ClickSound::field);  // star 0
    CHECK(screen.click_sound({121 + 30, 121}) == ui::ClickSound::none);      // empty space
    CHECK(screen.click_sound({5, 200}) == ui::ClickSound::none);             // the frame
}

// #117: a click inside a fleet icon's rectangle does not pick the star below it.
TEST_CASE("galaxy map screen: a click on a fleet icon does not pick the star (#117)", "[ui][galaxy][fleets]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-fleets-click"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    view.fleets.push_back(
        {.owner = 0, .picture = 0, .spot = sim::FleetSpot::star_primary, .star = 0, .x = 150, .y = 150});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::GalaxyMapScreen screen(view, ui::MapViewport::whole_galaxy(15, 1), *art);
    std::size_t picked = 99;
    screen.set_star_handler([&](std::size_t star, render::Point) {
        picked = star;
        return ui::Transition::pop();
    });
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.pos = {136, 108};  // inside the 5x5 icon at (134, 106), within the star's pick radius
    CHECK(screen.click_sound(click.pos) == ui::ClickSound::field);
    CHECK(screen.handle(click).kind == ui::Transition::Kind::stay);
    CHECK(picked == 99);
    click.pos = {121 + 3, 121 - 2};  // on the star, outside the icon
    CHECK(screen.handle(click).kind == ui::Transition::Kind::pop);
    CHECK(picked == 0);
}

TEST_CASE("galaxy map overlays: off = the original's pixels, the scanner outline is an octagon (#170)",
          "[ui][galaxy][overlay]") {
    const auto outline = ui::scan_outline(150, 150, 90);
    CHECK(outline[0] == render::Point{240, 150});
    CHECK(outline[1] == render::Point{210, 210});  // both axis differences 60: 60 + 30 = 90
    CHECK(outline[2] == render::Point{150, 240});
    CHECK(outline[4] == render::Point{60, 150});
    CHECK(outline[6] == render::Point{150, 60});

    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-overlay"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);

    ui::Surface plain;
    ui::draw_galaxy_map(plain, **art, view, viewport);
    ui::MapOverlays none;  // nothing switched on: the same picture as without overlays
    none.data.stars.push_back({.own_colonies = 1, .scan_units = 90});
    ui::Surface same;
    ui::draw_galaxy_map(same, **art, view, viewport, {}, &none);
    CHECK(same.pixels().at({181, 121}) == plain.pixels().at({181, 121}));

    ui::MapOverlays on = none;
    on.settings.scan_range = true;
    ui::Surface with;
    ui::draw_galaxy_map(with, **art, view, viewport, {}, &on);
    CHECK(plain.pixels().at({181, 121}) != 111);
    CHECK(with.pixels().at({181, 121}) == 111);  // the east corner: 240 galaxy units = screen x 181
    CHECK(with.pixels().at({121, 181}) == 111);  // the south corner
    CHECK(with.pixels().at({121, 121}) == plain.pixels().at({121, 121}));  // the star itself is untouched
    int changed = 0;
    for (int y = 0; y < 480; ++y) {
        for (int x = 0; x < 640; ++x) {
            changed += with.pixels().at({x, y}) != plain.pixels().at({x, y}) ? 1 : 0;
        }
    }
    CHECK(changed > 100);  // only the outline's pixels changed
    CHECK(changed < 400);
}

TEST_CASE("galaxy map screen: the lines move one step in every timer tick of the original, 18.2 a second (#277)",
          "[ui][galaxy]") {
    ui::GalaxyMapScreen screen(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    for (int t = 0; t < 600; ++t) {  // ten seconds of the screen clock
        (void)screen.tick();
    }
    CHECK(screen.viewport().animation == 182 % 8);
    // The black holes keep their own measured pace: 91 frames in 600 ticks, 16 frames a picture.
    CHECK(screen.viewport().black_hole_frame == 91 % 16);
}

TEST_CASE("galaxy map: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][galaxy][speed]") {
    speed_test::check_screen_speed([] {
        return std::make_unique<ui::GalaxyMapScreen>(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    });
}

TEST_CASE("galaxy map: while F9 measures a black hole keeps the frame before under the current one", "[ui][galaxy]") {
    ui::GalaxyMapArt art;
    const auto pixel = [](std::size_t at, std::uint8_t colour) {
        auto sprite = std::make_shared<render::Sprite>();
        sprite->size = {3, 1};
        sprite->coding = render::Sprite::Coding::raw;
        sprite->bytes.assign(3, 0);
        sprite->bytes[at] = colour;
        sprite->bytes[1] = colour;
        return sprite;
    };
    art.black_holes[1][0] = pixel(0, 70);
    art.black_holes[1][1] = pixel(2, 71);
    art.black_hole_frames[1] = 2;
    ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    viewport.black_hole_before = 0;
    viewport.black_hole_frame = 1;  // a sprite is centred by its width, so the row is one above the centre
    for (const bool measuring : {false, true}) {
        viewport.measuring = measuring;
        ui::Surface s;
        ui::draw_galaxy_map(s, art, test_view(), viewport);
        CHECK(s.pixels().at({220, 220}) == (measuring ? 70 : 0));
        CHECK(s.pixels().at({221, 220}) == 71);
        CHECK(s.pixels().at({222, 220}) == 71);
    }
}

TEST_CASE("galaxy map: the windows after a turn stand over the frame's own TURN button until the map ticks (#235)",
          "[ui][galaxy]") {
    auto art = std::make_shared<ui::GalaxyMapArt>();
    auto button = std::make_shared<render::Sprite>();
    button->size = {1, 1};
    button->coding = render::Sprite::Coding::raw;
    button->bytes = {77};
    art->turn_button = button;
    ui::GalaxyMapScreen screen(test_view(), ui::MapViewport::whole_galaxy(15, 1), art);
    const auto drawn = [&] {
        ui::Surface s;
        screen.draw(s);
        std::size_t count = 0;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                count += s.pixels().at({x, y}) == 77 ? 1U : 0U;
            }
        }
        return count;
    };
    CHECK(drawn() == 1);
    screen.set_turn_picture(false);
    CHECK(drawn() == 0);
    static_cast<void>(screen.tick());
    CHECK(screen.turn_picture());
    CHECK(drawn() == 1);
}

TEST_CASE("width change: the galaxy map", "[ui][wide]") {
    auto art = std::make_shared<ui::GalaxyMapArt>();
    test::check_width_change(
        [&] { return std::make_unique<ui::GalaxyMapScreen>(test_view(), ui::MapViewport::whole_galaxy(15, 1), art); });
}

TEST_CASE("galaxy map: the home star prompt names only the player's star", "[ui][galaxy]") {
    sim::GalaxyView v;
    v.stars.resize(3);
    v.stars[0].name = "Other";
    v.stars[0].name_tone = sim::NameTone::owner;  // another empire's home in sight, with the lower number
    v.stars[2].name = "Mine";
    v.stars[2].name_tone = sim::NameTone::owner;
    ui::GalaxyMapScreen screen(v, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    screen.rename_star(2, "Chosen");
    CHECK(screen.view().stars[0].name == "Other");
    CHECK(screen.view().stars[2].name == "Chosen");
    screen.rename_star(3, "Nobody");  // no such star: nothing happens
    CHECK(screen.view().stars[2].name == "Chosen");
}

TEST_CASE("galaxy map: with signs a fleet's sign leaves its star free at every size (#482)", "[ui][galaxy][access]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-signs"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back(named_star(300, 300, 2, "A", sim::NameTone::hidden));
    // A fleet in every place at the star: right of it and in the column left of it.
    for (const sim::FleetSpot spot : {sim::FleetSpot::star_primary, sim::FleetSpot::star_ordered,
                                      sim::FleetSpot::star_second, sim::FleetSpot::star_third}) {
        sim::FleetSight f;
        f.spot = spot;
        f.star = 0;
        view.fleets.push_back(f);
    }
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    constexpr std::array<std::int32_t, 6> kStarWidths{33, 29, 25, 23, 21, 17};
    for (const std::uint16_t scale : std::array<std::uint16_t, 4>{10, 15, 20, 30}) {
        CAPTURE(scale);
        const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(scale, 3);
        ui::Surface plain;
        ui::draw_galaxy_map(plain, **art, view, viewport);
        ui::set_access_look({.signs = true});
        ui::Surface signed_map;
        ui::draw_galaxy_map(signed_map, **art, view, viewport);
        ui::set_access_look({});
        // The middle half of the star sprite's box: what is seen of the star.
        const std::int32_t width = kStarWidths[std::min<std::size_t>(viewport.sprite_step() + 2, 5)];
        const render::Point c = viewport.to_screen(300, 300);
        std::int32_t changed = 0;
        for (std::int32_t y = 0; y < ui::kScreenSize.h; ++y) {
            for (std::int32_t x = 0; x < ui::kScreenSize.w; ++x) {
                if (plain.pixels().at({x, y}) == signed_map.pixels().at({x, y})) {
                    continue;
                }
                ++changed;
                CHECK_FALSE((std::abs(x - c.x) <= width / 4 && std::abs(y - c.y) <= width / 4));
            }
        }
        CHECK(changed > 0);  // the signs are drawn
    }
}

// Placing the signs costs milliseconds with many stars: the resting map keeps their places (#2096).
TEST_CASE("galaxy map: with signs the resting map places them once until something changes (#2096)",
          "[ui][galaxy][access]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-signs-kept"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars.push_back(named_star(300, 300, 2, "Alpha", sim::NameTone::owner));
    view.stars.push_back(named_star(330, 310, 1, "Beta", sim::NameTone::owner));
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    const ui::MapViewport at = ui::MapViewport::whole_galaxy(15, 1);
    ui::set_access_look({.signs = true});
    ui::GalaxyMapScreen screen(view, at, *art);
    const auto picture = [](ui::GalaxyMapScreen& shown) {
        ui::Surface surface;
        shown.draw(surface);
        const auto pixels = surface.pixels().pixels();
        return std::vector<std::uint8_t>(pixels.begin(), pixels.end());
    };
    const auto first = picture(screen);
    CHECK(picture(screen) == first);
    CHECK(screen.sign_layouts() == 1);
    // What the kept places depend on: the names, the language of the letters, the view.
    screen.rename_star(1, "A much longer name");
    const auto renamed = picture(screen);
    CHECK(screen.sign_layouts() == 2);
    sim::GalaxyView changed = view;
    changed.stars[1].name = "A much longer name";
    ui::GalaxyMapScreen fresh(changed, at, *art);
    CHECK(picture(fresh) == renamed);
    ui::set_access_look({.signs = true}, Language::german);
    (void)picture(screen);
    CHECK(screen.sign_layouts() == 3);
    screen.set_view(view);
    CHECK(picture(screen) == picture(screen));
    CHECK(screen.sign_layouts() == 4);
    // Without the switch nothing is placed; with it again the places are made anew.
    ui::set_access_look({});
    (void)picture(screen);
    CHECK(screen.sign_layouts() == 4);
    ui::set_access_look({.signs = true});
    (void)picture(screen);
    CHECK(screen.sign_layouts() == 5);
    ui::set_access_look({});
}
