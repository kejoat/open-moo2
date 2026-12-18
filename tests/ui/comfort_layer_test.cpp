// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The layer with messages and tooltips (#234). No game data.
#include "openmoo2/ui/comfort_layer.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("comfort layer: a hint box stays inside the picture and away from the pointer", "[ui][comforts]") {
    for (const render::Size screen : {render::Size{640, 480}, render::Size{960, 480}}) {
        for (std::int32_t y = 0; y < screen.h; y += 37) {
            for (std::int32_t x = 0; x < screen.w; x += 41) {
                const render::Rect r = ui::hint_rect({200, 45}, {x, y}, screen);
                CHECK(r.x >= 0);
                CHECK(r.y >= 0);
                CHECK(r.x + r.w <= screen.w);
                CHECK(r.y + r.h <= screen.h);
                CHECK_FALSE(r.contains({x, y}));
            }
        }
    }
}

TEST_CASE("comfort layer: a tooltip waits for the pointer to rest and leaves with it", "[ui][comforts]") {
    ui::ComfortLayer layer;
    layer.set_source([](render::Point p) { return p.x < 100 ? std::string{"left"} : std::string{}; });
    const auto rest = [&] {
        for (int i = 0; i < ui::kTooltipDelayTicks; ++i) {
            layer.tick();
        }
    };
    layer.pointer({10, 10});
    layer.tick();
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({20, 10});  // still the same thing
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({200, 10});
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip().empty());
    layer.pointer({10, 10});
    rest();
    layer.hide_tooltip();
    rest();
    CHECK(layer.shown_tooltip().empty());  // after a click it waits for the next move
    layer.message("saved");
    for (int i = 0; i < ui::kMessageTicks; ++i) {
        CHECK(layer.shown_message() == "saved");
        layer.tick();
    }
    CHECK(layer.shown_message().empty());
}
