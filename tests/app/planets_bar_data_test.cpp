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
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// A made-up game with the player's own pictures; the viewer knows the whole galaxy.
app::Session game(const std::string& data, save::SidecarMode mode) {
    constexpr std::size_t kLoreByte = 0xE75;
    auto built = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(built.has_value());
    built->players[0].raw[kLoreByte] = 1;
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

void send(ui::ScreenStack& stack, ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = ui::MouseButton::left;
    stack.handle(e);
}

void click(ui::ScreenStack& stack, render::Point at) {
    send(stack, ui::InputEvent::Type::mouse_move, at);
    send(stack, ui::InputEvent::Type::mouse_down, at);
    send(stack, ui::InputEvent::Type::mouse_up, at);
}

// The list with every planet of the galaxy on it.
const ui::PlanetsListScreen& open_list(app::Session& s, ui::ScreenStack& stack) {
    auto screen = app::open_planets_list(s);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen);
    stack.push(std::move(*screen));
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::character;
    key.character = '5';
    stack.handle(key);
    const auto& list = dynamic_cast<const ui::PlanetsListScreen&>(*stack.top());
    REQUIRE(list.state().list.order.size() > 30);
    return list;
}

}  // namespace

TEST_CASE("planets bar: the Remake's goes from the heading row to the end of the table (#2986, needs MOO2_LBX_DIR)",
          "[app][planets][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = game(data, save::SidecarMode::modern);
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}, render::Size{640, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        ui::ScreenStack stack;
        stack.set_canvas(canvas);
        const ui::PlanetsListScreen& list = open_list(s, stack);
        ui::Surface to;
        stack.draw(to);
        const std::int32_t left = 418 + canvas.w - 640, top = 12, last = canvas.h - 10;
        // Both rails go through from one end to the other; only the corners differ.
        for (const std::int32_t x : {0, 1, 2, 16, 17, 18}) {
            int other = 0;
            for (std::int32_t y = top + 1; y < last; ++y) {
                other += to.pixels().at({left + x, y}) != to.pixels().at({left + x, top + 1}) ? 1 : 0;
            }
            CAPTURE(x);
            CHECK(other == 0);
        }
        // The corners of the buttons take a click.
        click(stack, {left + 18, last});
        CHECK(list.state().first == 1);
        click(stack, {left, top});
        CHECK(list.state().first == 0);
    }
}

TEST_CASE("planets bar: Classic shows and clicks the original's (#2986, needs MOO2_LBX_DIR)",
          "[app][planets][classic][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = game(data, save::SidecarMode::classic);
    ui::ScreenStack stack;
    const ui::PlanetsListScreen& list = open_list(s, stack);
    CHECK_FALSE(list.art().frame_bar);
    ui::Surface shown, wanted;
    stack.draw(shown);
    const auto art = ui::load_planets_list_art(*s.assets, list.view());
    REQUIRE(art);
    ui::draw_planets_list(wanted, **art, list.view(), list.state());
    int other = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 418; x < 437; ++x) {
            other += shown.pixels().at({x, y}) != wanted.pixels().at({x, y}) ? 1 : 0;
        }
    }
    CHECK(other == 0);
    click(stack, {436, 470});  // the frame beside the original's arrows
    click(stack, {418, 469});
    CHECK(list.state().first == 0);
    click(stack, {427, 457});
    CHECK(list.state().first == 1);
}

TEST_CASE("planets bar: a bar painted by a mod is shown as it is painted (#2945, #2986, needs MOO2_LBX_DIR)",
          "[app][planets][mods][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    app::Session s = game(data, save::SidecarMode::modern);
    constexpr std::size_t kBackground = 0, kBar = 13;  // entries of the list's archive
    for (const std::size_t painted : {kBackground, kBar}) {
        CAPTURE(painted);
        const auto bytes = s.files->entry("PLNTSUM.LBX", painted);
        REQUIRE(bytes);
        ui::Assets::OwnPictures pictures;
        pictures[{"PLNTSUM.LBX", painted}] =
            std::make_shared<const std::vector<std::uint8_t>>(bytes->begin(), bytes->end());
        REQUIRE(s.assets->set_own_pictures(std::move(pictures)));
        ui::ScreenStack stack;
        const ui::PlanetsListScreen& list = open_list(s, stack);
        CHECK((list.art().frame_bar != nullptr) == (painted == kBackground));
        click(stack, {427, 457});
        CHECK(list.state().first == 1);
    }
}
