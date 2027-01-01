// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's mouse pointer overlay (docs/re/mouse-pointer.md), with synthetic cursor images; that every screen has
// the pointer of its own colours needs the player's data.
#include "openmoo2/ui/pointer.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "openmoo2/ui/plain_arrow.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/pointer_set.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/research_advisor.hpp"
#include "openmoo2/ui/science_screen.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

// Cursor n (1-based number) gets index 10 + n on its diagonal and on the last column, everything else transparent.
formats::PaletteEntry synthetic_images() {
    formats::PaletteEntry e;
    constexpr std::size_t kSide = formats::kCursorSize;
    for (std::size_t n = 0; n < formats::kCursorCount; ++n) {
        for (std::size_t i = 0; i < kSide; ++i) {
            e.cursors[n][i * kSide + i] = static_cast<std::uint8_t>(11 + n);
            e.cursors[n][i * kSide + (kSide - 1)] = static_cast<std::uint8_t>(11 + n);
        }
    }
    return e;
}

// A screen without pointer targets, and one with a target.
class PlainScreen final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "plain"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    void draw(ui::Surface&) override {}
};

class TargetScreen final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "target"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override {
        return at.x >= 100 ? 17 : ui::kPointerNone;
    }
    void draw(ui::Surface&) override {}
};

}  // namespace

TEST_CASE("pointer: top-left corner at the position, index 0 transparent", "[ui][pointer]") {
    const formats::PaletteEntry images = synthetic_images();
    render::Framebuffer8 fb({64, 64}, 3);
    REQUIRE(ui::draw_pointer(fb, images, 1, {10, 20}));
    CHECK(fb.at({10, 20}) == 11);  // image pixel (0, 0): the tip sits exactly at the mouse position
    CHECK(fb.at({10 + 23, 20 + 23}) == 11);
    CHECK(fb.at({10 + 23, 20}) == 11);  // last column
    CHECK(fb.at({10 + 1, 20}) == 3);    // transparent: the frame shows through
    CHECK(fb.at({9, 19}) == 3);
    CHECK(fb.at({10 + 24, 20 + 24}) == 3);
}

TEST_CASE("pointer: cursor numbers are 1-based, others draw nothing", "[ui][pointer]") {
    const formats::PaletteEntry images = synthetic_images();
    render::Framebuffer8 fb({64, 64}, 0);
    REQUIRE(ui::draw_pointer(fb, images, 20, {0, 0}));
    CHECK(fb.at({0, 0}) == 30);  // number 20 = image 19
    CHECK_FALSE(ui::draw_pointer(fb, images, 0, {0, 0}));
    CHECK_FALSE(ui::draw_pointer(fb, images, 21, {0, 0}));
    CHECK_FALSE(ui::draw_pointer(fb, images, -1, {0, 0}));
    render::Framebuffer8 fb2({64, 64}, 0);
    REQUIRE(ui::draw_pointer(fb2, images, 2, {0, 0}));
    CHECK(fb2.at({5, 5}) == 12);
}

TEST_CASE("pointer: cut at every edge of the target like the original's at the screen edge", "[ui][pointer]") {
    const formats::PaletteEntry images = synthetic_images();
    render::Framebuffer8 fb(ui::kScreenSize, 0);
    // Bottom-right corner: 14 columns x 17 rows of the image stay inside (as the verified capture of the original).
    REQUIRE(ui::draw_pointer(fb, images, 1, {626, 463}));
    CHECK(fb.at({626, 463}) == 11);
    CHECK(fb.at({639, 476}) == 11);  // image pixel (13, 13), the last visible column
    CHECK(fb.at({639, 479}) == 0);
    int drawn = 0;
    for (const std::uint8_t v : fb.pixels()) {
        drawn += v != 0 ? 1 : 0;
    }
    // the last image column is cut away: only the diagonal pixels (i, i) with i = 0..13 are visible
    CHECK(drawn == 14);
    // Partly off the left / top edge (not reachable in the original, handled for the Modern bars).
    render::Framebuffer8 fb2(ui::kScreenSize, 0);
    REQUIRE(ui::draw_pointer(fb2, images, 1, {-20, -20}));
    CHECK(fb2.at({0, 0}) == 11);  // image pixel (20, 20)
    CHECK(fb2.at({3, 3}) == 11);  // image pixel (23, 23)
    CHECK(fb2.at({4, 4}) == 0);
}

TEST_CASE("pointer: screens choose the cursor, the stack asks the top screen", "[ui][pointer]") {
    ui::ScreenStack stack;
    CHECK(stack.pointer_cursor({5, 5}) == ui::kPointerNone);
    stack.push(std::make_unique<PlainScreen>());
    CHECK(stack.pointer_cursor({5, 5}) == ui::kPointerNormal);  // default of every screen
    stack.push(std::make_unique<TargetScreen>());
    CHECK(stack.pointer_cursor({5, 5}) == ui::kPointerNone);
    CHECK(stack.pointer_cursor({100, 5}) == 17);
}

TEST_CASE("pointer: the surface carries the images of the screen's palette", "[ui][pointer]") {
    ui::Surface s;
    CHECK(s.pointer_images() == nullptr);
    auto images = std::make_shared<const formats::PaletteEntry>(synthetic_images());
    s.set_pointer_images(images);
    CHECK(s.pointer_images() == images);
}

TEST_CASE("pointer: the original draws it at even columns, rows as they are (#1018)", "[ui][pointer]") {
    CHECK(ui::original_pointer_place({177, 41}) == render::Point{176, 41});
    CHECK(ui::original_pointer_place({176, 40}) == render::Point{176, 40});
    CHECK(ui::original_pointer_place({1, 0}) == render::Point{0, 0});
    CHECK(ui::original_pointer_place({639, 479}) == render::Point{638, 479});
}

TEST_CASE("pointer: a picture of a screen's own stands for every number (#1752)", "[ui][pointer]") {
    render::Sprite picture;
    picture.size = {24, 24};
    picture.coding = render::Sprite::Coding::raw;
    picture.bytes.assign(24 * 24, 0);
    picture.bytes[0] = 9;
    picture.bytes[5 * 24 + 7] = 12;
    const auto images = ui::pointer_from(picture);
    REQUIRE(images != nullptr);
    for (const auto& cursor : images->cursors) {
        CHECK(cursor[0] == 9);
        CHECK(cursor[5 * 24 + 7] == 12);
        CHECK(cursor[1] == 0);
    }
    render::Sprite small = picture;  // a smaller one leaves the rest empty
    small.size = {2, 1};
    small.bytes = {4, 5};
    CHECK(ui::pointer_from(small)->cursors[0][1] == 5);
    CHECK(ui::pointer_from(small)->cursors[0][24] == 0);
}

namespace {

// How far the first pointer picture of `own`, in the colours `colours`, is from the map's: the difference of the three
// colour parts (0..63 each) on average over the points both have.
int apart(const formats::PaletteEntry& map, const formats::PaletteEntry& own, const formats::Vga6Palette& colours) {
    int sum = 0;
    int points = 0;
    for (std::size_t i = 0; i < map.cursors[0].size(); ++i) {
        const std::uint8_t a = map.cursors[0][i];
        const std::uint8_t b = own.cursors[0][i];
        if (a != 0 && b != 0) {
            const formats::Vga6& x = map.colours[a];
            const formats::Vga6& y = colours[b];
            sum += std::abs(x.r - y.r) + std::abs(x.g - y.g) + std::abs(x.b - y.b);
            ++points;
        }
    }
    return points == 0 ? 999 : sum / points;
}

}  // namespace

TEST_CASE("pointer: every screen shows the steel blue one in its own colours (#1752, needs MOO2_LBX_DIR)",
          "[ui][pointer][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(dir);
    REQUIRE(files.error().empty());
    ui::Assets assets(files);
    const auto map = assets.font_palette(0);
    REQUIRE(map);
    const auto check = [&](const std::string& name, const auto& art, int most = 14) {
        INFO(name);
        REQUIRE(art);
        REQUIRE((*art)->palette);
        REQUIRE((*art)->pointer_images != nullptr);
        ui::Surface surface;
        surface.apply(*(*art)->palette);
        CHECK(apart(**map, *(*art)->pointer_images, surface.palette()) <= most);
        // The map's pictures in these colours are the fault that was seen: orange, brown, grey.
        CHECK(apart(**map, **map, surface.palette()) >= 40);
    };
    check("colonies list", ui::load_colonies_list_art(assets, {}));
    check("planets list", ui::load_planets_list_art(assets, {}));
    check("race relations", ui::load_races_art(assets));
    check("council", ui::load_council_art(assets, {}));
    check("news", ui::load_news_art(assets, {}));
    check("room of the invaders", ui::load_invader_room_art(assets, 0));
    check("score", ui::load_score_art(assets));
    check("hall of fame", ui::load_hall_art(assets), 40);  // another tone there, with the original's own pictures
    for (std::uint8_t race = 0; race < 13; ++race) {
        sim::AudienceView view;
        view.race = race;
        check("audience of race " + std::to_string(race), ui::load_audience_art(assets, view));
    }
    // The laboratory brings its colours in parts; the pointer has those of the last 64.
    const auto science = ui::load_science_art(assets, 0, 1, {});
    REQUIRE(science);
    REQUIRE((*science)->palette);
    REQUIRE((*science)->pointer_images != nullptr);
    ui::Surface surface;
    surface.apply(*(*science)->palette);
    CHECK(apart(**map, *(*science)->pointer_images, surface.palette()) <= 30);
    // The scientist who asks for the next field: his colours, the room's, then those of the box.
    const auto advisor = ui::load_research_scientist(assets, 0);
    const auto box = assets.picture("TECHSEL.LBX", 0);
    REQUIRE(advisor);
    REQUIRE((*advisor)->pointer_images != nullptr);
    REQUIRE(box);
    REQUIRE((*box)->palette);
    ui::draw_research_scientist(surface, **advisor);
    CHECK(surface.pointer_images() == (*advisor)->pointer_images);
    surface.apply(*(*box)->palette);
    CHECK(apart(**map, *(*advisor)->pointer_images, surface.palette()) <= 30);
}

namespace {

// The original's picture as the window shows it, `side` pixels wide, and the pixel of it that clicks.
struct InWindow {
    render::Rgba32Image picture{};
    render::Point hot{};
    [[nodiscard]] std::array<int, 4> at(render::Point p) const {
        const std::size_t i = static_cast<std::size_t>(p.y) * picture.pitch() + static_cast<std::size_t>(p.x) * 4;
        return {picture.bytes[i], picture.bytes[i + 1], picture.bytes[i + 2], picture.bytes[i + 3]};
    }
};
InWindow in_window(const formats::PaletteEntry& images, const formats::Palette& palette, int number, std::int32_t hot,
                   std::int32_t side) {
    const auto film = ui::original_pointer_film(images, palette, number, hot);
    REQUIRE(film);
    return {render::pointer_in_size(film->pictures.front(), side),
            render::pointer_hot_in_size(film->hot, static_cast<std::int32_t>(formats::kCursorSize), side)};
}

}  // namespace

TEST_CASE("pointer size: the dot that clicks stays at every size (#2425)", "[ui][pointer]") {
    // One dot at the corner and one in the middle, as the two points that click.
    formats::PaletteEntry images{};
    images.cursors[0][0] = 7;
    images.cursors[0][12 * formats::kCursorSize + 12] = 9;
    formats::Palette palette{};
    palette.colors[7] = {250, 10, 10};
    palette.colors[9] = {10, 250, 10};
    for (const std::int32_t side : {12, 16, 24, 32, 48, 64, 96, 128, 256}) {
        INFO(side);
        const InWindow corner = in_window(images, palette, 1, 0, side);
        CHECK(corner.at({0, 0})[0] > corner.at({0, 0})[1]);
        CHECK(corner.at({0, 0})[3] > 0);
        CHECK(corner.hot.x < std::max(side / 24, 1));
        CHECK(corner.hot.y < std::max(side / 24, 1));
        const InWindow middle = in_window(images, palette, 1, ui::kBattlePointerHot, side);
        CHECK(middle.at(middle.hot)[1] > middle.at(middle.hot)[0]);
        CHECK(middle.at(middle.hot)[3] > 0);
    }
}

TEST_CASE("pointer size: a question drawn into the picture is larger in whole pixels (#2425)", "[ui][pointer]") {
    const formats::PaletteEntry all = synthetic_images();
    render::Framebuffer8 plain({96, 96}, 3), same({96, 96}, 3), twice({96, 96}, 3);
    REQUIRE(ui::draw_pointer(plain, all, 1, {5, 6}));
    REQUIRE(ui::draw_pointer(same, all, 1, {5, 6}, 100));
    CHECK(std::ranges::equal(plain.pixels(), same.pixels()));
    REQUIRE(ui::draw_pointer(twice, all, 1, {5, 6}, 200));
    for (std::int32_t y = 0; y < 48; ++y) {
        for (std::int32_t x = 0; x < 48; ++x) {
            CHECK(twice.at({5 + x, 6 + y}) == plain.at({5 + x / 2, 6 + y / 2}));
        }
    }
    for (const int percent : {134, 200, 400}) {  // the corner is where it was
        render::Framebuffer8 corner({128, 128}, 3);
        REQUIRE(ui::draw_pointer(corner, all, 1, {10, 10}, percent));
        CHECK(corner.at({10, 10}) == 11);
        CHECK(corner.at({9, 9}) == 3);
    }
    CHECK_FALSE(ui::draw_pointer(twice, all, 0, {0, 0}, 200));
}

TEST_CASE("pointer size: a question drawn into the picture stays readable (#2818)", "[ui][pointer]") {
    for (const auto& [chosen, percent] : {std::pair{50, 100}, {100, 100}, {150, 150}, {200, 200}}) {
        CHECK(ui::original_pointer_percent(chosen) == percent);
    }
}

TEST_CASE("pointer size: our plain arrow has its tip in the corner (#2425)", "[ui][pointer]") {
    for (const std::int32_t side : {8, 24, 48, 96, 256}) {
        INFO(side);
        const render::Rgba32Image arrow = ui::plain_arrow(side);
        REQUIRE(arrow.bytes.size() == static_cast<std::size_t>(arrow.size.h) * arrow.pitch());
        CHECK(arrow.size.w <= side);
        CHECK(arrow.size.h <= side);
        CHECK(arrow.size.h > side / 2);
        const auto alpha = [&](std::int32_t x, std::int32_t y) {
            return arrow.bytes[static_cast<std::size_t>(y) * arrow.pitch() + static_cast<std::size_t>(x) * 4 + 3];
        };
        CHECK(alpha(0, 0) > 0);
        CHECK(alpha(arrow.size.w - 1, 0) == 0);
        CHECK(alpha(0, arrow.size.h - 1) == 0);
    }
    // White inside, black at the edge.
    const render::Rgba32Image arrow = ui::plain_arrow(96);
    const auto red = [&](std::size_t x, std::size_t y) { return arrow.bytes[y * arrow.pitch() + x * 4]; };
    CHECK(red(10, 25) == 255);
    CHECK(red(0, 25) == 0);
}

TEST_CASE("pointer size: on every screen but the battle the corner clicks (#2425)", "[ui][pointer]") {
    ui::ScreenStack stack;
    CHECK(stack.pointer_hot(ui::kPointerNormal) == 0);
    stack.push(std::make_unique<TargetScreen>());
    CHECK(stack.pointer_hot(17) == 0);
}

// A clock made up here: a frame, and on it hands of one dot.
TEST_CASE("pointer size: a small clock keeps its thin hands (#2602)", "[ui][pointer]") {
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    constexpr std::uint8_t kFace = 2, kFrame = 4, kHand = 9;
    formats::PaletteEntry images{};
    const auto dot = [&images](std::int32_t x, std::int32_t y) -> std::uint8_t& {
        return images.cursors[6][static_cast<std::size_t>(y * kSide + x)];
    };
    for (std::int32_t y = 2; y < 21; ++y) {
        for (std::int32_t x = 2; x < 21; ++x) {
            dot(x, y) = x == 2 || y == 2 || x == 20 || y == 20 ? kFrame : kFace;
        }
    }
    for (std::int32_t i = 6; i <= 11; ++i) {
        dot(11, i) = kHand;
        dot(i, 11) = kHand;
    }
    formats::Palette palette{};
    palette.colors[kFace] = {40, 40, 40};
    palette.colors[kFrame] = {40, 40, 200};
    palette.colors[kHand] = {240, 40, 40};
    for (const std::int32_t side : {12, 13, 14, 16, 18}) {
        CAPTURE(side);
        const InWindow seen = in_window(images, palette, 7, 0, side);
        // The hands can be seen along a whole row and a whole column: clearly redder than the face.
        const auto red = [&](std::int32_t x, std::int32_t y) { return seen.at({x, y})[0] >= 80 ? 1 : 0; };
        std::int32_t rows = 0;
        std::int32_t columns = 0;
        for (std::int32_t i = 0; i < side; ++i) {
            std::int32_t across = 0;
            std::int32_t down = 0;
            for (std::int32_t k = 0; k < side; ++k) {
                across += red(k, i);
                down += red(i, k);
            }
            rows += across >= 3 ? 1 : 0;
            columns += down >= 3 ? 1 : 0;
        }
        CHECK(rows >= 1);
        CHECK(columns >= 1);
    }
}
