// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The second group of overlays (#170): each changes only its own places and nothing while it is off. Synthetic data:
// a font whose printable characters are 3 x 3 blocks.
#include "openmoo2/ui/more_overlays.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>

using namespace openmoo2;

namespace {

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
