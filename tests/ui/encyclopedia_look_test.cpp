// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How the encyclopedia looks (#2627 to #2632): plain letters in the list, its arrow and headings, the room behind the
// pictures. No game data: made-up letters and pictures on a palette with the colours of the window.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <map>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"
#include "openmoo2/ui/turning_picture.hpp"

using namespace openmoo2;
using Area = ui::BookArea;
using Kind = ui::Transition::Kind;

namespace {

// Places in the palette: the greens and whites of the window, two shades of the room's lines, a picture.
constexpr std::uint8_t kShade = 5, kLacks = 6, kPlain = 7, kHas = 8, kBright = 9, kWhite = 10, kBrightWhite = 11;
constexpr std::uint8_t kBand = 12, kFaintLine = 20, kLine = 21, kPictureColour = 77;

// Every letter is two pixels, one of its body and one of its shade.
std::shared_ptr<ui::MetalArt> letter_art() {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.advance.fill(6);
        for (auto& glyph : face.glyphs) {
            glyph = {{.x = 2, .y = 3, .slot = 1}, {.x = 3, .y = 3, .slot = 0}};
        }
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    for (std::uint8_t grey = 0; grey < 64; ++grey) {  // the colour search passes over the highest red a palette has
        art->palette[std::size_t{100} + grey] = {grey, grey, grey};
    }
    art->palette[kShade] = {11, 11, 13};
    art->palette[kBand] = {1, 14, 1};
    art->palette[kLacks] = {18, 36, 14};
    art->palette[kPlain] = {25, 42, 19};
    art->palette[kHas] = {34, 50, 24};
    art->palette[kBright] = {46, 57, 34};
    art->palette[kWhite] = {52, 52, 55};
    art->palette[kBrightWhite] = {60, 60, 62};
    art->palette[kFaintLine] = {0, 5, 0};
    art->palette[kLine] = {0, 19, 0};
    return art;
}

ui::InputEvent pointer(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = ui::MouseButton::left;
    return e;
}
void point_at(ui::Screen& s, render::Point at) {
    s.handle(pointer(ui::InputEvent::Type::mouse_move, at));
}
// How many pixels of a place have each colour; black ones do not count.
std::map<int, int> colours_in(const ui::Surface& surface, const render::Rect& place) {
    std::map<int, int> out;
    for (std::int32_t y = place.y; y < place.y + place.h; ++y) {
        for (std::int32_t x = place.x; x < place.x + place.w; ++x) {
            if (const int colour = surface.pixels().at({x, y}); colour != 0) {
                ++out[colour];
            }
        }
    }
    return out;
}
}  // namespace

TEST_CASE("technology tree: the letters under the pointer have no green edge, their band stays (#2627)", "[ui][book]") {
    constexpr render::Size kCanvas{1280, 540};
    std::vector<ui::TreeBranch> branches(8);
    for (ui::TreeBranch& b : branches) {
        b.lines.push_back({.kind = ui::TreeLineKind::field, .text = "Field"});
        b.lines.push_back({.kind = ui::TreeLineKind::open, .text = "Line", .page = 1});
    }
    ui::TechTreeScreen tree(letter_art(), branches, Language::english,
                            [](std::size_t) { return ui::Transition::stay(); });
    tree.set_canvas(kCanvas);
    ui::Surface surface;
    surface.set_size(kCanvas);
    tree.draw(surface);
    const render::Rect body = tree.layout().body;
    const render::Rect line{body.x, body.y + ui::kTreeLine, tree.layout().column_width - 4, ui::kTreeLine - 1};
    CHECK(colours_in(surface, line).contains(kLacks));  // open: the dark green
    point_at(tree, {line.x + 20, line.y + 4});
    tree.draw(surface);
    const auto found = colours_in(surface, line);
    CHECK(found.contains(kBright));
    CHECK_FALSE(found.contains(kLacks));
    CHECK(found.at(kBand) > 500);
}
