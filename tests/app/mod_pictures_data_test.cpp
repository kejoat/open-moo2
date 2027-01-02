// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Pictures of mods with the player's own data (#2945, needs MOO2_LBX_DIR): every still picture that is shown can be
// written out and comes back as it was; painted over, the same turns give the same save; the main menu and the map show
// any painting, also on wide windows; and the largest mod there may be. What is painted here is made up, and nothing
// of the data is kept.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../made_up_png.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "largest_game.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/own_names.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/picture_book.hpp"
#include "openmoo2/formats/own_picture.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

namespace {

constexpr render::Point kAcceptOptions{480, 403}, kRacePicture{400, 158}, kBanner{140, 180};

std::string data_dir() {
    return content::environment_variable("MOO2_LBX_DIR");
}

// Every still picture that the program shows, of every archive of the data.
struct Still {
    std::string archive;  // "BUFFER0.LBX"
    std::size_t number;
    std::size_t area = 0;
};
std::vector<Still> stills(content::DataFiles& files) {
    std::vector<Still> out;
    content::PictureBook book(files);
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(files.dir())) {
        const std::string name = content::to_upper_ascii(content::to_utf8(entry.path().filename()));
        if (name.ends_with(".LBX")) {
            names.push_back(name);
        }
    }
    std::ranges::sort(names);
    for (const std::string& name : names) {
        const auto archive = files.archive(name);
        for (std::size_t n = 0; archive && n < (*archive)->count(); ++n) {
            if (const auto slot = book.find(name, n)) {
                out.push_back({name, n, (*slot)->picture.area()});
            } else {
                CHECK_FALSE(slot.error().held);
            }
        }
    }
    return out;
}

// "pictures/buffer0/0.png" with any of the allowed colours at any place; `holes`: some dots are clear.
std::pair<std::string, std::string> noise(content::PictureBook& book, const Still& still, std::mt19937& dice,
                                          bool holes = false) {
    const auto slot = book.find(still.archive, still.number);
    INFO(still.archive << " " << still.number << ": " << (slot ? std::string{} : slot.error().en));
    REQUIRE(slot);
    const auto numbers = formats::free_numbers(**slot);
    REQUIRE_FALSE(numbers.empty());
    test::MadePng png{.width = (*slot)->picture.width, .height = (*slot)->picture.height};
    for (std::size_t i = 0; i < (*slot)->picture.area(); ++i) {
        const formats::Vga6& c = (*slot)->ways.front().at(numbers[dice() % numbers.size()]);
        const std::uint8_t cover = holes && dice() % 3 == 0 ? 0 : 255;
        png.pixels.insert(png.pixels.end(),
                          {formats::expand_6bit(c.r), formats::expand_6bit(c.g), formats::expand_6bit(c.b), cover});
    }
    const auto bytes = test::png_file(png);
    std::string folder = still.archive.substr(0, still.archive.size() - 4);
    std::ranges::transform(folder, folder.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return {"pictures/" + folder + "/" + std::to_string(still.number) + ".png", {bytes.begin(), bytes.end()}};
}

// Writes a mod with these pictures as the only one of the folder and switches it on.
void switch_on(app::Options& options, app::Session& session, const fs::path& mods, const test::ModFiles& pictures) {
    test::ModFiles files = test::mod_files("test.painted", "");
    files.insert(files.end(), pictures.begin(), pictures.end());
    test::write_mod(mods / "painted.ommod", files);
    options.mods_dir = mods.string();
    session.mods.clear();
    for (const app::ModFile& f : app::look_at_mods(options, session).files) {
        INFO((f.read.problems.empty() ? std::string{} : f.read.problems.front().text.en));
        REQUIRE(f.read.mod);
        session.mods.push_back(f.id() + ":" + f.digits());
    }
    CHECK_FALSE(app::use_own_names(options, session));
    CHECK(session.assets->own_pictures().size() == pictures.size());
}

// From the main menu into a new game for one.
void begin(Menu& game) {
    press(game.stack, ui::Key::character, 'n');
    click(game.stack, kAcceptOptions);
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    click(game.stack, kRacePicture);
    press(game.stack, ui::Key::enter);
    click(game.stack, kBanner);
    REQUIRE(game.session.save != nullptr);
}

std::string bytes_of_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::vector<std::uint8_t> dots(ui::ScreenStack& stack) {
    ui::Surface surface;
    stack.draw(surface);
    const auto all = surface.pixels().pixels();
    return {all.begin(), all.end()};
}

std::int64_t milliseconds(const std::function<void()>& work) {
    const auto begin = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
}

}  // namespace

TEST_CASE("mod pictures: every still picture of the data, written out, comes back as it was (needs MOO2_LBX_DIR)",
          "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(data_dir()));
    REQUIRE(files.error().empty());
    const auto all = stills(files);
    WARN(all.size() << " still pictures");
    CHECK(all.size() > 1000);
    content::PictureBook book(files);
    for (const Still& still : all) {
        const auto slot = book.find(still.archive, still.number);
        REQUIRE(slot);
        const auto image = formats::picture_for_author(**slot);
        REQUIRE(image);
        const auto made = formats::own_entry(**slot, *image);
        INFO(still.archive << " " << still.number << ": " << (made ? std::string{} : made.error().en));
        REQUIRE(made);
        const auto picture = formats::parse_picture(*made);
        REQUIRE(picture);
        const auto before = render::make_sprite((*slot)->entry, (*slot)->picture, 0);
        const auto after = render::make_sprite(*made, *picture, 0);
        REQUIRE(before);
        REQUIRE(after);
        const bool same = before->bytes == after->bytes && before->size == after->size &&
                          before->coding == after->coding && before->translucent == after->translucent &&
                          std::ranges::equal(before->runs, after->runs, [](const auto& a, const auto& b) {
                              return a.row == b.row && a.skip_from == b.skip_from && a.column == b.column &&
                                     a.offset == b.offset && a.count == b.count;
                          });
        CHECK(same);
    }
}

TEST_CASE("mod pictures: turns, save and recording are the same with and without them (needs MOO2_LBX_DIR)",
          "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-pictures-save");
    fs::create_directories(root);
    std::vector<std::string> games;
    std::vector<std::vector<std::uint8_t>> maps;
    for (const bool painted : {false, true}) {
        CAPTURE(painted);
        Menu game(data_dir(), save::SidecarMode::modern);
        app::Session& s = game.session;
        s.comforts.replays = true;
        s.comforts.message_log = true;
        if (painted) {  // the whole sky: stars of the background, all nebulae in all sizes, and the frame
            std::mt19937 dice(2945);
            content::PictureBook book(*s.files);
            test::ModFiles pictures{noise(book, {"BUFFER0.LBX", 0}, dice)};
            for (std::size_t n = 0; n < 54; ++n) {
                if (book.find("STARBG.LBX", n)) {
                    pictures.push_back(noise(book, {"STARBG.LBX", n}, dice, true));
                }
            }
            CHECK(pictures.size() > 40);
            switch_on(game.options, s, root / "mods", pictures);
        }
        begin(game);
        maps.push_back(dots(game.stack));
        for (int n = 0; n < 16; ++n) {
            const std::string error = app::end_turn(s);
            INFO(error);
            REQUIRE(error.empty());
        }
        REQUIRE(app::write_game_save(s, *s.save, root / "SAVE1.omsave").empty());
        games.push_back(bytes_of_file(root / "SAVE1.omsave"));
        const auto watched = app::ReplayPlayer::open(s);
        INFO((watched ? std::string{} : watched.error()));
        REQUIRE(watched.has_value());
        CHECK((*watched)->session().assets->own_pictures() == s.assets->own_pictures());
        CHECK((*watched)->go_to((*watched)->turns() - 1));
        CHECK((*watched)->problem().empty());
    }
    CHECK_FALSE(games[0].empty());
    CHECK((games[1] == games[0]));
    CHECK((maps[1] != maps[0]));
    fs::remove_all(root);
}

// Any painting in place of the main menu's and of the map's with its buttons: nothing is asked of its content.
TEST_CASE("mod pictures: the main menu and the map show any painting, open ones at once (needs MOO2_LBX_DIR)",
          "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-pictures-wide");
    std::mt19937 dice(174);
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1120, 540}}) {
        INFO("canvas " << canvas.w << "x" << canvas.h);
        Menu game(data_dir(), save::SidecarMode::modern);
        app::Session& s = game.session;
        test::ModFiles pictures;
        {
            content::PictureBook book(*s.files);
            for (const char* name : {"MAINMENU.LBX", "BUFFER0.LBX"}) {
                for (std::size_t n = 0; n < 30; ++n) {
                    if (book.find(name, n)) {
                        pictures.push_back(noise(book, {name, n}, dice));
                    }
                }
            }
        }
        // The menu's own animation lies over its still painting (#2958), so only that it is drawn is asked here.
        switch_on(game.options, s, root / "mods", pictures);
        for (const render::Size size : {canvas, render::Size{640, 480}}) {
            game.stack.set_canvas(size);
            settle(game.stack);
            game.stack.pictures_changed();
            CHECK_FALSE(dots(game.stack).empty());
        }
        begin(game);
        game.stack.set_canvas(canvas);
        settle(game.stack);
        const auto painted = dots(game.stack);
        s.mods.clear();
        CHECK_FALSE(app::use_own_names(game.options, s));
        game.stack.pictures_changed();
        const auto plain = dots(game.stack);
        CHECK((plain != painted));
        switch_on(game.options, s, root / "mods", pictures);
        game.stack.pictures_changed();
        CHECK((dots(game.stack) == painted));
    }
    fs::remove_all(root);
}

// A bar in another colour than the grey metal is shown as painted, at every width, and not computed anew (#3029).
TEST_CASE("mod pictures: a coloured bar of the map stays coloured (needs MOO2_LBX_DIR)",
          "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-pictures-bar");
    Menu game(data_dir(), save::SidecarMode::modern);
    app::Session& s = game.session;
    begin(game);
    constexpr std::uint8_t kColour = 100;
    test::ModFiles pictures;
    {
        content::PictureBook book(*s.files);
        const auto slot = book.find("BUFFER0.LBX", 0);
        REQUIRE(slot);
        const auto image = formats::picture_for_author(**slot);
        REQUIRE(image);
        test::MadePng png{.width = image->width, .height = image->height, .pixels = image->rgba};
        const formats::Vga6 c = (*slot)->ways.front()[kColour];
        for (std::size_t y = 425; y < 478; ++y) {
            for (std::size_t x = 10; x < 535; ++x) {
                const std::array<std::uint8_t, 4> dot{formats::expand_6bit(c.r), formats::expand_6bit(c.g),
                                                      formats::expand_6bit(c.b), 255};
                std::ranges::copy(dot, png.pixels.begin() + static_cast<std::ptrdiff_t>(4 * (y * 640 + x)));
            }
        }
        const auto bytes = test::png_file(png);
        pictures.emplace_back("pictures/buffer0/0.png", std::string{bytes.begin(), bytes.end()});
    }
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1120, 540}}) {
        CAPTURE(canvas.w, canvas.h);
        game.stack.set_canvas(canvas);
        settle(game.stack);
        s.mods.clear();
        CHECK_FALSE(app::use_own_names(game.options, s));
        game.stack.pictures_changed();
        const auto plain = dots(game.stack);
        switch_on(game.options, s, root / "mods", pictures);
        game.stack.pictures_changed();
        const auto painted = dots(game.stack);
        const std::size_t row = static_cast<std::size_t>(canvas.h - 480 + 446) * static_cast<std::size_t>(canvas.w);
        for (std::size_t x = 20; x < static_cast<std::size_t>(canvas.w - 640 + 520); ++x) {
            if (painted[row + x] != kColour) {
                FAIL_CHECK("column " << x << " has number " << int{painted[row + x]});
                break;
            }
        }
        CHECK((painted != plain));
        s.mods.clear();
        CHECK_FALSE(app::use_own_names(game.options, s));
        game.stack.pictures_changed();
        CHECK((dots(game.stack) == plain));
    }
    fs::remove_all(root);
}

// The window below the window Mods: its frame, too, is another one at once, and the old one again without the mod.
TEST_CASE("mod pictures: the open window Options changes whole (needs MOO2_LBX_DIR)", "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-pictures-options");
    Menu game(data_dir(), save::SidecarMode::modern);
    app::Session& s = game.session;
    auto options = app::open_options_screen(s);
    REQUIRE(options);
    game.stack.push(std::move(*options));
    settle(game.stack);
    // The corners belong to the frame alone.
    const auto corners = [&] {
        const auto all = dots(game.stack);
        return std::vector<std::uint8_t>{all.begin(), all.begin() + 640 * 20};
    };
    const auto before = corners();
    std::mt19937 dice(260);
    test::ModFiles pictures;
    {
        content::PictureBook book(*s.files);
        pictures.push_back(noise(book, {"MULTIGM.LBX", 0}, dice));
    }
    switch_on(game.options, s, root / "mods", pictures);
    game.stack.pictures_changed();
    const auto painted = corners();
    CHECK((painted != before));
    s.mods.clear();
    CHECK_FALSE(app::use_own_names(game.options, s));
    game.stack.pictures_changed();
    CHECK((corners() == before));
    fs::remove_all(root);
}

TEST_CASE("mod pictures: Classic shows its own pictures whatever is switched on (needs MOO2_LBX_DIR)",
          "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-pictures-classic");
    std::vector<std::vector<std::uint8_t>> maps;
    for (const bool on : {false, true}) {
        Menu game(data_dir(), save::SidecarMode::classic);
        if (on) {
            std::mt19937 dice(1);
            content::PictureBook book(*game.session.files);
            test::ModFiles files = test::mod_files("test.painted", "");
            files.push_back(noise(book, {"BUFFER0.LBX", 0}, dice));
            test::write_mod(root / "mods" / "painted.ommod", files);
            game.options.mods_dir = (root / "mods").string();
            game.session.mods = {"test.painted:00000000"};
            const int looks = app::mod_folder_looks();
            CHECK_FALSE(app::use_own_names(game.options, game.session));
            CHECK(app::mod_folder_looks() == looks);
        }
        begin(game);
        maps.push_back(dots(game.stack));
    }
    CHECK((maps[0] == maps[1]));
    fs::remove_all(root);
}

// As many pictures as one mod may have, on the map of the largest game.
TEST_CASE("mod pictures: the largest mod and the largest game (needs MOO2_LBX_DIR)", "[app][mods][pictures][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-pictures-many");
    Menu game(data_dir(), save::SidecarMode::modern);
    app::Session& s = game.session;
    test::ModFiles pictures;
    {
        std::mt19937 dice(3);
        content::PictureBook book(*s.files);
        auto all = stills(*s.files);
        // The map's own first, then the largest ones.
        std::ranges::stable_sort(all, std::ranges::greater{}, [](const Still& x) {
            return x.archive == "BUFFER0.LBX" || x.archive == "STARBG.LBX" ? x.area + formats::kMaxPictureArea : x.area;
        });
        constexpr std::uint64_t kNames = std::uint64_t{1} << 20;  // what the archive needs beside its pictures
        std::uint64_t sum = 0, bytes = 0;
        for (const Still& still : all) {
            const std::uint64_t area = still.area;
            if (pictures.size() + 4 == package::kMostEntries) {
                break;
            }
            if (sum + area > mods::kMostPictureDots || bytes + 5 * area > package::kMostPackageBytes - kNames) {
                continue;
            }
            pictures.push_back(noise(book, still, dice));
            sum += area;
            bytes += pictures.back().second.size();
        }
    }
    const auto first = milliseconds([&] { switch_on(game.options, s, root / "mods", pictures); });
    const auto again = milliseconds([&] { CHECK_FALSE(app::use_own_names(game.options, s)); });
    const save::SaveFile large = largest_game::made();
    const auto state = save::to_game_state(large, "large");
    REQUIRE(state);
    const sim::GalaxyView view = sim::galaxy_view(*state, 0, {});
    const auto map = milliseconds([&] {
        const auto art = ui::load_galaxy_map_art(*s.assets, view);
        INFO((art ? std::string{} : art.error()));
        REQUIRE(art);
        ui::Surface surface;
        ui::draw_galaxy_map(surface, **art, view, ui::MapViewport::whole_galaxy(30, 30));
    });
    WARN(pictures.size() << " pictures: read in " << first << " ms (writing the mod included), looked at again in "
                         << again << " ms, map of the largest game in " << map << " ms");
    CHECK(again < 2000);
    fs::remove_all(root);
}
