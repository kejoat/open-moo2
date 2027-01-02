// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scroll bar of the planets list as the program opens it (#2986): in the Remake it is built into the frame, from
// the heading row to the end of the table; in Classic every dot is the original's. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// A made-up game with the player's own pictures.
app::Session game(const std::string& data, save::SidecarMode mode) {
    auto built = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(built.has_value());
    app::Session s;
    s.rules = std::make_shared<const content::GameRules>(test::rules());
    s.save = std::make_shared<const save::SaveFile>(std::move(*built));
    s.save_name = "test";
    s.game_mode = mode;
    s.program_mode = mode;
    s.comforts = ComfortFeatures{};
    s.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(s);
    return s;
}

// The list as the program opens it.
const ui::ColoniesListScreen& open_list(app::Session& s, ui::ScreenStack& stack) {
    auto screen = app::open_colonies_list(s);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen);
    stack.push(std::move(*screen));
    return dynamic_cast<const ui::ColoniesListScreen&>(*stack.top());
}

}  // namespace

TEST_CASE("colonies bar: the Remake's stands on one axis in whole metal (#2987, needs MOO2_LBX_DIR)",
          "[app][colonies][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = game(data, save::SidecarMode::modern);
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}, render::Size{640, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        ui::ScreenStack stack;
        stack.set_canvas(canvas);
        const ui::ColoniesListScreen& list = open_list(s, stack);
        ui::Surface to;
        stack.draw(to);
        const formats::Palette shown = to.rgb_palette();
        const std::int32_t axis = 624 + canvas.w - 640, more = (canvas.h - 480) / 31 * 31;
        const auto grey = [&](std::int32_t x, std::int32_t y) {
            const formats::Rgb c = shown.colors[to.pixels().at({x, y})];
            return c.r == c.g && c.g == c.b ? int{c.r} : -1;
        };
        int other = 0;
        for (std::int32_t y = 13; y < 341 + more; ++y) {  // from the upper arrow to the end of the lower one
            for (std::int32_t d = 1; d <= 4; ++d) {
                const bool same =
                    shown.colors[to.pixels().at({axis - d, y})] == shown.colors[to.pixels().at({axis + d, y})];
                other += same ? 0 : 1;
            }
        }
        CHECK(other == 0);  // the list fits, so no handle stands in the track
        for (std::int32_t y = 37; y <= 316 + more; ++y) {
            CAPTURE(y);
            CHECK(grey(axis - 5, y) == 0x69);
            CHECK(grey(axis + 5, y) == 0x79);
            CHECK(grey(axis + 6, y) == 0x69);
        }
        CHECK(grey(axis, 37) == 0);
        CHECK(grey(axis, 316 + more) == 0);
        CHECK(grey(axis, 36) == 0x4D);
        CHECK(grey(axis, 317 + more) == 0x4D);
        CHECK(list.art().bar != nullptr);
    }
}

TEST_CASE(
    "colonies bar: Classic shows the original's, and a mod's background keeps its own (#2945, #2987, needs "
    "MOO2_LBX_DIR)",
    "[app][colonies][classic][mods][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        app::Session s = game(data, classic ? save::SidecarMode::classic : save::SidecarMode::modern);
        if (!classic) {  // a mod has painted the picture with the bar in it
            const auto bytes = s.files->entry("COLSUM.LBX", 0);
            REQUIRE(bytes);
            ui::Assets::OwnPictures pictures;
            pictures[{"COLSUM.LBX", 0}] =
                std::make_shared<const std::vector<std::uint8_t>>(bytes->begin(), bytes->end());
            REQUIRE(s.assets->set_own_pictures(std::move(pictures)));
        }
        ui::ScreenStack stack;
        const ui::ColoniesListScreen& list = open_list(s, stack);
        CHECK_FALSE(list.art().bar);
        const auto art = ui::load_colonies_list_art(*s.assets, list.view());
        REQUIRE(art);
        ui::Surface shown, wanted;
        stack.draw(shown);
        ui::draw_colonies_list(wanted, **art, list.view(), list.state());
        int other = 0;
        for (std::int32_t y = 0; y < 344; ++y) {
            for (std::int32_t x = 617; x < 632; ++x) {
                other += shown.pixels().at({x, y}) != wanted.pixels().at({x, y}) ? 1 : 0;
            }
        }
        CHECK(other == 0);
    }
}
