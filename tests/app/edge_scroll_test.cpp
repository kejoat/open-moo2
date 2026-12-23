// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Scrolling the galaxy map at the window's edge (#437): edges and corners, the setting, boxes, Classic.
#include "openmoo2/app/edge_scroll.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

constexpr render::Size kWindow{1280, 960};

// A galaxy twice the original's screen size at whole zoom.
sim::GalaxyView galaxy() {
    sim::GalaxyView v;
    v.width = 1518;
    v.height = 1200;
    return v;
}

class Box final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::pop(); }
    void draw(ui::Surface&) override {}
};

// The map zoomed to the middle of the galaxy.
struct Zoomed {
    ui::MapCamera camera{.scale = 10, .middle = {759, 600}};
    ui::ScreenStack stack;
    app::EdgeScroll edge;
    ComfortFeatures on;

    Zoomed() {
        auto map = std::make_unique<ui::GalaxyMapScreen>(galaxy(), ui::MapViewport::whole_galaxy(30, 3), nullptr);
        map->set_camera(&camera);
        stack.push(std::move(map));
        on.edge_scroll = true;
    }
    render::Point moved_from(render::Point at) {
        const render::Point before = camera.middle;
        edge.pointer(at, kWindow, app::kEdgeWindowMargin);
        edge.tick(stack, on);
        return {camera.middle.x - before.x, camera.middle.y - before.y};
    }
};

}  // namespace

TEST_CASE("edge scroll: the direction of each edge and corner", "[ui][galaxy]") {
    const auto at = [](std::int32_t x, std::int32_t y) { return ui::edge_direction({x, y}, kWindow, 6); };
    CHECK(at(640, 480) == render::Point{0, 0});
    CHECK(at(0, 480) == render::Point{-1, 0});
    CHECK(at(5, 480) == render::Point{-1, 0});
    CHECK(at(6, 480) == render::Point{0, 0});
    CHECK(at(1279, 480) == render::Point{1, 0});
    CHECK(at(640, 0) == render::Point{0, -1});
    CHECK(at(640, 959) == render::Point{0, 1});
    CHECK(at(0, 0) == render::Point{-1, -1});
    CHECK(at(1279, 959) == render::Point{1, 1});
    CHECK(at(-1, 480) == render::Point{0, 0});  // outside the window
    CHECK(at(1280, 480) == render::Point{0, 0});
}

TEST_CASE("edge scroll: the zoomed map moves at the edges and stays within the galaxy", "[app][comforts]") {
    Zoomed z;
    CHECK(z.moved_from({640, 480}) == render::Point{0, 0});
    CHECK(z.moved_from({0, 480}).x < 0);
    CHECK(z.moved_from({1279, 480}).x > 0);
    CHECK(z.moved_from({640, 0}).y < 0);
    CHECK(z.moved_from({640, 959}).y > 0);
    const render::Point corner = z.moved_from({0, 0});
    CHECK((corner.x < 0 && corner.y < 0));
    for (int i = 0; i < 500; ++i) {
        z.moved_from({0, 0});
    }
    CHECK(z.moved_from({0, 0}) == render::Point{0, 0});  // the galaxy's corner
    // On a canvas with more rows the galaxy's last row stops above the button bar (#503).
    z.stack.set_canvas({960, 540});
    for (int i = 0; i < 500; ++i) {
        z.moved_from({640, 959});
    }
    CHECK(z.moved_from({640, 959}) == render::Point{0, 0});
    CHECK(dynamic_cast<const ui::GalaxyMapScreen&>(*z.stack.top()).viewport().to_screen(0, 1200).y == 481);
    z.edge.left();
    CHECK_FALSE(z.edge.tick(z.stack, z.on));
}

TEST_CASE("edge scroll: nothing without the setting, under a box, at the whole galaxy or in Classic",
          "[app][comforts][classic]") {
    CHECK_FALSE(ComfortFeatures{}.edge_scroll);        // off at first
    CHECK_FALSE(ComfortFeatures::none().edge_scroll);  // what Classic gets
    ComfortSettings stored;
    stored.comforts.edge_scroll = true;
    CHECK_FALSE(effective_comfort_settings(stored, true).comforts.edge_scroll);
    CHECK(effective_comfort_settings(stored, false).comforts.edge_scroll);

    Zoomed z;
    z.on.edge_scroll = false;
    CHECK(z.moved_from({0, 0}) == render::Point{0, 0});
    z.on.edge_scroll = true;
    z.stack.push(std::make_unique<Box>());
    CHECK(z.moved_from({0, 0}) == render::Point{0, 0});

    Zoomed whole;
    whole.camera = {};
    CHECK(whole.moved_from({0, 0}) == render::Point{0, 0});

    // Classic's map has no camera.
    ui::GalaxyMapScreen classic(galaxy(), ui::MapViewport::whole_galaxy(30, 3), nullptr);
    CHECK_FALSE(classic.scroll_edge({1, 1}));
}
