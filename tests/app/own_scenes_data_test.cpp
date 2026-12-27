// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1021): every way of the program into an audience, the news and the invaders' room shows the scene in the
// player's own picture when there is one, and none of them without. A new way that forgets the pictures would show the
// old room, and no compiler says so. Runs when MOO2_LBX_DIR names the data folder, OPENMOO2_SPEECH_SAVE a save whose
// next turn holds an attack planned in secret and OPENMOO2_HOTSEAT_BATTLE_SAVE a save of two humans. The pictures are
// made up here.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "../made_up_hall.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"
#include "seat_table.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kMessageTo = 0x657;  // in an empire's record: the message it has for each of the others

// A window of 1280x720: the 640x480 picture stands in its middle, 1.5 times as large.
constexpr ui::SceneFrame kWindow{.area = {1280, 720}, .left = 160, .top = 0, .scale = 1.5};

// Whether the scene on top stands in a picture of the player's own.
bool in_own_picture(ui::ScreenStack& stack) {
    return stack.true_scene(kWindow).picture != nullptr;
}

// The folders of the player's pictures beside the saves, each with one picture, or none of them.
void lay_out(const fs::path& save_dir, bool with) {
    fs::create_directories(save_dir);
    const formats::RgbImage picture = test::painted_hall({320, 180}, {});
    const std::vector<std::uint8_t> bytes = formats::encode_png_rgb(picture.width, picture.height, picture.rgb);
    for (const auto what : {app::OwnPicture::audience, app::OwnPicture::news, app::OwnPicture::invaders,
                            app::OwnPicture::invaders_cave}) {
        const fs::path folder = app::own_pictures_folder(save_dir, what);
        fs::remove_all(folder);
        if (!with) {
            continue;
        }
        fs::create_directories(folder);
        // A broken download of the same shape that comes first in the folder: the good picture is shown (#1489).
        std::ofstream cut(folder / "00.png", std::ios::binary);
        cut.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size() / 2));
        REQUIRE(cut);
        std::ofstream out(folder / "16x9.png", std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(out);
    }
}

// Presses a key at the table and lets every fade pass.
void press(seat_test::Table& t, ui::Key key, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    e.character = c;
    t.stack.handle(e);
    for (int n = 0; n < seat_test::kScreenTicks; ++n) {
        t.stack.tick();
    }
}

}  // namespace

TEST_CASE("own scenes: a talk with an empire, its message and its speech before an attack (needs MOO2_LBX_DIR)",
          "[app][own][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    if (data.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
    }
    const fs::path root = test::unique_root("openmoo2-own-scenes");
    auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(read);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*read));
    for (const bool with : {false, true}) {
        CAPTURE(with);
        lay_out(root / "saves", with);
        test::Case turn;
        turn.save = content::from_utf8(save);
        // 1. The speech before the attack, in the turn as the player sees it.
        {
            auto g = test::open(turn.save, data, save::SidecarMode::modern, rules, root / "saves");
            g->until = g->session.save->header.stardate_x10 + 1;
            g->end_turn(turn);
            for (int n = 0; n < 400 && (g->shown() == "turn-battles" || g->shown() == "galaxy-map"); ++n) {
                g->run(1);
            }
            REQUIRE(g->shown() == "audience");
            CHECK(in_own_picture(g->stack) == with);
        }
        // 2. and 3. The talk the player opens, and the message an empire has for him.
        auto g = test::open(turn.save, data, save::SidecarMode::modern, rules, root / "saves");
        int talks = 0;
        int messages = 0;
        for (int empire = 0; empire < g->session.save->player_count; ++empire) {
            if (empire == g->session.viewer) {
                continue;
            }
            CAPTURE(empire);
            if (auto screen = app::open_audience_screen(g->session, static_cast<std::size_t>(empire)); screen) {
                ++talks;
                ui::ScreenStack alone;
                alone.push(std::move(*screen));
                CHECK(in_own_picture(alone) == with);
            }
            auto state = save::to_turn_state(*g->session.save, "own scenes");
            REQUIRE(state);
            state->players.w8(empire, kMessageTo + g->session.viewer, 1);
            state->reports_done = 0;
            sim::update_reports_done(*state);
            save::SaveFile game = *g->session.save;
            REQUIRE_FALSE(save::apply_turn_state(game, *state));
            g->session.save = std::make_shared<const save::SaveFile>(std::move(game));
            if (auto window = app::message_window(g->session); window && window->next) {
                ++messages;
                ui::ScreenStack alone;
                alone.push(std::move(window->next));
                REQUIRE(alone.top()->name() == "audience");
                CHECK(in_own_picture(alone) == with);
            }
        }
        CHECK(talks > 0);
        CHECK(messages > 0);
    }
    fs::remove_all(root);
}

TEST_CASE("own scenes: the answer of a second human, the news and the invaders after a turn (needs MOO2_LBX_DIR)",
          "[app][own][data]") {
    const seat_test::Given given;
    for (const bool with : {false, true}) {
        CAPTURE(with);
        lay_out(given.folder / "saves", with);
        // 4. Human 0 proposes peace to human 1, who answers at the same computer.
        {
            const auto t = given.open(given.made([](save::SaveFile& game) {
                game.players[0].raw[0x627 + 1] = 5;
                game.players[1].raw[0x627 + 0] = 5;
            }));
            t->sit(0);
            for (int n = 0; n < 6 && t->shown() != "galaxy-map"; ++n) {
                press(*t, ui::Key::escape);
            }
            REQUIRE(t->shown() == "galaxy-map");
            t->click({421, 447});  // RACES
            t->click({378, 432});  // AUDIENCE
            t->click({60, 93});    // the first portrait: the other human
            REQUIRE(t->shown() == "audience");
            CHECK(in_own_picture(t->stack) == with);
            for (int n = 0; n < 400; ++n) {  // the entrance and the greeting
                t->stack.tick();
            }
            CHECK(in_own_picture(t->stack) == with);
            t->click({70, 145});  // propose a treaty
            t->click({70, 187});  // peace
            REQUIRE(t->shown() == "human-answer");
            CHECK(in_own_picture(t->stack) == with);
        }
        // The windows after a turn: news and the invaders' room (the message of an empire: the test above).
        const auto t = given.open(given.made([](save::SaveFile& game) {
            seat_test::take_ships(game, 0);
            seat_test::take_ships(game, 1);
        }));
        for (const std::uint16_t human : {std::uint16_t{1}, std::uint16_t{0}}) {
            t->sit(human);
            t->end_turn();
        }
        REQUIRE(t->shown() == "next-player");
        t->session.loaded_windows = {app::WaitingWindows{.empire = 0,
                                                         .invaders = sim::InvaderNotice{.room = true, .line = 0},
                                                         .news = {{.kind = 1, .intro = "a", .text = "b"}}}};
        t->sit(0);
        std::map<std::string, bool> seen;
        std::string windows;
        for (int n = 0; n < 40 && t->shown() != "galaxy-map" && t->shown() != "turn-box"; ++n) {
            const std::string shown = t->shown();
            windows += shown + " ";
            if (shown == "news" || shown == "invader-room") {
                CAPTURE(shown);
                CHECK(in_own_picture(t->stack) == with);
                seen[shown] = true;
            }
            if (shown == "picks-again") {
                t->click({540, 460});  // he takes nothing
                continue;
            }
            if (shown == "leader-offer") {
                press(*t, ui::Key::character, 'r');  // he does not hire him
                press(*t, ui::Key::enter);
                continue;
            }
            press(*t, ui::Key::escape);
            if (t->shown() == shown) {
                t->click({320, 240});
            }
        }
        INFO(windows << "then " << t->shown());
        CHECK(seen["news"]);
        CHECK(seen["invader-room"]);
    }
    fs::remove_all(given.folder);
}
