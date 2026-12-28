// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Presses that come while a turn is worked out (#1504): the whole program with an input script. `key` counts in its
// tick; `window_click` goes through the window library and counts one round later, as a click made meanwhile does.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kStart = 35000;

// Turns the program ends with this script on a new game of one human, made of the synthetic data.
int turns_of(const std::string& script, bool classic) {
    const fs::path data = test::make_galaxy_data("openmoo2-early-press", true);
    constexpr std::array<sim::HumanSetup, 1> kHuman{{{5, 0}}};
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    settings.difficulty = 2;
    auto game = save::build_new_game_save(
        test::make_input(settings, 0x1504, test::plain_picks(), std::span<const sim::HumanSetup>{kHuman}), "early");
    REQUIRE(game.has_value());
    REQUIRE(game->header.stardate_x10 == kStart);
    // Something to research (docs/re/research.md), so no question about it comes after the turns.
    constexpr std::size_t kFieldState = 0xC4, kFields = 83;
    constexpr std::uint8_t kResearchable = 2;
    const auto& human = game->players[0].raw;
    std::size_t field = 1;
    while (field < kFields && human[kFieldState + field] != kResearchable) {
        ++field;
    }
    REQUIRE(field < kFields);
    game->players[0].research_target = static_cast<std::uint8_t>(field);
    // And something to build: the screen of a colony with an empty list opens after the turn, and these data lack its
    // pictures.
    for (save::Colony& colony : game->colonies) {
        colony.queue[0] = sim::kQueueTradeGoods;
    }
    const fs::path file = data / "START.GAM";
    REQUIRE(save::write_original_save_file(file, *game).has_value());
    fs::remove(data / "AFTER.GAM");  // of the script before
    std::ofstream(data / "script.txt", std::ios::binary) << script;
    app::Options o;
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.presentation = classic ? app::Presentation::classic : app::Presentation::modern;
    o.data_dir = content::to_utf8(data);
    o.load = content::to_utf8(file);
    o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    o.input_script = content::to_utf8(data / "script.txt");
    o.save_dir = content::to_utf8(data / "saves");
    o.save_to = content::to_utf8(data / "AFTER.GAM");  // written at the end of every turn
    REQUIRE(app::run(o) == 0);
    if (!fs::exists(data / "AFTER.GAM")) {
        return 0;
    }
    const auto after = save::load_save_with_sidecar(data / "AFTER.GAM");
    REQUIRE(after.has_value());
    return static_cast<int>(after->save.header.stardate_x10) - kStart;
}

}  // namespace

TEST_CASE("a second press on TURN while the turn is worked out ends no other turn, in the Remake (#1504)",
          "[app][turn][input-script]") {
    CHECK(turns_of("at 10 key t\nat 80 move 5 5\n", false) == 1);
    // Meanwhile: once, and as often as somebody can hammer.
    CHECK(turns_of("at 10 key t\nat 10 window_click 576 454\nat 80 move 5 5\n", false) == 1);
    CHECK(turns_of("at 10 key t\nat 10 window_click 576 454\nat 10 window_click 576 454\nat 80 move 5 5\n", false) ==
          1);
    // Both by the mouse, and the second one a moment after the turn: an ordinary double click.
    CHECK(turns_of("at 10 window_click 576 454\nat 18 window_click 576 454\nat 80 move 5 5\n", false) == 1);
    CHECK(turns_of("at 10 key t\nat 18 key t\nat 80 move 5 5\n", false) == 1);
    // Whoever looks first ends the next turn.
    CHECK(turns_of("at 10 window_click 576 454\nat 40 window_click 576 454\nat 80 move 5 5\n", false) == 2);
    CHECK(turns_of("at 10 key t\nat 40 key t\nat 70 key t\nat 90 move 5 5\n", false) == 3);
}

// Seen in the running original: four presses of T within 160 ms, all while the first turn runs, end four turns
// (docs/re/input-fields.md).
TEST_CASE("Classic has no rest after a turn: every press on TURN ends one (#1504)",
          "[app][turn][input-script][classic]") {
    CHECK(turns_of("at 10 key t\nat 10 window_click 576 454\nat 10 window_click 576 454\nat 80 move 5 5\n", true) == 3);
    CHECK(turns_of("at 10 key t\nat 18 key t\nat 80 move 5 5\n", true) == 2);
}

TEST_CASE("the main loop works out no picture while nobody sees the window, and the turns go on (#1852)",
          "[app][turn][input-script]") {
    CHECK(turns_of("at 2 minimise on\nat 10 key t\nat 40 key t\nat 60 minimise off\nat 80 move 5 5\n", false) == 2);
    // 81 rounds, those of the ticks 2 to 59 without a picture.
    CHECK(app::pictures_worked_out() == 23);
}
