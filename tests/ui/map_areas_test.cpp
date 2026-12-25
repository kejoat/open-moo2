// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The areas of the empires on the galaxy map (#698): where a border runs, what it must not tell, and that the map
// without them is the picture it was.
#include "openmoo2/ui/map_areas.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <memory>

#include "galaxy_fixture.hpp"
#include "openmoo2/sim/map_overlay.hpp"

using namespace openmoo2;

namespace {

constexpr render::ClipRect kWindow{20, 20, 528, 422};

sim::StarSight star_of(std::uint16_t x, std::uint16_t y, std::uint8_t colour) {
    return {.x = x,
            .y = y,
            .size = 0,
            .spectral = sim::StarClass::yellow,
            .name_tone = sim::NameTone::owner,
            .owner_colour = colour};
}

// Whose area every pixel of the window is.
ui::AreaField field_of(const sim::GalaxyView& view, const ui::MapViewport& viewport) {
    ui::AreaField out;
    ui::make_area_field(ui::area_plan(view, viewport, kWindow), out);
    return out;
}

// Pixels that differ between two pictures.
int changed(const ui::Surface& a, const ui::Surface& b) {
    int n = 0;
    for (std::int32_t y = 0; y < a.height(); ++y) {
        for (std::int32_t x = 0; x < a.width(); ++x) {
            n += a.pixels().at({x, y}) != b.pixels().at({x, y}) ? 1 : 0;
        }
    }
    return n;
}

}  // namespace

TEST_CASE("map areas: a place belongs to the nearest star of an empire, up to the reach", "[ui][overlay]") {
    sim::GalaxyView view;
    view.stars = {star_of(300, 300, 2), star_of(390, 300, 4)};
    const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    const ui::AreaField field = field_of(view, viewport);
    const render::Point a = viewport.to_screen(300, 300);
    const render::Point b = viewport.to_screen(390, 300);
    CHECK(field.at(a) == 2);
    CHECK(field.at(b) == 4);
    // Between them the border runs in the middle.
    CHECK(field.at({(a.x + b.x) / 2 - 1, a.y}) == 2);
    CHECK(field.at({(a.x + b.x) / 2 + 2, a.y}) == 4);
    const std::int32_t reach = ui::kAreaParsecs * sim::kUnitsPerParsec * 10 / 15;
    CHECK(field.at({a.x - reach + 1, a.y}) == 2);
    CHECK(field.at({a.x - reach - 1, a.y}) == ui::kNobodysArea);
    CHECK(field.at({a.x, a.y - reach + 1}) == 2);
    CHECK(field.at({a.x, a.y - reach - 1}) == ui::kNobodysArea);
    // Two stars of one empire make one area.
    view.stars[1].owner_colour = 2;
    CHECK(field_of(view, viewport).at({(a.x + b.x) / 2 + 2, a.y}) == 2);
}

TEST_CASE("map areas: every pixel has the empire of its nearest star, whatever the stars and the zoom",
          "[ui][overlay]") {
    // Stars all over the place, some exactly above each other or at the same place, five empires.
    sim::GalaxyView view;
    std::uint32_t n = 7;
    const auto next = [&](std::uint32_t most) {
        n = n * 1103515245U + 12345U;
        return static_cast<std::uint16_t>((n >> 16U) % most);
    };
    for (int i = 0; i < 90; ++i) {
        view.stars.push_back(star_of(next(1500), next(1200), static_cast<std::uint8_t>(next(5))));
    }
    view.stars.push_back(star_of(700, 500, 1));
    view.stars.push_back(star_of(700, 560, 2));
    view.stars.push_back(star_of(700, 500, 3));
    for (const double scale : {30.0, 14.7, 5.0}) {
        ui::MapViewport viewport = ui::MapViewport::whole_galaxy(30, 3);
        viewport.fine = ui::FineLook{.scale = scale, .corner = {600.3 - 10.0 * scale, 420.7 - 8.0 * scale}};
        const ui::AreaPlan plan = ui::area_plan(view, viewport, kWindow);
        ui::AreaField field;
        ui::make_area_field(plan, field);
        int wrong = 0;
        for (std::int32_t y = kWindow.y1; y <= kWindow.y2; ++y) {
            for (std::int32_t x = kWindow.x1; x <= kWindow.x2; ++x) {
                double nearest = 1e18;
                double other = 1e18;  // of another empire
                std::uint8_t colour = ui::kNobodysArea;
                for (const sim::StarSight& star : view.stars) {
                    const ui::FinePoint c = viewport.to_screen_exactly(star.x, star.y);
                    const double d = std::hypot(x + 0.5 - c.x, y + 0.5 - c.y);
                    if (d < nearest) {
                        other = star.owner_colour == colour ? other : nearest;
                        nearest = d;
                        colour = star.owner_colour;
                    } else if (star.owner_colour != colour) {
                        other = std::min(other, d);
                    }
                }
                // Exactly on a border either side is right.
                if (std::abs(nearest - plan.reach) < 0.51 || other - nearest < 1e-6) {
                    continue;
                }
                const std::uint8_t wanted = nearest < plan.reach ? colour : ui::kNobodysArea;
                wrong += field.at({x, y}) != wanted ? 1 : 0;
                // Deep inside there is no line.
                const std::size_t i = static_cast<std::size_t>(y - kWindow.y1) * 509 + static_cast<std::size_t>(x - 20);
                if (nearest < plan.reach - plan.line - 1.0 && (other - nearest) / 2.0 > plan.line + 1.0) {
                    wrong += field.line[i] != 0 ? 1 : 0;
                }
            }
        }
        INFO("scale " << scale);
        CHECK(wrong == 0);
    }
}

TEST_CASE("map areas: what was worked out is kept, and made anew as soon as anything changes", "[ui][overlay]") {
    sim::GameState g;
    g.empires = {{.colour = 3}, {.colour = 5}, {.colour = 9}};
    g.empires[0].known = 0x02;
    g.empires[1].known = 0x04;
    for (const std::uint16_t x : std::array<std::uint16_t, 3>{200, 330, 460}) {
        g.galaxy.stars.push_back({.name = "A", .x = x, .y = 300});
    }
    for (std::size_t i = 0; i < 3; ++i) {
        g.galaxy.stars[i].colonies[i] = 1;
    }
    formats::Vga6Palette colours{};
    for (std::size_t i = 0; i < colours.size(); ++i) {
        colours[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>(i * 7 % 64),
                      static_cast<std::uint8_t>(i * 13 % 64)};
    }
    ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    sim::PlayerId viewer = 0;
    ui::AreaPainter kept;
    const auto draw = [&](ui::AreaPainter& painter) {
        auto s = std::make_unique<ui::Surface>();
        s->set_palette(colours);
        s->set_clip(kWindow);
        painter.draw(*s, sim::galaxy_view(g, viewer), viewport);
        return s;
    };
    auto last = draw(kept);
    CHECK(kept.fields_made() == 1);
    CHECK(changed(*last, *draw(kept)) == 0);
    CHECK(kept.fields_made() == 1);  // nothing changed, nothing is worked out
    // After every change the kept one draws what a fresh one does, and something else than before.
    const auto anew = [&](const char* what, bool field) {
        INFO(what);
        const std::size_t before = kept.fields_made();
        auto now = draw(kept);
        ui::AreaPainter fresh;
        CHECK(changed(*now, *draw(fresh)) == 0);
        CHECK(changed(*now, *last) > 0);
        CHECK(kept.fields_made() == before + (field ? 1 : 0));
        last = std::move(now);
    };
    g.galaxy.stars[1].colonies[1] = 0;
    g.galaxy.stars[1].colonies[0] = 1;
    anew("another owner", true);
    g.empires[0].known |= 0x04;
    anew("a first contact", true);
    viewport.x = 10;
    anew("a scroll step", true);
    viewport.scale = 10;
    anew("a zoom step", true);
    viewport.fine = ui::FineLook{.scale = 9.5, .corner = {10.0, 0.0}};
    anew("the seamless zoom", true);
    viewport.fine->corner.x = 10.4;
    anew("a part of a pixel", true);
    viewer = 1;
    anew("another player at the same computer", true);
    std::ranges::reverse(colours);
    anew("another palette", false);  // the same areas in new colours
}

TEST_CASE("map areas: nothing the player does not know shows, not even as a bend in a border (#698)", "[ui][overlay]") {
    // Two known neighbours; an unknown empire with many colonies stands between and beside them.
    sim::GameState g;
    g.empires = {{.colour = 3}, {.colour = 5}, {.colour = 1}};
    g.empires[0].known = 0x02;
    g.galaxy.width = 759;
    g.galaxy.height = 600;
    for (const std::uint16_t x : std::array<std::uint16_t, 4>{200, 380, 290, 330}) {
        g.galaxy.stars.push_back({.name = "A", .x = x, .y = static_cast<std::uint16_t>(x == 330 ? 360 : 300)});
    }
    g.galaxy.stars[0].colonies[0] = 1;
    g.galaxy.stars[1].colonies[1] = 1;
    const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    const auto field = [&](sim::PlayerId viewer) { return field_of(sim::galaxy_view(g, viewer), viewport); };
    const auto before = field(0);
    REQUIRE(std::ranges::count(before.colour, std::uint8_t{3}) > 1000);
    REQUIRE(std::ranges::count(before.colour, std::uint8_t{5}) > 1000);
    g.galaxy.stars[2].colonies[2] = 3;  // a star the player has not explored
    g.galaxy.stars[3].colonies[2] = 1;  // one that was explored before the others came
    g.galaxy.stars[3].explored_by = 0x01;
    g.galaxy.stars[1].colonies[2] = 4;  // and one beside the known empire
    CHECK(field(0).colour == before.colour);
    CHECK(field(0).line == before.line);  // the border runs where it ran, to a part of a pixel
    // The same place seen by the other player at the computer, who is that empire.
    const auto theirs = field(2);
    CHECK(theirs.colour != before.colour);
    CHECK(std::ranges::count(theirs.colour, std::uint8_t{3}) == 0);
    // After the first contact the map writes the names in its colour, and only then there is an area.
    g.empires[0].known |= 0x04;
    CHECK(field(0).colour != before.colour);
}

TEST_CASE("map areas: two games that differ only in hidden things give the same picture (#698)",
          "[ui][galaxy][overlay]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-map-areas-hidden"));
    ui::Assets assets(files);
    // Empire 0 looks: it knows empire 1, has never met empire 2, and has seen its own star and that of empire 1.
    sim::GameState seen;
    seen.empires = {{.colour = 3}, {.colour = 5}, {.colour = 1}};
    seen.empires[0].known = 0x02;
    seen.galaxy.width = 759;
    seen.galaxy.height = 600;
    for (const std::uint16_t x : std::array<std::uint16_t, 5>{200, 380, 290, 560, 470}) {
        seen.galaxy.stars.push_back({.name = "AB", .x = x, .y = static_cast<std::uint16_t>(x == 290 ? 380 : 300)});
    }
    seen.galaxy.stars[0].colonies[0] = 1;
    seen.galaxy.stars[0].explored_by = 0x01;
    seen.galaxy.stars[1].colonies[1] = 1;
    seen.galaxy.stars[1].explored_by = 0x03;
    seen.colonies.push_back({.owner = 0, .star = 0});
    seen.ships = {sim::Ship{.owner = 1, .mode = 0, .star_or_trip = 1, .x = 380, .y = 300}};
    // The other game: more of everything the player has not seen. Colonies of the unknown empire at stars nobody of the
    // player's has seen and at one that was explored before, one of its fleets far away, and cloaked ships of the known
    // empire right beside the player's colony.
    sim::GameState hidden = seen;
    hidden.galaxy.stars[2].colonies[2] = 3;
    hidden.galaxy.stars[3].colonies[2] = 1;
    hidden.galaxy.stars[4].colonies[2] = 2;
    hidden.galaxy.stars[1].colonies[2] = 5;
    hidden.galaxy.stars[2].explored_by = 0x04;
    hidden.ships.push_back({.owner = 2, .mode = 0, .star_or_trip = 3, .x = 560, .y = 300});
    for (const unsigned device : {6U, 23U, 31U}) {
        sim::Ship cloaked{.owner = 1, .mode = 1, .star_or_trip = 500, .x = 215, .y = 300};
        cloaked.specials[device / 8] = static_cast<std::uint8_t>(1U << (device % 8));
        hidden.ships.push_back(cloaked);
    }
    ui::MapOverlays overlays;
    overlays.settings.areas = true;
    const auto picture = [&](const sim::GameState& g, const sim::ViewOptions& options, ui::MapViewport viewport) {
        const sim::GalaxyView view = sim::galaxy_view(g, 0, options);
        const auto art = ui::load_galaxy_map_art(assets, view);
        REQUIRE(art);
        auto s = std::make_unique<ui::Surface>();
        ui::draw_galaxy_map(*s, **art, view, viewport, {}, &overlays);
        return s;
    };
    // With the player's switch for cloaked ships, as the app makes the map's view.
    const sim::ViewOptions options = sim::view_options_from({"opt.view.cloaked_ships_stay_hidden"});
    ui::MapViewport whole = ui::MapViewport::whole_galaxy(15, 1);
    ui::MapViewport close = whole;
    close.scale = 10;
    close.fine = ui::FineLook{.scale = 8.0, .corner = {100.0, 120.0}};
    for (const ui::MapViewport& viewport : {whole, close}) {
        CHECK(changed(*picture(seen, options, viewport), *picture(hidden, options, viewport)) == 0);
    }
    // The test sees something: without the switch the cloaked ships are on the map, and after the first contact the
    // other empire's areas are.
    CHECK(changed(*picture(hidden, options, whole), *picture(hidden, {}, whole)) > 0);
    sim::GameState met = hidden;
    met.empires[0].known |= 0x04;
    CHECK(changed(*picture(hidden, options, whole), *picture(met, options, whole)) > 300);
}

TEST_CASE("map areas: off = the map as it was, on = names, stars and fleets lie above (#698)",
          "[ui][galaxy][overlay]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-map-areas"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 759;
    view.height = 600;
    view.stars = {star_of(300, 300, 2), star_of(480, 300, 4)};
    view.stars[0].name = "AB";
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    const auto draw = [&](const ui::MapOverlays* overlays) {
        auto s = std::make_unique<ui::Surface>();
        ui::draw_galaxy_map(*s, **art, view, viewport, {}, overlays);
        return s;
    };
    const auto plain = draw(nullptr);
    ui::MapOverlays overlays;
    CHECK(changed(*plain, *draw(&overlays)) == 0);
    overlays.settings.areas = true;
    const auto with = draw(&overlays);
    CHECK(changed(*plain, *with) > 300);
    // Nothing outside the map window, and nothing on a star.
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (x < kWindow.x1 || x > kWindow.x2 || y < kWindow.y1 || y > kWindow.y2) {
                REQUIRE(with->pixels().at({x, y}) == plain->pixels().at({x, y}));
            }
        }
    }
    const render::Point c = viewport.to_screen(300, 300);
    CHECK(with->pixels().at(c) == plain->pixels().at(c));
    // Classic has every overlay forced off, whatever the settings file says.
    ComfortSettings stored;
    stored.overlays.areas = true;
    overlays.settings = effective_comfort_settings(stored, true).overlays;
    CHECK(changed(*plain, *draw(&overlays)) == 0);
}
