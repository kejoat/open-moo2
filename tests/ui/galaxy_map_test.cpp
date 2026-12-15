// The read-only galaxy map with synthetic pictures (galaxy_fixture.hpp): layer order, positions, clipping, palette.
#include "openmoo2/ui/galaxy_map.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"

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
