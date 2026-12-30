// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Presses that come while a turn is worked out (#1504): the whole program with an input script. `key` counts in its
// tick; `window_click` goes through the window library and counts one round later, as a click made meanwhile does.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include "../made_up_png.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/frame_tries.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kStart = 35000;

// A run of the program: `slow` = so many milliseconds longer takes every turn, `columns` = of a wide picture.
struct Run {
    std::string script{};
    bool classic = false;
    int slow = 0;
    int columns = 0;
    int fails = 0;  // so often the picture with the sign does not reach the window
    std::optional<app::PointerStyle> pointer{};
    bool turn_wait = true;   // off: quiet turns follow each other by themselves
    std::string settings{};  // lines of the settings file
};
// The turns it ends, and the game after the last one.
struct Played {
    int turns = 0;
    save::Bytes game{};
    std::string later{};  // the picture of a tick long after the turn, with the pointer
};

// Runs the program with this script on a new game of one human, made of the synthetic data.
Played play(const Run& how) {
    const auto& [script, classic, slow, columns, fails, pointer, turn_wait, settings_lines] = how;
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
    // The player's own pointers: only the one for every day, so the original's clock stands in for the wait.
    fs::create_directories(data / "pictures" / "pointers");
    const auto own = test::square_png(32, {250, 0, 250, 255});
    std::ofstream(data / "pictures" / "pointers" / "normal.png", std::ios::binary)
        .write(reinterpret_cast<const char*>(own.data()), static_cast<std::streamsize>(own.size()));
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
    o.test_slow_turn = slow;
    o.pointer = pointer;
    if (!turn_wait || !settings_lines.empty()) {
        std::ofstream(data / "wait.ini", std::ios::binary)
            << (turn_wait ? "" : "game_turn_wait = false\n") << settings_lines;
        o.settings_file = content::to_utf8(data / "wait.ini");
    }
    o.canvas_width = columns;
    o.test_busy_fails = fails;
    o.busy_shot = content::to_utf8(data / "busy.png");
    fs::remove(data / "busy.png");
    const fs::path later = data / "later.png";
    fs::remove(later);
    o.snap_pointer = true;
    o.snap_at.emplace_back(70, content::to_utf8(later));
    REQUIRE(app::run(o) == 0);
    ui::set_access_look({});  // of the settings file: the next test begins without
    std::ifstream shown(later, std::ios::binary);
    const std::string picture{std::istreambuf_iterator<char>(shown), std::istreambuf_iterator<char>()};
    CHECK(fs::exists(data / "busy.png") == (app::busy_signs_shown() > 0));
    if (!fs::exists(data / "AFTER.GAM")) {
        return {.later = picture};
    }
    const auto after = save::load_save_with_sidecar(data / "AFTER.GAM");
    REQUIRE(after.has_value());
    auto bytes = save::serialize_save(after->save, "after");
    REQUIRE(bytes.has_value());
    return {static_cast<int>(after->save.header.stardate_x10) - kStart, std::move(*bytes), picture};
}

int turns_of(const std::string& script, bool classic) {
    return play({.script = script, .classic = classic}).turns;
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

// Slow and quick are far from the half second after which the sign comes, so a busy computer changes nothing.
TEST_CASE("a turn that takes longer gets a sign, and what is pressed meanwhile is not done (#2121)",
          "[app][turn][input-script]") {
    const std::string once = "at 10 key t\nat 80 move 5 5\n";
    // The clicks wait in the system's queue for the whole turn, which answers the system meanwhile.
    const std::string pressed = "at 10 window_click 576 454\nat 10 window_click 576 454\nat 10 key t\nat 80 move 5 5\n";
    for (const int columns : {0, 1000}) {
        INFO("columns " << columns);
        const Played quick = play({.script = once, .columns = columns});
        CHECK(quick.turns == 1);
        const Played slow = play({.script = pressed, .slow = 900, .columns = columns});
        CHECK(app::busy_signs_shown() == 1);  // once, however long the turn takes
        CHECK(slow.turns == 1);
        CHECK((slow.game == quick.game));  // the same turn
    }
}

TEST_CASE("a sign that cannot be drawn ends neither the turn nor the program (#2121)", "[app][turn][input-script]") {
    const std::string once = "at 10 key t\nat 80 move 5 5\n";
    const Played quick = play({.script = once});
    const Played slow =
        play({.script = once, .slow = 900, .fails = static_cast<int>(platform::kFramePauses.size()) + 1});
    CHECK(app::busy_signs_shown() == 0);
    CHECK(slow.turns == 1);
    CHECK((slow.game == quick.game));
}

TEST_CASE("Classic shows no sign while a turn is worked out, and keeps the presses (#2121)",
          "[app][turn][input-script][classic]") {
    const Played quick = play({.script = "at 10 key t\nat 80 move 5 5\n", .classic = true});
    const Played slow = play({.script = "at 10 key t\nat 80 move 5 5\n", .classic = true, .slow = 900});
    CHECK(app::busy_signs_shown() == 0);
    CHECK(slow.turns == 1);
    CHECK((slow.game == quick.game));
    CHECK(play({.script = "at 10 window_click 576 454\nat 10 key t\nat 80 move 5 5\n", .classic = true, .slow = 900})
              .turns == 2);
    CHECK(app::busy_signs_shown() == 0);
}

// The original keeps its pointer in a turn that the player ends (#2477). The Remake shows that nothing can be clicked
// meanwhile (#2506): the clock where the game draws its pointer, else the system's own waiting pointer.
TEST_CASE("a long turn that the player ends has a waiting pointer in the Remake, none in Classic (#2506)",
          "[app][turn][input-script][classic]") {
    const std::string moved = "at 9 move 300 200\nat 10 key t\nat 80 move 5 5\n";
    for (const int columns : {0, 1000}) {
        for (const app::PointerStyle pointer : {app::PointerStyle::original, app::PointerStyle::system}) {
            const bool own = pointer == app::PointerStyle::original;
            INFO("columns " << columns << (own ? ", the game's pointer" : ", the system's pointer"));
            const Played slow = play({.script = moved, .slow = 900, .columns = columns, .pointer = pointer});
            CHECK(slow.turns == 1);
            CHECK(app::busy_signs_shown() == 1);
            CHECK(app::clocks_shown() == (own ? 1 : 0));
            CHECK(app::wait_pointers_shown() == (own ? 0 : 1));
            CHECK(app::wait_pointers_ended() == app::wait_pointers_shown());  // the arrow is back after it
            // A turn that is over at once shows nothing of it. With the sanitizers it can take half a second, too: then
            // it has its sign, and the pointer goes with that.
            CHECK(play({.script = moved, .columns = columns, .pointer = pointer}).turns == 1);
            const std::int64_t signs = app::busy_signs_shown();
            CHECK(app::clocks_shown() == (own ? signs : 0));
            CHECK(app::wait_pointers_shown() == (own ? 0 : signs));
        }
    }
    for (const app::PointerStyle pointer : {app::PointerStyle::original, app::PointerStyle::system}) {
        CHECK(play({.script = moved, .classic = true, .slow = 900, .pointer = pointer}).turns == 1);
        CHECK(app::busy_signs_shown() == 0);
        CHECK(app::clocks_shown() == 0);
        CHECK(app::wait_pointers_shown() == 0);
    }
}

// A set moves its pictures by itself (#2426), so its own waiting picture stands there and not the system's (#2506).
TEST_CASE("a long turn shows the waiting picture of a race's pointers or of the player's own (#2426, #2506)",
          "[app][turn][pointer][input-script]") {
    const std::string moved = "at 9 move 300 200\nat 10 key t\nat 80 move 5 5\n";
    for (const int columns : {0, 1000}) {
        for (const app::PointerStyle pointer :
             {app::PointerStyle::first_race, app::PointerStyle::own_race, app::PointerStyle::own_files}) {
            INFO("columns " << columns << ", pointer " << static_cast<int>(pointer));
            const Played slow = play({.script = moved, .slow = 900, .columns = columns, .pointer = pointer});
            CHECK(slow.turns == 1);
            CHECK(app::busy_signs_shown() == 1);
            CHECK(app::clocks_shown() == 1);
            CHECK(app::clock_picture() == 7);  // the first of the clock: the number of a set's waiting picture, too
            CHECK(app::wait_pointers_shown() == 0);
            const Played quick = play({.script = moved, .columns = columns, .pointer = pointer});
            CHECK(quick.turns == 1);
            CHECK(app::clocks_shown() == app::busy_signs_shown());  // none, or on a slow machine that of its sign
            // Afterwards the usual pointer of the set is back.
            CHECK(slow.later.size() > 1000);
            CHECK((slow.later == quick.later));
        }
    }
}

// "Calm pictures" and "Epilepsy friendly" hold the pointers of the races still, as "Moving pointers" switched off does.
TEST_CASE("the pointers of the races stand still with calm pictures (#2426, #2498)",
          "[app][pointer][access][input-script]") {
    // Four ticks after the press the finger is on its way down.
    const std::string pressed = "at 9 move 300 200\nat 66 click 300 200\nat 80 move 5 5\n";
    const auto picture = [&pressed](const std::string& settings) {
        std::string shown =
            play({.script = pressed, .pointer = app::PointerStyle::first_race, .settings = settings}).later;
        REQUIRE(shown.size() > 1000);
        return shown;
    };
    const std::string off = "pointer_moves = false\n";
    CHECK((picture("") != picture(off)));  // so the picture shows a movement
    for (const std::string calm : {"access_calm = true\n", "access_epilepsy = true\n"}) {
        INFO(calm);
        CHECK((picture(calm) == picture(calm + off)));
    }
}

// The picture itself, not only the session's word: it fails when the clock is missing in the running program.
TEST_CASE("turns that start by themselves have the clock at the game's own pointer, in both modes (#2477)",
          "[app][turn][input-script][classic]") {
    const std::string quiet = "at 9 move 300 200\nat 10 key t\nat 120 move 5 5\n";
    for (const bool classic : {false, true}) {
        for (const int columns : {0, 1000}) {
            if (classic && columns > 0) {
                continue;  // Classic has one size
            }
            INFO((classic ? "Classic" : "Remake") << ", columns " << columns);
            const Played own = play({.script = quiet,
                                     .classic = classic,
                                     .columns = columns,
                                     .pointer = app::PointerStyle::original,
                                     .turn_wait = false});
            CHECK(own.turns > 2);
            CHECK(app::clocks_shown() > 20);  // the note alone stands 20 ticks
        }
    }
    // The system draws the pointer: nothing of it is ours.
    CHECK(play({.script = quiet, .pointer = app::PointerStyle::system, .turn_wait = false}).turns > 2);
    CHECK(app::clocks_shown() == 0);
    // Somebody stops the row: the note's clock goes away with it.
    CHECK(play({.script = "at 9 move 300 200\nat 10 key t\nat 20 key escape\nat 120 move 5 5\n",
                .pointer = app::PointerStyle::original,
                .turn_wait = false})
              .turns == 1);
    CHECK(app::clocks_shown() > 0);
    CHECK(app::clocks_shown() < 15);
}

TEST_CASE("the main loop works out no picture while nobody sees the window, and the turns go on (#1852)",
          "[app][turn][input-script]") {
    CHECK(turns_of("at 2 minimise on\nat 10 key t\nat 40 key t\nat 60 minimise off\nat 80 move 5 5\n", false) == 2);
    // 81 rounds, those of the ticks 2 to 59 without a picture.
    CHECK(app::pictures_worked_out() == 23);
}
