// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The mode of the program and the mode of the loaded game (#1515, docs/design/modes.md): a game of the Remake that
// Classic loads looks and acts as in Classic, and keeps its own rules and its own file format. Synthetic data only;
// the same on the player's data with every screen: classic_same_screens_data_test.cpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "running_game.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr auto kClassic = save::SidecarMode::classic;
constexpr auto kRemake = save::SidecarMode::modern;

// A program of one mode with a loaded save that a program of the other or the same mode has written.
struct Loaded {
    test::saves::Game game;
    ui::ScreenStack stack{};

    [[nodiscard]] ui::GalaxyMapScreen& map() { return dynamic_cast<ui::GalaxyMapScreen&>(*stack.top()); }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    void press(ui::Key k, char c = '\0') {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = c;
        stack.handle(e);
    }
    void mouse(ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = ui::MouseButton::left;
        stack.handle(e);
    }
};

std::unique_ptr<Loaded> load(const std::string& name, save::SidecarMode writer, save::SidecarMode program) {
    auto out = std::make_unique<Loaded>();
    out->game = test::saves::running_game(name, writer);
    app::Session& session = out->game.session;
    fs::create_directories(out->game.root);
    const fs::path file = app::game_save_path(session, out->game.root, "SAVE1");
    REQUIRE(app::write_game_save(session, *session.save, file).empty());
    session.program_mode = program;
    if (program == kClassic) {
        session.comforts = ComfortFeatures::none();
    }
    out->game.options.load = file.string();
    auto map = app::open_galaxy_map(out->game.options, session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    out->stack.set_fade_speed(0);
    out->stack.set_original_keys([program] { return program == kClassic; });
    out->stack.push(std::move(*map));
    REQUIRE(out->top() == "galaxy-map");
    return out;
}

}  // namespace

TEST_CASE("program mode: the two questions", "[app][mode][classic]") {
    app::Session s;
    s.program_mode = kClassic;
    s.game_mode = kRemake;  // Classic has loaded a game of the Remake
    CHECK(s.program_is_classic());
    CHECK_FALSE(s.program_is_remake());
    CHECK(s.game_is_remake());
    CHECK_FALSE(s.game_is_classic());
    s.game_takes_program_mode();  // the main menu: a new game
    CHECK(s.game_is_classic());
    s.program_mode.reset();  // a test that sets the game's mode alone
    CHECK(s.program_is_classic());
    s.game_mode = kRemake;
    CHECK(s.program_is_remake());
}

TEST_CASE("program mode: the map of a Remake game in Classic is the original's (#1515)", "[app][mode][classic]") {
    for (const auto writer : {kClassic, kRemake}) {
        INFO("written by " << (writer == kClassic ? "Classic" : "the Remake"));
        const auto p = load(writer == kClassic ? "openmoo2-mode-cc" : "openmoo2-mode-rc", writer, kClassic);
        CHECK(p->game.session.game_mode == writer);  // its rules and its file format
        const std::uint16_t whole = p->map().viewport().scale;
        // The wheel, the arrow keys and D do nothing.
        ui::InputEvent wheel;
        wheel.type = ui::InputEvent::Type::mouse_wheel;
        wheel.pos = {200, 150};
        wheel.button = ui::MouseButton::middle;
        wheel.wheel = 1;
        p->stack.handle(wheel);
        CHECK(p->map().viewport().scale == whole);
        p->press(ui::Key::character, 'd');
        CHECK(p->top() == "galaxy-map");
        // The key + asks for the place first, with the original's frame.
        p->press(ui::Key::character, '+');
        REQUIRE(p->top() == "map-zoom");
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            p->mouse(type, {200, 150});
        }
        REQUIRE(p->top() == "galaxy-map");
        CHECK(p->map().viewport().scale < whole);
        CHECK(p->game.session.map_camera.scale == 0);
        const auto x = p->map().viewport().x;
        p->press(ui::Key::right);
        CHECK(p->map().viewport().x == x);
        // The turn reads the zoom only in a game of Classic: the Remake's rules do not know it (#1233).
        CHECK((app::zoom_of_turn(p->game.session) != 0) == (writer == kClassic));
    }
}

TEST_CASE("program mode: the Remake shows its own map for a game of Classic (#1515)", "[app][mode]") {
    const auto p = load("openmoo2-mode-cr", kClassic, kRemake);
    CHECK(p->game.session.game_mode == kRemake);  // it is taken over
    p->press(ui::Key::character, '+');
    CHECK(p->top() == "galaxy-map");
    CHECK(p->game.session.map_camera.scale != 0);
}

TEST_CASE("program mode: only the Remake has a sound of its own at a new turn (#1515)", "[app][mode][classic]") {
    const auto sounds = [](save::SidecarMode writer, save::SidecarMode program, const std::string& name) {
        const auto p = load(name, writer, program);
        p->game.session.pending_effects.clear();
        const std::string err = app::end_turn(p->game.session);
        INFO(err);
        REQUIRE(err.empty());
        return std::ranges::count(p->game.session.pending_effects, audio::Effect::new_turn,
                                  &audio::EffectOrder::effect);
    };
    CHECK(sounds(kClassic, kClassic, "openmoo2-mode-sound-cc") == 0);
    CHECK(sounds(kRemake, kClassic, "openmoo2-mode-sound-rc") == 0);
    CHECK(sounds(kRemake, kRemake, "openmoo2-mode-sound-rr") == 1);
}

TEST_CASE("program mode: a Remake game that Classic saves stays one (#1515)", "[app][mode][sidecar]") {
    const auto p = load("openmoo2-mode-keep", kRemake, kClassic);
    const app::Session& session = p->game.session;
    CHECK(app::game_save_path(session, p->game.root, "SAVE2").filename() == "SAVE2.omsave");
    REQUIRE(app::write_auto_save(session).empty());
    CHECK(fs::exists(p->game.root / "SAVE10.omsave"));
}
