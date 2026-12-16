// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tactical combat screen without game data: the set-up text, the layer offsets at the start, the ship offsets,
// facings and engine animation (docs/re/tactical-combat-screen.md). Data-gated comparison with captures:
// tactical_data_test.cpp.
#include "openmoo2/ui/tactical_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("tactical screen: layer offsets after centring the view are the view times 20, 80 and 160",
          "[ui][tactical]") {
    const auto l = ui::tactical_default_layers(9, 25);
    CHECK(l == std::array<std::int32_t, 6>{180, 20, 80, 80, 160, 160});  // read from two battles of the original
    CHECK(ui::tactical_default_layers(0, 0) == std::array<std::int32_t, 6>{0, 0, 0, 0, 0, 0});
    CHECK(ui::tactical_default_layers(49, 50)[0] == (49 * 20) % 640);
    CHECK(ui::tactical_default_layers(49, 50)[5] == (50 * 160) % 480);
}

TEST_CASE("tactical screen: a ship picture's place depends on the hull class and the facing quarter",
          "[ui][tactical]") {
    CHECK(ui::tactical_ship_offset(0, 0) == render::Point{-18, -19});  // verified against a capture
    CHECK(ui::tactical_ship_offset(2, 2) == render::Point{-8, -9});    // verified (a starbase)
    CHECK(ui::tactical_ship_offset(0, 8) == render::Point{-20, -19});  // quarter 1: two more to the left
    CHECK(ui::tactical_ship_offset(0, 12) == render::Point{-20, -20});
    CHECK(ui::tactical_ship_offset(0, 16) == render::Point{-18, -20});
    CHECK(ui::tactical_ship_offset(4, 0) == render::Point{2, 1});
    CHECK(ui::tactical_ship_offset(5, 0) == render::Point{2, 1});
}

TEST_CASE("tactical screen: facing steps and mirrorings", "[ui][tactical]") {
    CHECK(ui::tactical_facing(0).step == 0);
    CHECK_FALSE(ui::tactical_facing(0).flip_x);
    CHECK(ui::tactical_facing(4).step == 4);
    const auto left = ui::tactical_facing(8);
    CHECK(left.step == 0);
    CHECK(left.flip_x);
    CHECK_FALSE(left.flip_y);
    CHECK(ui::tactical_facing(6).step == 2);
    CHECK(ui::tactical_facing(12).step == 4);
    CHECK(ui::tactical_facing(12).flip_y);
    const auto back = ui::tactical_facing(16);
    CHECK(back.step == 0);
    CHECK(back.flip_y);
    CHECK_FALSE(back.flip_x);
}

TEST_CASE("tactical screen: the engine animation runs 1, 2, 3, 2 and differs by slot", "[ui][tactical]") {
    CHECK(ui::tactical_engine_frame(0, 0) == 1);
    CHECK(ui::tactical_engine_frame(2, 0) == 2);
    CHECK(ui::tactical_engine_frame(4, 0) == 3);
    CHECK(ui::tactical_engine_frame(6, 0) == 2);
    CHECK(ui::tactical_engine_frame(8, 0) == 1);
    CHECK(ui::tactical_engine_frame(1, 0) == 1);  // two ticks per step
    CHECK(ui::tactical_engine_frame(0, 1) == 2);
    CHECK(ui::tactical_engine_frame(0, 4) == 1);
}

TEST_CASE("tactical screen: a set-up text is read and written back", "[ui][tactical]") {
    const std::string text =
        "# a battle\nviewer 0\nattacker 0\nview 9 25\ntick 12\nnebula 1\nselected 2\nhover 3 4\nplanet 8 2\n"
        "ship 0 1 7 65 34 0 3 0 1\nship 2 0 0 25 34 8 0 0 0  # a frigate\n";
    auto setup = ui::parse_tactical_setup(text);
    REQUIRE(setup);
    CHECK(setup->view_x == 9);
    CHECK(setup->nebula);
    CHECK(setup->selected == 2);
    CHECK(setup->planet_type == 8);
    CHECK_FALSE(setup->layers_given);
    CHECK(setup->layers == ui::tactical_default_layers(9, 25));
    REQUIRE(setup->ships.size() == 2);
    CHECK(setup->ships[0].removed);
    CHECK(setup->ships[1].facing == 8);
    auto again = ui::parse_tactical_setup(ui::format_tactical_setup(*setup));
    REQUIRE(again);
    CHECK(again->ships == setup->ships);
    CHECK(again->layers == setup->layers);
    CHECK(again->hover_x == 3);
}

TEST_CASE("tactical screen: bad set-up texts are refused with the line", "[ui][tactical]") {
    auto bad = ui::parse_tactical_setup("viewer 0\nview 9\n");
    REQUIRE_FALSE(bad);
    CHECK(bad.error().find("line 2") != std::string::npos);
    CHECK_FALSE(ui::parse_tactical_setup("view x y\n"));
    CHECK_FALSE(ui::parse_tactical_setup("view 60 0\n"));
    CHECK_FALSE(ui::parse_tactical_setup("ship 1 0 9 0 0 0 0 0 0\n"));  // colour 9
    CHECK_FALSE(ui::parse_tactical_setup("colour 3\n"));
    CHECK(ui::parse_tactical_setup(""));
}
