// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The frame that grows to a box over the galaxy map (#259). The numbers come from stopped steps of the original.
#include "openmoo2/ui/growing_box.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
using ui::growing_frame;
using ui::GrowingFrame;

namespace {

// A box screen for the growing animation.
class Box final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "box"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::pop(); }
    void draw(ui::Surface& /*surface*/) override {}
};

}  // namespace

TEST_CASE("growing box: the steps of the frame", "[ui][settings-switches]") {
    const render::Rect system{180, 148, 347, 273};
    CHECK(growing_frame({243, 103}, system, 0) == GrowingFrame{{243, 103}, 0, 0});
    CHECK(growing_frame({243, 103}, system, 4) == GrowingFrame{{351, 119}, -137, 108});
    CHECK(growing_frame({243, 103}, system, 10) == GrowingFrame{{180, 148}, 344, 270});
    CHECK(growing_frame({253, 93}, {329, 229, 198, 192}, 4) == GrowingFrame{{281, 145}, 78, 75});
    // Up and to the left of the star: both sizes are negative.
    const GrowingFrame up = growing_frame({500, 400}, {22, 22, 347, 273}, 9);
    CHECK(up.w < 0);
    CHECK(up.h < 0);
    CHECK(up.at.x + up.w >= 22);
    CHECK(up.at.y + up.h >= 22);
}

TEST_CASE("growing box: eleven steps, then the box takes its place", "[ui][settings-switches]") {
    ui::GrowingBoxScreen screen({100, 100}, {180, 148, 347, 273}, 1234, std::make_unique<Box>());
    ui::Surface surface;
    for (int k = 0; k < ui::kGrowingSteps; ++k) {
        screen.draw(surface);
        CHECK(screen.tick().kind == ui::Transition::Kind::stay);
    }
    screen.draw(surface);
    CHECK(surface.pixels().at({300, 149}) >= 14);
    CHECK(surface.pixels().at({300, 160}) == 0);
    ui::Transition end = screen.tick();
    REQUIRE(end.kind == ui::Transition::Kind::replace);
    CHECK(end.next->name() == "box");
}
