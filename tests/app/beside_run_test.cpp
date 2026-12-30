// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The whole program beside its window (#2408), without a screen: Options::watch_window gets every picture of the
// window, not only those of the game. flash_check.hpp looks at them. Data-gated part: MOO2_LBX_DIR names the data
// folder, OPENMOO2_SPEECH_SAVE a save whose turn stops for a window, OPENMOO2_COUNCIL_SAVE one with a council in its
// next turn.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "../flash_check.hpp"
#include "../made_up_hall.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/picture_windows.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A run in real time with a made-up monitor of 60 pictures a second.
app::Options beside(const fs::path& folder) {
    fs::create_directories(folder / "saves");
    app::Options o;
    o.headless = o.mute = o.skip_intro = o.real_time = true;
    o.refresh = 60;
    o.window_size = {640, 480};
    o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    o.save_dir = content::to_utf8(folder / "saves");
    return o;
}

struct Seen {
    test::FlashCheck check{60};
    int pictures = 0;
    int one_colour = 0;  // light ones without anything on them
    int hall = 0;        // with the wall of test::painted_hall in the corner
    void add(const render::Rgba32Image& shown) {
        ++pictures;
        check.add(shown.bytes.data(), shown.size.w, shown.size.h, 4);
        const auto same = [&](std::size_t at) {
            return std::equal(shown.bytes.begin(), shown.bytes.begin() + 3,
                              shown.bytes.begin() + static_cast<std::ptrdiff_t>(at));
        };
        bool flat = shown.bytes[0] + shown.bytes[1] + shown.bytes[2] > 300;
        for (std::size_t at = 0; flat && at < shown.bytes.size(); at += 4) {
            flat = same(at);
        }
        one_colour += flat ? 1 : 0;
        const int r = shown.bytes[0], g = shown.bytes[1], b = shown.bytes[2];
        hall += r >= 115 && r <= 150 && g >= 85 && g <= 118 && b >= 50 && b <= 70 ? 1 : 0;
    }
};

void script_to(app::Options& o, const fs::path& file, const std::string& text) {
    std::ofstream(file, std::ios::binary) << text;
    o.input_script = content::to_utf8(file);
}

}  // namespace

TEST_CASE("beside run: the program shows its pictures and ends, twice", "[app][beside]") {
    const fs::path root = test::unique_root("openmoo2-beside-run");
    for (int run = 0; run < 2; ++run) {
        Seen seen;
        app::Options o = beside(root / std::to_string(run));
        o.frames = 200;  // ticks: a slow build makes many up at once
        o.watch_window = [&](const render::Rgba32Image& shown) { seen.add(shown); };
        CHECK(app::run(o) == 0);
        CHECK(seen.pictures > 10);
    }
    fs::remove_all(root);
}

TEST_CASE("beside run: the window flashes neither at a turn nor when its size changes (needs MOO2_LBX_DIR)",
          "[app][beside][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    if (data.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
    }
    const fs::path root = test::unique_root("openmoo2-beside-turn");
    // About 480 pictures, also while the turn is worked out. A machine that is full shows fewer in the same time: then
    // again, a few times. Nothing may flash in any try.
    constexpr int kPictures = 400;
    int pictures = 0;
    for (int tries = 0; tries < 5 && pictures <= kPictures; ++tries) {
        // The rules of the save, two other sizes, the turn, which takes long: its sign, then the speech of a leader.
        const fs::path folder = root / std::to_string(tries);
        app::Options o = beside(folder);
        o.data_dir = data;
        o.load = save;
        o.canvas_from_window = true;
        o.test_slow_turn = 1200;
        o.frames = 420;
        script_to(o, folder / "script.txt",
                  "at 25 key enter\nat 60 window 1280 720\nat 90 window 800 600\nat 120 key t\nat 150 key enter\n");
        Seen seen;
        o.watch_window = [&](const render::Rgba32Image& shown) { seen.add(shown); };
        CHECK(app::run(o) == 0);
        std::cout << std::format("beside run: turn: {} pictures, {} new, {:.3f} of a view, blink {:.5f}\n",
                                 seen.pictures, seen.check.moved(), seen.check.worst(), seen.check.blink());
        CHECK(seen.check.moved() > 10);
        CHECK(seen.check.worst() < 0.25);
        CHECK(seen.check.blink() < 0.02);
        pictures = seen.pictures;
    }
    CHECK(pictures > kPictures);
    fs::remove_all(root);
}

TEST_CASE("beside run: after a council in the player's own picture no picture is one light colour (needs MOO2_LBX_DIR)",
          "[app][beside][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_COUNCIL_SAVE");
    if (data.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COUNCIL_SAVE is not set");
    }
    const fs::path root = test::unique_root("openmoo2-beside-council");
    app::Options o = beside(root);
    const fs::path pictures = app::own_pictures_folder(root / "saves", app::OwnPicture::council);
    fs::create_directories(pictures);
    const render::Size size{1280, 960};
    const formats::RgbImage hall = test::painted_hall(size, test::hall_windows(size));
    const auto png = formats::encode_png_rgb(hall.width, hall.height, hall.rgb);
    std::ofstream(pictures / "4x3.png", std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    std::ofstream(pictures / "4x3.txt", std::ios::binary)
        << render::write_hall_places(size, {.windows = test::hall_windows(size)});
    o.data_dir = data;
    o.load = save;
    o.canvas_from_window = true;  // 640x480: the surface keeps its size over the council
    std::string script = "at 25 key enter\nat 60 key t\nat 90 key enter\n";
    for (int tick = 140; tick < 1500; tick += 50) {
        script += std::format("at {} key enter\n", tick);
    }
    o.frames = 1550;
    script_to(o, root / "script.txt", script);
    Seen seen;
    o.watch_window = [&](const render::Rgba32Image& shown) { seen.add(shown); };
    CHECK(app::run(o) == 0);
    std::cout << std::format("beside run: council: {} pictures, {} new, {:.3f} of a view, blink {:.5f}\n",
                             seen.pictures, seen.check.moved(), seen.check.worst(), seen.check.blink());
    CHECK(seen.hall > 30);  // or there was no council
    CHECK(seen.one_colour == 0);
    CHECK(seen.check.moved() > 10);
    CHECK(seen.check.worst() < 0.25);
    CHECK(seen.check.blink() < 0.02);
    fs::remove_all(root);
}
