// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window "Own files" (#2979, #2980) as a player meets it: opened from the settings pages with the keyboard, in both
// languages on 640x480, 960x720 and 1280x540, which is a screen of 21:9 with pixels of 4x4, also with larger letters.
// Every text finds its room and nothing reaches the edge. The files are made up here. Needs MOO2_LBX_DIR.
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../formats/wav_builder.hpp"
#include "../made_up_hall.hpp"
#include "../made_up_png.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "mod_window_walk.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/own_files_list.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/settings_screen.hpp"

using namespace openmoo2;
using namespace mod_window_walk;
using Bytes = std::vector<std::uint8_t>;
using RowKind = ui::OwnFileRow::Kind;

namespace {

void write(const fs::path& path, const Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::hours{1});  // nobody writes it now
}
Bytes painting(render::Size size) {
    const formats::RgbImage picture = test::painted_hall(size, {});
    return formats::encode_png_rgb(picture.width, picture.height, picture.rgb);
}

// A mod with two sounds, one of which the player has a file of his own for.
test::ModFiles sound_mod() {
    test::ModFiles content = test::mod_files("test.sounds", "");
    for (const char* name : {"sounds/new-turn.wav", "sounds/click.wav"}) {
        const Bytes tone = test::wav({});
        content.emplace_back(name, std::string(tone.begin(), tone.end()));
    }
    return content;
}

// A player on the map with files of his own, good and bad ones, and that mod.
struct Player {
    fs::path root = test::unique_root("openmoo2-own-files");
    OnMap map;
    Menu& game = map.game;
    app::SettingsHost host;
    app::GameMenuHost menu;
    int sound_looks = 0;

    explicit Player(const std::string& dir) : map(dir, {sound_mod()}, 5) {
        app::Session& s = game.session;
        s.save_dir = root / "saves";
        s.comforts = ComfortFeatures{};
        const fs::path sounds = root / "own-sounds" / "sounds", music = root / "own-sounds" / "music";
        write(sounds / "click.wav", test::wav({}));
        write(sounds / "button.wav", test::wav({}));
        write(sounds / "klick.wav", test::wav({}));
        write(sounds / "beam-1.wav", test::wav({.seconds = 20.0}));
        write(sounds / "missile.mp3", {1, 2, 3});
        write(music / "map-1.wav", test::wav({.seconds = 2.0}));
        write(music / "a rather long name of a piece that somebody has written there.wav", test::wav({.seconds = 2.0}));
        const fs::path pictures = root / "pictures";
        write(pictures / "news" / "16x9.png", painting({160, 90}));
        write(pictures / "news" / "21x9.png", painting({215, 90}));
        write(pictures / "audience" / "21x9.png", painting({215, 90}));
        write(pictures / "council" / "hall.png", painting({160, 90}));
        write(pictures / "invaders" / "scan.tif", {1, 2, 3});
        write(pictures / "pointers" / "normal.png", test::square_png(32, {255, 0, 0, 255}));
        write(pictures / "pointers" / "mouse.png", test::square_png(32, {255, 0, 0, 255}));
        host.values = [] { return ComfortSettings{}; };
        host.look_at_sounds = [this] {
            ++sound_looks;
            return app::find_own_sounds(game.options, game.session);
        };
        host.scene_window = [] { return render::Size{5120, 2160}; };
        host.pointer.get = [] { return static_cast<int>(app::PointerStyle::own_files); };
        app::install_settings_pages(s, host, menu, false);
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    ~Player() {
        ui::set_access_look({}, Language::english);
        std::error_code gone;
        fs::remove_all(root, gone);
    }

    // Opens a page of the settings and walks with the arrows to the row that leads to the list.
    const ui::OwnFilesScreen& open(ui::SettingsPage page, std::string_view row) {
        ui::Transition next = game.session.settings_page(page);
        REQUIRE(next.kind == ui::Transition::Kind::push);
        const auto* settings = dynamic_cast<const ui::SettingsScreen*>(next.next.get());
        REQUIRE(settings != nullptr);
        game.stack.push(std::move(next.next));
        settle(game.stack);
        for (int n = 0; n < 200 && game.stack.top()->name() != "own-files"; ++n) {
            press(game.stack, ui::Key::down);
            if (const auto at = settings->stepped_line(); at && settings->rows()[*at].key == row) {
                press(game.stack, ui::Key::space);
            }
        }
        const auto* list = dynamic_cast<const ui::OwnFilesScreen*>(game.stack.top());
        REQUIRE(list != nullptr);
        return *list;
    }
};

// Nothing of the window reaches the edge of the canvas: there both pictures are the same.
bool inside(const ui::Surface& with, const ui::Surface& without) {
    const auto a = with.pixels().pixels(), b = without.pixels().pixels();
    const auto w = static_cast<std::size_t>(with.width()), h = static_cast<std::size_t>(with.height());
    bool same = true;
    for (std::size_t x = 0; x < w; ++x) {
        same = same && a[x] == b[x] && a[(h - 1) * w + x] == b[(h - 1) * w + x];
    }
    for (std::size_t y = 0; y < h; ++y) {
        same = same && a[y * w] == b[y * w] && a[y * w + w - 1] == b[y * w + w - 1];
    }
    return same;
}

}  // namespace

TEST_CASE("own files: both pages from the settings, in both languages, at every size (needs MOO2_LBX_DIR)",
          "[app][own][ownlist][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Player p(dir);
    ui::ScreenStack& stack = p.game.stack;
    for (const Language language : {Language::english, Language::german}) {
        p.game.session.language = language;
        const std::string_view code = language == Language::german ? "de" : "en";
        for (const bool large : {false, true}) {
            ui::set_access_look({.large_boxes = large}, language);
            for (const render::Size canvas : kCanvases) {
                for (const bool pictures : {false, true}) {
                    CAPTURE(canvas.w, canvas.h, code, large, pictures);
                    stack.set_canvas(canvas);
                    settle(stack);
                    const ui::OwnFilesScreen& list = pictures
                                                         ? p.open(ui::SettingsPage::graphics, "open:own_pictures_list")
                                                         : p.open(ui::SettingsPage::sound, "open:own_sounds_list");
                    CHECK(list.page() == (pictures ? ui::OwnFilesPage::pictures : ui::OwnFilesPage::sounds));
                    picture(stack, canvas,
                            std::format("own-{}-{}x{}-{}{}", pictures ? "pictures" : "sounds", canvas.w, canvas.h, code,
                                        large ? "-large" : ""));
                    // Every line can be walked to, and what it says has room: cut texts can be read in a box.
                    const std::size_t lines = list.list().rows.size();
                    std::size_t cut = 0, walked = 0;
                    for (std::size_t n = 0; n < lines; ++n) {
                        const auto before = list.chosen();
                        static_cast<void>(shown(stack, canvas));
                        cut += list.cut() ? 1U : 0U;
                        ++walked;
                        press(stack, ui::Key::down);
                        if (list.chosen() == before) {
                            break;
                        }
                    }
                    const auto headings = static_cast<std::size_t>(
                        std::ranges::count(list.list().rows, RowKind::heading, &ui::OwnFileRow::kind));
                    CHECK(walked == lines - headings);
                    CHECK(cut == 0);
                    // The made-up files are really among the lines, used and refused ones.
                    const auto count = [&list](RowKind kind) {
                        return std::ranges::count(list.list().rows, kind, &ui::OwnFileRow::kind);
                    };
                    CHECK(count(RowKind::used) == (pictures ? 3 : 4));
                    CHECK(count(RowKind::unused) == (pictures ? 4 : 5));
                    const ui::Surface window = shown(stack, canvas);
                    REQUIRE(window.width() == canvas.w);
                    REQUIRE(window.height() == canvas.h);
                    press(stack, ui::Key::escape);
                    REQUIRE(stack.top()->name() != "own-files");
                    CHECK(inside(window, shown(stack, canvas)));
                    press(stack, ui::Key::escape);
                    REQUIRE(stack.top()->name() == "galaxy-map");
                }
            }
        }
    }
    CHECK(p.sound_looks == 12);  // once for each opening
    // Classic: the pictures are there and the files, too, and still no window opens and nobody looks.
    REQUIRE(app::open_own_files(p.game.session, p.host, ui::OwnFilesPage::sounds));
    const int looks = p.sound_looks;
    p.game.session.program_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::open_own_files(p.game.session, p.host, ui::OwnFilesPage::sounds));
    CHECK_FALSE(app::open_own_files(p.game.session, p.host, ui::OwnFilesPage::pictures));
    CHECK(p.sound_looks == looks);
}
