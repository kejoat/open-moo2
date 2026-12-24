// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The configuration file on the disk (#318): its place, the first start, saving, and what wins over it.
#include "openmoo2/app/settings_store.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>

#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Writes and reads a text file; parses a command line.
void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

app::Options parsed(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    const app::ParseResult r = app::parse_options(v);
    REQUIRE(r.error.empty());
    return r.options;
}

}  // namespace

TEST_CASE("configuration store: a missing file gives the defaults without a warning", "[app][config]") {
    const auto dir = test::unique_root("config-missing");
    const app::LoadedConfig l = app::load_config(dir / "none.ini");
    CHECK_FALSE(l.found);
    CHECK(l.warnings.empty());
    CHECK(l.config == PlayerConfig{});
}

TEST_CASE("configuration store: saving creates the folder and reads back", "[app][config]") {
    const auto file = test::unique_root("config-roundtrip") / "deep" / "openmoo2.ini";
    ComfortSettings s;
    s.music_volume = 40;
    s.skip_intro = true;
    s.fade_speed = 200;
    CHECK(app::save_settings(file, s).empty());
    CHECK_FALSE(fs::exists(fs::path(file) += ".tmp"));
    const app::LoadedConfig l = app::load_config(file);
    CHECK(l.found);
    CHECK(l.warnings.empty());
    CHECK(l.config.comfort == s);
}

TEST_CASE("configuration store: saving keeps the player's comments, unknown lines and other sections",
          "[app][config]") {
    const auto file = test::unique_root("config-keep") / "openmoo2.ini";
    write(file, "# my own words\nmode = classic\nmusic_volume = 10\nfuture_key = 5\nlog_detailed = on\n");
    ComfortSettings s = app::load_config(file).config.comfort;
    s.music_volume = 70;
    CHECK(app::save_settings(file, s).empty());
    const std::string text = read(file);
    CHECK(text.starts_with("# my own words\nmode = classic\n"));
    std::size_t at = 0;
    for (const std::string_view line : {"\nmusic_volume = 70\n", "\nfuture_key = 5\n", "\nlog_detailed = on\n"}) {
        INFO(line);
        const std::size_t next = text.find(line, at);  // in the old order, with the missing keys in between
        REQUIRE(next != std::string::npos);
        at = next;
    }
    const PlayerConfig back = app::load_config(file).config;
    CHECK(back.comfort == s);
    CHECK(back.program.mode == GameMode::classic);
    CHECK(back.program.log.detailed);
}

TEST_CASE("configuration store: warnings name the file", "[app][config]") {
    const auto file = test::unique_root("config-warn") / "s.ini";
    write(file, "music_volume = loud\n");
    const app::LoadedConfig l = app::load_config(file);
    REQUIRE(l.warnings.size() == 1);
    CHECK(l.warnings[0].find("s.ini' line 1: music_volume = 'loud'") != std::string::npos);
    CHECK(l.warnings[0].find("0 to 100") != std::string::npos);
}

TEST_CASE("configuration store: the place of the file", "[app][config]") {
    const auto root = test::unique_root("config-place");
    app::ConfigPlaces places{.env_dir = root / "env",
                             .portable = root / "portable",
                             .program_dir = root / "program",
                             .user_dir = root / "user"};
    fs::create_directories(places.program_dir);
    const app::Options plain;
    app::Options named;
    named.settings_file = content::to_utf8(root / "x" / "mine.ini");
    app::Options headless;
    headless.headless = true;

    CHECK(app::locate_config(named, places).file == root / "x" / "mine.ini");
    CHECK(app::locate_config(named, places).older.empty());
    CHECK(app::locate_config(plain, places).file == root / "env" / "openmoo2.ini");
    CHECK(app::locate_config(headless, places).file == root / "env" / "openmoo2.ini");  // told a folder
    places.env_dir.clear();
    CHECK(app::locate_config(plain, places).file == root / "portable" / "openmoo2.ini");
    CHECK(app::locate_config(headless, places).file.empty());
    places.portable.clear();
    const app::ConfigLocation beside = app::locate_config(plain, places);
    CHECK(beside.place == app::ConfigPlace::program);
    CHECK(beside.file == root / "program" / "openmoo2.ini");
    CHECK(beside.keep_dir == root / "user");  // the hall of fame stays where it is
    CHECK(fs::is_empty(places.program_dir));  // the write test left nothing
    CHECK(app::locate_config(headless, places).file.empty());
    app::Options unseen;  // SDL's invisible driver, without --headless (#556)
    unseen.video_driver = "offscreen";
    const app::ConfigLocation nothing = app::locate_config(unseen, places);
    CHECK(nothing.file.empty());
    CHECK(nothing.keep_dir.empty());  // no hall of fame, no window.ini

    // A folder that cannot be written to (here: it does not exist), and a package that keeps nothing beside it.
    for (const fs::path& dir : {root / "no-such-folder", fs::path{}}) {
        places.program_dir = dir;
        const app::ConfigLocation user = app::locate_config(plain, places);
        CHECK(user.place == app::ConfigPlace::user);
        CHECK(user.file == root / "user" / "openmoo2.ini");
    }
    CHECK_FALSE(fs::exists(root / "user"));  // looking writes nothing
}

TEST_CASE("configuration store: the first start takes over an older settings.ini once", "[app][config]") {
    const auto root = test::unique_root("config-older");
    const std::string old = "music_volume = 30\nskip_intro = true\nodd line\n";
    write(root / "user" / "settings.ini", old);
    fs::create_directories(root / "program");
    const app::ConfigLocation at =
        app::locate_config(app::Options{}, {.program_dir = root / "program", .user_dir = root / "user"});

    const app::ConfigCreation first = app::create_config(at);
    CHECK(first.done.size() == 1);
    CHECK(first.problems.size() == 1);  // the odd line
    CHECK(read(root / "user" / "settings.ini") == old);
    CHECK(app::load_config(at.file).config.comfort.music_volume == 30);
    CHECK(app::load_config(at.file).config.comfort.skip_intro);

    // Later changes of the old file mean nothing, and an existing file is never written over.
    write(root / "user" / "settings.ini", "music_volume = 99\n");
    write(at.file, "music_volume = 31\n");
    const app::ConfigCreation second = app::create_config(at);
    CHECK(second.done.empty());
    CHECK(second.problems.empty());
    CHECK(read(at.file) == "music_volume = 31\n");
}

TEST_CASE("configuration store: the first start without an older file writes all defaults", "[app][config]") {
    const auto root = test::unique_root("config-first");
    const app::ConfigLocation at = app::locate_config(app::Options{}, {.user_dir = root / "user"});
    CHECK(app::create_config(at).done.size() == 1);
    CHECK(read(at.file) == format_config({}));
    // No place at all: nothing happens.
    const app::ConfigLocation none = app::locate_config(app::Options{}, {});
    CHECK(none.file.empty());
    CHECK(app::create_config(none).done.empty());
}

TEST_CASE("configuration store: the command line wins over the file", "[app][config]") {
    const ProgramSettings file{.mode = GameMode::classic,
                               .data_dir = "from-file",
                               .window_width = 800,
                               .window_height = 600,
                               .start_as = StartAs::fullscreen,
                               .vsync = false,
                               .pointer = PointerChoice::system};
    app::Options open = parsed({});
    app::apply_program_settings(open, file, false);
    CHECK(open.presentation == app::Presentation::classic);
    CHECK(open.data_dir == "from-file");
    CHECK(open.data_dir_from_config);
    CHECK(open.window_size == render::Size{800, 600});
    CHECK(open.fullscreen);
    CHECK_FALSE(open.vsync);
    CHECK(app::pointer_style(open) == app::PointerStyle::system);

    app::Options given =
        parsed({"--modern", "--data", "mine", "--window", "640x480", "--windowed", "--vsync", "--pointer", "original"});
    app::apply_program_settings(given, file, false);
    CHECK(given.presentation == app::Presentation::modern);
    CHECK(given.data_dir == "mine");
    CHECK_FALSE(given.data_dir_from_config);
    CHECK(given.window_size == render::Size{640, 480});
    CHECK_FALSE(given.fullscreen);
    CHECK(given.vsync);
    CHECK(app::pointer_style(given) == app::PointerStyle::original);

    app::Options env = parsed({});
    app::apply_program_settings(env, file, true);  // OPENMOO2_DATA_DIR
    CHECK(env.data_dir.empty());

    app::Options defaults = parsed({});
    app::apply_program_settings(defaults, {}, false);
    CHECK(defaults.presentation == app::Presentation::modern);
    CHECK(defaults.window_size == render::Size{});
    CHECK(defaults.vsync);
    CHECK_FALSE(defaults.pointer);
}

TEST_CASE("configuration store: a Remake option does not go with a Classic file", "[app][config]") {
    app::Options o = parsed({"--video-letterbox"});
    CHECK(app::option_conflict(o).empty());
    app::apply_program_settings(o, {.mode = GameMode::classic}, false);
    CHECK_FALSE(app::option_conflict(o).empty());
}
