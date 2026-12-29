// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The configuration file on the disk (#318): its place, the first start, saving, and what wins over it.
#include "openmoo2/app/settings_store.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <thread>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "../variable.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/key_bindings.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/settings_screen.hpp"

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

// One run of the program: it reads the file and saves these settings.
std::string save_settings(const fs::path& file, const ComfortSettings& settings) {
    app::SettingsFile run(file);
    (void)run.load();
    return run.save(settings);
}

app::Options parsed(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    const app::ParseResult r = app::parse_options(v);
    REQUIRE(r.error.empty());
    return r.options;
}

}  // namespace

TEST_CASE("configuration store: programs that write in the same moment take nothing from each other (#1060)",
          "[app][config]") {
    const auto root = test::unique_root("config-together");
    const std::string older =
        "[sound]\n# Music.\n# Values: a whole number 0 to 100. Default: 100. Example: music_volume = 40\n# mine\n"
        "music_volume = 7\n";
    constexpr int kRounds = 20;
    for (int round = 0; round < kRounds; ++round) {
        INFO("round " << round);
        const fs::path file = root / std::format("{}", round) / "openmoo2.ini";
        write(file, older);
        // Each brings the file of an older version up to date, reads it and changes a setting of its own.
        const auto start = [&file](int ComfortSettings::* setting) {
            static_cast<void>(app::refresh_file(file));
            app::SettingsFile mine(file);
            ComfortSettings values = mine.load().config.comfort;
            values.*setting = 33;
            return mine.save(values, std::chrono::milliseconds{1000});
        };
        std::array<std::string, 3> said{};
        std::thread one([&] { said[0] = start(&ComfortSettings::effects_volume); });
        std::thread two([&] { said[1] = start(&ComfortSettings::voice_volume); });
        said[2] = start(&ComfortSettings::animation_speed);
        one.join();
        two.join();
        CHECK(said == std::array<std::string, 3>{});
        const ComfortSettings now = app::load_config(file).config.comfort;
        CHECK(now.music_volume == 7);
        CHECK(now.effects_volume == 33);
        CHECK(now.voice_volume == 33);
        CHECK(now.animation_speed == 33);
        CHECK(read(file).find("\n# mine\nmusic_volume = 7\n") != std::string::npos);
        CHECK(read(file.parent_path() / "openmoo2-old.ini") == older);
    }
}

// The player keeps the file in a synchronised folder.
TEST_CASE("configuration store: a file that is a link stays one, and its target gets the settings (#1582)",
          "[app][config]") {
    const fs::path root = test::unique_root("config-link");
    const fs::path file = root / "config" / "openmoo2.ini";
    const fs::path target = root / "synced" / "openmoo2.ini";
    fs::create_directories(file.parent_path());
    write(target, "[sound]\nmusic_volume = 7\n");
    std::error_code ec;
    fs::create_symlink(fs::path("..") / "synced" / "openmoo2.ini", file, ec);  // relative to the link's folder
    if (ec) {
        SKIP("this system lets the test make no link: " << ec.message());
    }
    ComfortSettings now = app::load_config(file).config.comfort;
    CHECK(now.music_volume == 7);
    now.music_volume = 33;
    CHECK(save_settings(file, now).empty());
    CHECK(fs::is_symlink(file));
    CHECK_FALSE(fs::is_symlink(target));
    CHECK(app::load_config(target).config.comfort.music_volume == 33);
#if !defined(_WIN32)
    // Its rights stay, too: it may be private.
    fs::permissions(target, fs::perms::owner_read | fs::perms::owner_write);
    now.music_volume = 34;
    CHECK(save_settings(file, now).empty());
    CHECK(fs::status(target).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
    now.music_volume = 33;
#endif
    // The target is gone: it is written again. Its folder is gone, too: an ordinary file.
    fs::remove(target);
    CHECK(save_settings(file, now).empty());
    CHECK(fs::is_symlink(file));
    CHECK(app::load_config(target).config.comfort.music_volume == 33);
    fs::remove_all(target.parent_path());
    CHECK(save_settings(file, now).empty());
    CHECK_FALSE(fs::is_symlink(file));
    CHECK(app::load_config(file).config.comfort.music_volume == 33);
}

// #2223: the same file under two names, and a writer that stays longer than the others wait.
TEST_CASE("configuration store: nothing is written while another has the folder of the written file (#2223)",
          "[app][config]") {
    const fs::path root = test::unique_root("config-busy");
    const fs::path target = root / "synced" / "openmoo2.ini";
    const fs::path link = root / "config" / "openmoo2.ini";
    fs::create_directories(link.parent_path());
    const std::string before = "[sound]\n# mine\nmusic_volume = 7\n";
    write(target, before);
    std::error_code ec;
    fs::create_symlink(fs::path("..") / "synced" / "openmoo2.ini", link, ec);
    const bool linked = !ec;
    std::vector<fs::path> names{target};
    if (linked) {
        names.push_back(link);
    }
    std::vector<app::SettingsFile> runs;
    std::vector<ComfortSettings> chosen;
    for (const fs::path& name : names) {
        runs.emplace_back(name);
        chosen.push_back(runs.back().load().config.comfort);
        chosen.back().effects_volume = 33;
    }

    std::atomic<bool> tried{false};
    std::atomic<bool> held{false};
    std::atomic<bool> done{false};
    std::thread other([&] {  // the other copy of the program, in the middle of its own writing
        const FolderLock lock(target.parent_path());
        held = lock.held();
        tried = true;
        while (!done) {
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
        }
    });
    while (!tried) {  // the lock gives up after its own patience, so this ends
        std::this_thread::yield();
    }
    if (!held) {
        done = true;
        other.join();
        FAIL("the folder could not be locked");
    }
    // A start of the program meanwhile: it brings no file up to date and makes none; the older one counts for it.
    CHECK_FALSE(app::refresh_file(target).problems.empty());
    CHECK(read(target) == before);
    const fs::path fresh = target.parent_path() / "new.ini";
    const app::ConfigCreation creation = app::create_config({.file = fresh, .older = {target}});
    CHECK(creation.waiting == target);
    CHECK_FALSE(creation.problems.empty());
    CHECK_FALSE(fs::exists(fresh));
    CHECK(app::load_config_in_use({.file = fresh, .older = {target}}, creation).config.comfort.music_volume == 7);
    for (std::size_t i = 0; i < runs.size(); ++i) {
        INFO(names[i]);
        CHECK_FALSE(runs[i].save(chosen[i]).empty());
        CHECK(runs[i].misses(chosen[i]));
        CHECK_FALSE(app::change_program_settings(names[i], [](ProgramSettings& p) { p.vsync = false; }).empty());
        CHECK(read(target) == before);
    }
    done = true;
    other.join();
    // The next try writes it.
    for (std::size_t i = 0; i < runs.size(); ++i) {
        CHECK(runs[i].save(chosen[i]).empty());
    }
    const ComfortSettings now = app::load_config(target).config.comfort;
    CHECK(now.music_volume == 7);
    CHECK(now.effects_volume == 33);
    CHECK(read(target).find("# mine\n") != std::string::npos);
    if (linked) {
        CHECK(fs::is_symlink(link));
    } else {
        WARN("no link could be made here: only the file's own name was tried");
    }
}

TEST_CASE("configuration store: variables of another AppImage and a relative XDG folder change no place (#1580, #1583)",
          "[app][config]") {
    const test::Variable package("APPIMAGE", "/opt/Editor.AppImage");
    const test::Variable mount("APPDIR", "/tmp/.mount_Editor");
    CHECK(app::config_places().program_dir == content::executable_dir());
#if !defined(_WIN32)
    const test::Variable relative("XDG_CONFIG_HOME", "config/of/mine");
    CHECK(app::config_places().user_dir.is_absolute());
#endif
}

TEST_CASE("configuration store: a line deleted while the program runs stays deleted (#1060)", "[app][config]") {
    const fs::path file = test::unique_root("config-deleted") / "openmoo2.ini";
    PlayerConfig start;
    start.comfort.music_volume = 40;
    write(file, update_config(format_config({}, app::rule_names()), {}, start, app::rule_names()));
    app::SettingsFile run(file);
    ComfortSettings now = run.load().config.comfort;
    now.build_lists = {{.name = "One", .items = {1, 2}}, {.name = "Two", .items = {3}}};
    CHECK(run.save(now).empty());
    std::string text = read(file);
    for (const std::string_view line :
         {"music_volume = 40\n", "build_list = none | 1 2 | One\n", "build_list = none | 3 | Two\n"}) {
        const std::size_t at = text.find("\n" + std::string{line});
        REQUIRE(at != std::string::npos);
        text.erase(at + 1, line.size());
    }
    write(file, text);
    now.game.last_slot = 4;  // the program goes on and saves something else, twice
    CHECK(run.save(now).empty());
    now.skip_intro = true;
    CHECK(run.save(now).empty());
    PlayerConfig wanted;
    wanted.comfort.game.last_slot = 4;
    wanted.comfort.skip_intro = true;
    CHECK(read(file) == format_config(wanted, app::rule_names()));
    // What is changed in the game after that counts again.
    now.music_volume = 50;
    CHECK(run.save(now).empty());
    CHECK(app::load_config(file).config.comfort.music_volume == 50);
}

TEST_CASE("configuration store: the start says which line of an older program is taken out (#1060)", "[app][config]") {
    const fs::path file = test::unique_root("config-taken-out") / "openmoo2.ini";
    std::string text = format_config({}, app::rule_names());
    const std::size_t at = text.find("\n## The monitor that shows");
    REQUIRE(at != std::string::npos);
    write(file, text.insert(at,
                            "\n# Values: off, crisp or fill. Default: fill. Example: widescreen = crisp\n"
                            "widescreen = crisp\n\n# Values: true or false. Default: true. Example: vsync = "
                            "false\nvsync = true\n"));
    const app::ConfigCreation done = app::refresh_file(file);
    CHECK(done.problems.empty());
    REQUIRE(done.done.size() == 2);  // the default of today needs no words
    CHECK(done.done.front().find("'widescreen' is taken out") != std::string::npos);
    CHECK(read(file) == format_config({}, app::rule_names()));
}

TEST_CASE("configuration store: a missing file gives the defaults without a warning", "[app][config]") {
    const auto dir = test::unique_root("config-missing");
    const app::LoadedConfig l = app::load_config(dir / "none.ini");
    CHECK_FALSE(l.found);
    CHECK(l.warnings.empty());
    CHECK(l.config == PlayerConfig{});
    CHECK(l.config.comfort.widescreen == Widescreen::fill);  // a new player (#1055)
}

TEST_CASE("configuration store: only a new player gets the new preset of widescreen (#1055)", "[app][config]") {
    const auto dir = test::unique_root("config-widescreen");
    // The first start writes the file with it.
    const app::ConfigLocation fresh{.file = dir / "new" / "openmoo2.ini"};
    CHECK(app::create_config(fresh).problems.empty());
    CHECK(read(fresh.file).find("\n#widescreen = fill\n") != std::string::npos);
    CHECK(app::load_config(fresh.file).config.comfort.widescreen == Widescreen::fill);
    // A file with the line, without it, empty, and one that is no text.
    const auto file = dir / "openmoo2.ini";
    const std::string no_text("\x01\x00\x02\x00", 4);
    for (const std::string& text :
         {std::string{"widescreen = crisp\n"}, std::string{"music_volume = 30\n"}, std::string{}, no_text}) {
        write(file, text);
        CHECK(app::load_config(file).config.comfort.widescreen == Widescreen::crisp);
    }
    // Saving another setting writes the line with what counted.
    write(file, "music_volume = 30\n");
    ComfortSettings s = app::load_config(file).config.comfort;
    s.music_volume = 70;
    CHECK(save_settings(file, s).empty());
    CHECK(read(file).find("\nwidescreen = crisp\n") != std::string::npos);
    // The settings of an older place come along.
    const app::ConfigLocation moved{.file = dir / "moved" / "openmoo2.ini", .older = {dir / "older.ini"}};
    write(dir / "older.ini", "music_volume = 30\n");
    CHECK(app::create_config(moved).problems.empty());
    CHECK(app::load_config(moved.file).config.comfort.widescreen == Widescreen::crisp);
}

TEST_CASE("configuration store: saving creates the folder and reads back", "[app][config]") {
    const auto file = test::unique_root("config-roundtrip") / "deep" / "openmoo2.ini";
    ComfortSettings s;
    s.music_volume = 40;
    s.skip_intro = true;
    s.fade_speed = 200;
    CHECK(save_settings(file, s).empty());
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
    CHECK(save_settings(file, s).empty());
    const std::string text = read(file);
    CHECK(text.find("\n# my own words\nmode = classic\n") != std::string::npos);
    std::size_t at = 0;
    // In the order of the sections.
    for (const std::string_view line : {"\nmusic_volume = 70\n", "\nfuture_key = 5\n", "\nlog_detailed = on\n"}) {
        INFO(line);
        const std::size_t next = text.find(line, at);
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
        CHECK(user.beside == (dir.empty() ? fs::path{} : dir / "openmoo2.ini"));
    }
    CHECK_FALSE(fs::exists(root / "user"));  // looking writes nothing
}

#if defined(__linux__)
// /dev/full can be opened and refuses every byte, as a full disk does (only there a test can have one).
TEST_CASE("configuration store: a full disk does not hide the settings beside the program (#1528)", "[app][config]") {
    const auto root = test::unique_root("config-full");
    write(root / "program" / "openmoo2.ini", "mode = classic\nmusic_volume = 12\n");
    fs::create_symlink("/dev/full", root / "program" / "openmoo2-write-test.tmp");
    const app::ConfigLocation at =
        app::locate_config(app::Options{}, {.program_dir = root / "program", .user_dir = root / "user"});
    CHECK(at.place == app::ConfigPlace::program);
    CHECK(app::load_config(at.file).config.comfort.music_volume == 12);
    CHECK(app::create_config(at).done.empty());
    CHECK_FALSE(fs::exists(root / "user"));
}
#endif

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

TEST_CASE("configuration store: a new player does not begin with an administrator's settings (S149, #1345)",
          "[app][config]") {
    const auto root = test::unique_root("config-administrator");
    // As locate_config names them where the program's folder cannot be written to.
    const app::ConfigLocation at =
        app::locate_config(app::Options{}, {.program_dir = root / "program", .user_dir = root / "user"});
    REQUIRE(at.place == app::ConfigPlace::user);
    CHECK(app::file_beside(at).empty());  // nothing there
    PlayerConfig classic;
    classic.program.mode = GameMode::classic;
    classic.comfort.music_volume = 20;
    const std::string theirs = format_config(classic, app::rule_names());
    write(at.beside, theirs);

    CHECK(app::create_config(at).done.size() == 1);
    CHECK(read(at.file) == format_config({}, app::rule_names()));
    CHECK(read(at.beside) == theirs);
    const std::string said = app::file_beside(at);
    CHECK(said.find(content::to_utf8(at.beside)) != std::string::npos);
    CHECK(said.find("2 of its settings") != std::string::npos);

    // The player's own file of before still comes along.
    fs::remove(at.file);
    write(root / "user" / "settings.ini", "music_volume = 30\n");
    CHECK(app::create_config(at).done.size() == 1);
    const PlayerConfig own = app::load_config(at.file).config;
    CHECK(own.comfort.music_volume == 30);
    CHECK(own.program.mode == GameMode::remake);
}

TEST_CASE("configuration store: the first start without an older file writes all defaults", "[app][config]") {
    const auto root = test::unique_root("config-first");
    const app::ConfigLocation at = app::locate_config(app::Options{}, {.user_dir = root / "user"});
    CHECK(app::create_config(at).done.size() == 1);
    CHECK(read(at.file) == format_config({}, app::rule_names()));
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

TEST_CASE("configuration store: a file of an older version is put in order once, with a copy beside it",
          "[app][config][older]") {
    const auto root = test::unique_root("config-order");
    const fs::path file = root / "openmoo2.ini";
    const std::string old = "[window]\n# mine\nvsync = false\r\nfuture = 1\n[sound]\nmusic_volume = 5\n";
    write(file, old);
    const app::ConfigCreation first = app::refresh_file(file);
    CHECK(first.problems.empty());
    REQUIRE(first.done.size() == 1);
    CHECK(first.done[0].find("openmoo2-old.ini") != std::string::npos);
    CHECK(read(root / "openmoo2-old.ini") == old);
    const std::string now = read(file);
    CHECK(now.find("# mine\nvsync = false\r\nfuture = 1\n") != std::string::npos);
    CHECK(now.find("fix.ui.panel_place: ") != std::string::npos);  // the list of the rules
    CHECK(app::load_config(file).config == parse_config(old).config);

    // Every later start leaves it alone.
    CHECK(app::refresh_file(file).done.empty());
    CHECK(read(file) == now);
    CHECK_FALSE(fs::exists(root / "openmoo2-old-2.ini"));
    // Another old file does not write over the first copy; the same one needs no second copy.
    write(file, "[window]\nvsync = true\n");
    CHECK(app::refresh_file(file).done.size() == 1);
    CHECK(read(root / "openmoo2-old.ini") == old);
    CHECK(read(root / "openmoo2-old-2.ini") == "[window]\nvsync = true\n");
    write(file, old);
    CHECK(app::refresh_file(file).done.size() == 1);
    CHECK_FALSE(fs::exists(root / "openmoo2-old-3.ini"));

    // Options that got another name or went (#1083, #1430): the old lines were the program's and go, the player's own
    // stays.
    const fs::path renamed = root / "renamed" / "openmoo2.ini";
    write(renamed,
          "[window]\n#    opt.galaxy.wide: Wide galaxy\n#    opt.galaxy.wide: my favourite\n"
          "#    opt.galaxy.wide_21_9: Galaxy for 21:9\n#    opt.galaxy.fit_window: Galaxy fits my window\n"
          "vsync = false\nlast_rules_remake = opt.galaxy.fit_window\n");
    CHECK(app::refresh_file(renamed).problems.empty());
    CHECK(read(renamed).find("Wide galaxy") == std::string::npos);
    CHECK(read(renamed).find("opt.galaxy.shape_16_9: Galaxy for 16:9") != std::string::npos);
    CHECK(read(renamed).find("opt.galaxy.wide_21_9") == std::string::npos);
    CHECK(read(renamed).find("Galaxy fits my window") == std::string::npos);
    CHECK(read(renamed).find("opt.galaxy.wide: my favourite") != std::string::npos);

    CHECK(app::refresh_file({}).done.empty());
    CHECK(app::refresh_file(root / "none.ini").problems.empty());
    CHECK_FALSE(fs::exists(root / "none.ini"));
}

TEST_CASE("configuration store: an older file that cannot be put in order stays as it is and counts",
          "[app][config][older]") {
    const auto root = test::unique_root("config-order-refused");
    const std::string old = "[window]\nvsync = false\n";
    // Write-protected, and a text that is none.
    const fs::path shut = root / "shut" / "openmoo2.ini";
    write(shut, old);
    fs::permissions(shut, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
    const app::ConfigCreation refused = app::refresh_file(shut);
    CHECK(refused.done.empty());
    REQUIRE(refused.problems.size() == 1);
    CHECK(refused.problems[0].find("write-protected") != std::string::npos);
    CHECK(read(shut) == old);
    CHECK(std::distance(fs::directory_iterator(shut.parent_path()), fs::directory_iterator{}) == 1);
    CHECK_FALSE(app::load_config(shut).config.program.vsync);
    fs::permissions(shut, fs::perms::owner_write, fs::perm_options::add);

    const fs::path odd = root / "odd" / "openmoo2.ini";
    write(odd, old + std::string(3, '\0'));
    CHECK(app::refresh_file(odd).problems.size() == 1);
    CHECK(read(odd) == old + std::string(3, '\0'));
    CHECK_FALSE(fs::exists(root / "odd" / "openmoo2-old.ini"));

    // No room for the copy: here a folder has the name of the file the copy is written through.
    const fs::path full = root / "full" / "openmoo2.ini";
    write(full, old);
    fs::create_directories(root / "full" / "openmoo2-old.ini.tmp" / "x");
    const app::ConfigCreation failed = app::refresh_file(full);
    CHECK(failed.done.empty());
    CHECK(failed.problems.size() == 1);
    CHECK(read(full) == old);
    CHECK_FALSE(fs::exists(root / "full" / "openmoo2-old.ini"));
}

TEST_CASE("configuration store: a start brings defaults and explanations up to date, without a copy (#1060, #1134)",
          "[app][config]") {
    const auto root = test::unique_root("config-refresh");
    const fs::path file = root / "openmoo2.ini";
    const auto files = [&root] { return std::distance(fs::directory_iterator(root), fs::directory_iterator{}); };
    const std::string today = format_config({}, app::rule_names());
    const auto with = [&today](std::string_view words, std::string_view line) {
        const std::size_t from = today.find("## Music.\n");
        const std::size_t end = today.find("\n\n", from);
        return today.substr(0, from) + std::string{words} + std::string{line} + today.substr(end + 1);
    };
    const std::string words =
        "## Other words.\n## Values: a whole number 0 to 100. Default: 80. Example: music_volume = 40\n";
    write(file, with(words, "#music_volume = 80\n"));
    CHECK(app::load_config(file).config.comfort.music_volume == kVolumeAuto);  // also before the file is written
    const app::ConfigCreation done = app::refresh_file(file);
    CHECK(done.done.size() == 1);
    CHECK(done.problems.empty());
    CHECK(read(file) == today);
    CHECK(files() == 1);
    CHECK(app::refresh_file(file).done.empty());
    // What the player has chosen stays, also the default of now.
    write(file, with(words, "music_volume = auto\n"));
    CHECK(app::refresh_file(file).done.size() == 1);
    CHECK(read(file).find("Default: auto. Example: music_volume = 40\nmusic_volume = auto\n") != std::string::npos);
    CHECK(files() == 1);

    // Held, no room, an end in the middle, write-protected: the file of before stays and counts.
    const std::string older =
        "[sound]\n# Values: a whole number 0 to 100. Default: 80. Example: music_volume = 40\n"
        "music_volume = 80\neffects_volume = 5\n";
    for (const std::string& before : {with(words, "music_volume = 7\n"), older}) {
        write(file, before);
        const int volume = before == older ? kVolumeAuto : 7;
        {
            const test::HeldFile held(file);
            if (held.holds()) {
                CHECK(app::refresh_file(file).done.empty());
            }
        }
        CHECK(read(file) == before);
        for (const std::size_t room : {std::size_t{0}, std::size_t{20}, before.size() / 2, std::size_t{5000}}) {
            const DiskFullAfter disk(room);
            const app::ConfigCreation failed = app::refresh_file(file);
            CHECK(failed.done.empty());
            CHECK(failed.problems.size() == 1);
            CHECK(read(file) == before);
            CHECK(files() == 1);  // no copy is left behind either
        }
        fs::permissions(file, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                        fs::perm_options::remove);
        CHECK(app::refresh_file(file).problems.size() == 1);
        CHECK(read(file) == before);
        CHECK(app::load_config(file).config.comfort.music_volume == volume);
        fs::permissions(file, fs::perms::owner_write, fs::perm_options::add);
        write(fs::path(file) += ".tmp", "[sou");  // a program that ended while it wrote
        CHECK(app::refresh_file(file).done.size() == 1);
        CHECK(app::load_config(file).config.comfort.music_volume == volume);
        CHECK(files() == (before == older ? 2 : 1));
    }
    CHECK(read(root / "openmoo2-old.ini") == older);
}

TEST_CASE("configuration store: a copy of an older file never goes over another one (#1060)", "[app][config][older]") {
    const auto root = test::unique_root("config-copies");
    const fs::path file = root / "openmoo2.ini";
    // The player has a file of that name himself, and a program of before has kept one.
    write(root / "openmoo2-old.ini", "mine\n");
    write(root / "openmoo2-old-2.ini", "[window]\nvsync = true\n");
    const std::string older = "[window]\nvsync = false\n";
    write(file, older);
    CHECK(app::refresh_file(file).done.size() == 1);
    CHECK(read(root / "openmoo2-old.ini") == "mine\n");
    CHECK(read(root / "openmoo2-old-2.ini") == "[window]\nvsync = true\n");
    CHECK(read(root / "openmoo2-old-3.ini") == older);
    // An older file that comes while the program runs is kept by the save as well.
    app::SettingsFile run(file);
    ComfortSettings now = run.load().config.comfort;
    write(file, "[window]\nvsync = false\n[sound]\n# mine\nmusic_volume = 6\n");
    now.effects_volume = 9;
    CHECK(run.save(now).empty());
    CHECK(read(root / "openmoo2-old-4.ini") == "[window]\nvsync = false\n[sound]\n# mine\nmusic_volume = 6\n");
    CHECK(read(file).find("\n# mine\nmusic_volume = 6\n") != std::string::npos);
    CHECK(app::load_config(file).config.comfort.effects_volume == 9);
}

TEST_CASE("configuration store: what Classic saves leaves the settings of the Remake as they are (#1060)",
          "[app][config]") {
    const auto root = test::unique_root("config-classic");
    const fs::path file = root / "openmoo2.ini";
    PlayerConfig c;
    c.comfort.widescreen = Widescreen::off;
    c.comfort.fade_speed = 200;
    c.comfort.comforts.tooltips = false;
    c.comfort.last_rules_remake = std::vector<std::string>{"none"};
    write(file, format_config(c, app::rule_names()));
    const std::string before = read(file);
    app::SettingsFile run(file);
    ComfortSettings stored = run.load().config.comfort;
    // Classic plays with the original's values and changes its own switches in what is stored.
    const ComfortSettings classic = effective_comfort_settings(stored, true);
    CHECK(classic.widescreen == Widescreen::off);
    CHECK_FALSE(classic.comforts.tooltips);
    stored.game.auto_save = false;
    stored.last_rules_classic = std::vector<std::string>{"recommended"};
    CHECK(run.save(stored).empty());
    std::string expected = before;
    const auto change = [&expected](std::string_view from, std::string_view to) {
        const std::size_t at = expected.find(from);
        REQUIRE(at != std::string::npos);
        expected.replace(at, from.size(), to);
    };
    change("\n#game_auto_save = true\n", "\ngame_auto_save = false\n");
    // Chosen is something else than never chosen there, so it stands without a '#'.
    change("\n#last_rules_classic = recommended\n", "\nlast_rules_classic = recommended\n");
    CHECK(read(file) == expected);
    // In the Remake both mean the same.
    stored.last_rules_remake = std::vector<std::string>{"recommended"};
    CHECK(run.save(stored).empty());
    CHECK(read(file).find("\n#last_rules_remake = recommended\n") != std::string::npos);
}

TEST_CASE("configuration store: the first start takes the player's comments of an older file along",
          "[app][config][older]") {
    const auto root = test::unique_root("config-older-comments");
    const std::string old = "# mine\r\nmusic_volume = 30\r\nfuture = 1\r\n";
    write(root / "user" / "settings.ini", old);
    const app::ConfigLocation at = app::locate_config(app::Options{}, {.user_dir = root / "user"});
    CHECK(app::create_config(at).done.size() == 1);
    CHECK(read(at.file).find("# mine\r\nmusic_volume = 30\r\nfuture = 1\r\n") != std::string::npos);
    CHECK(read(root / "user" / "settings.ini") == old);
    CHECK(app::refresh_file(at.file).done.empty());
}

TEST_CASE("configuration store: every setting of the menus has a line in the file", "[app][config]") {
    // What a page can set comes back from the file, and the file shows it.
    const std::string fresh = format_config({});
    const auto in_file = [&fresh](const ComfortSettings& changed) {
        const std::string text = format_config({.comfort = changed});
        CHECK(text != fresh);
        CHECK(parse_config(text).config.comfort == changed);
    };
    // The settings (F10).
    for (const ui::SettingRow& row : ui::settings_rows()) {
        if (row.kind == ui::SettingKind::action) {
            continue;
        }
        INFO("settings row: " << row.label.en);
        const int now = row.get(ComfortSettings{});
        std::vector<int> values{0, 1};
        if (row.kind == ui::SettingKind::choice) {
            values.clear();
            std::ranges::transform(row.choices, std::back_inserter(values), &ui::SettingChoice::value);
        } else if (row.kind == ui::SettingKind::volume) {
            values = {0, 50, 100};
        }
        int tried = 0;
        for (const int value : values) {
            if (value != now) {
                ComfortSettings changed;
                row.set(changed, value);
                changed.language_chosen = changed.language != Language::english;  // the program notes the choice
                in_file(changed);
                ++tried;
            }
        }
        CHECK(tried > 0);
    }
    // The page of the original in the GAME menu, and the switches in a battle.
    for (const GameOptionField& field : kGameOptionFields) {
        INFO(field.key);
        ComfortSettings changed;
        changed.game.*field.field = !(changed.game.*field.field);
        in_file(changed);
    }
    for (const BattleSwitchField& field : kBattleSwitchFields) {
        INFO(field.key);
        ComfortSettings changed;
        changed.game.battle.*field.field = !(changed.game.battle.*field.field);
        in_file(changed);
    }
    // The page of the own keys.
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        INFO(kKeyActions[i].id);
        ComfortSettings changed;
        changed.keys.keys[i] = {KeyChord{}, KeyChord{}};
        in_file(changed);
    }
    // The Rules window, both modes: every rule that can be chosen, and the file explains each of them.
    const std::string explained = format_config({}, app::rule_names());
    for (const sim::RuleOptionDef& rule : sim::rule_option_registry()) {
        INFO(rule.id);
        ComfortSettings changed;
        changed.last_rules_remake = std::vector<std::string>{std::string{rule.id}};
        in_file(changed);
        changed = {};
        changed.last_rules_classic = std::vector<std::string>{std::string{rule.id}};
        in_file(changed);
        CHECK((explained.find(std::format(" {}: {}\n", rule.id, rule.name_en)) != std::string::npos) ==
              (rule.implemented && !sim::earlier_shape(rule.id)));
    }
    // The boxes: the build lists and the tutorial's question.
    ComfortSettings changed;
    changed.build_lists = {{.name = "One", .items = {1, 2}}};
    in_file(changed);
    changed = {};
    changed.tutorial_offered = true;
    in_file(changed);
    changed = {};
    changed.tip_wait_all_told = true;
    in_file(changed);
}

TEST_CASE("configuration file: the example in the documentation is the file the program writes", "[app][config]") {
    std::string page = read(fs::path(OPENMOO2_SOURCE_DIR) / "docs" / "configuration.md");
    std::erase(page, '\r');
    const std::string open = "```ini\n";
    const std::size_t from = page.find(open);
    REQUIRE(from != std::string::npos);
    const std::size_t to = page.find("```", from + open.size());
    REQUIRE(to != std::string::npos);
    // Out of date? Put the output of `openmoo2 --print-config` between the marks.
    CHECK(page.substr(from + open.size(), to - from - open.size()) == format_config({}, app::rule_names()));
}

TEST_CASE("configuration store: a file in UTF-16 or with old line ends counts, and is copied before a change (#669)",
          "[app][config]") {
    const fs::path dir = test::unique_root("config-encoding");
    const fs::path file = dir / "openmoo2.ini";
    const std::string plain = "# mine: \xC3\xA4\r\n[sound]\r\nmusic_volume = 7\r\n";
    // The same text as UTF-16 with a byte order mark; its characters are below U+0800.
    const auto utf16 = [&](bool big) {
        std::string out = big ? "\xFE\xFF" : "\xFF\xFE";
        for (std::size_t i = 0; i < plain.size(); ++i) {
            const auto c = static_cast<unsigned char>(plain[i]);
            const char low = static_cast<char>(c < 0x80 ? c : ((c & 0x03U) << 6U) | (plain[++i] & 0x3F));
            out += big ? '\0' : low;
            out += big ? low : '\0';
        }
        return out;
    };
    std::string old_mac = plain;
    std::erase(old_mac, '\n');
    const auto put = [&](const std::string& bytes) { write(file, bytes); };
    const auto copies = [&] {
        std::size_t n = 0;
        for (const auto& e : fs::directory_iterator(dir)) {
            n += e.path() != file ? std::size_t{1} : std::size_t{0};
        }
        return n;
    };
    for (const std::string& bytes : {utf16(false), utf16(true), old_mac}) {
        put(bytes);
        const app::LoadedConfig loaded = app::load_config(file);
        CHECK(loaded.warnings.empty());
        CHECK(loaded.config.comfort.music_volume == 7);
        CHECK(read(file) == bytes);  // reading changes nothing
        ComfortSettings changed = loaded.config.comfort;
        changed.music_volume = 8;
        CHECK(save_settings(file, changed).empty());
        CHECK(app::load_config(file).config.comfort.music_volume == 8);
        CHECK(read(file).find("# mine: \xC3\xA4") != std::string::npos);
        CHECK(read(dir / "openmoo2-old.ini") == bytes);
        CHECK(copies() == 1);
        fs::remove(dir / "openmoo2-old.ini");
    }
    // No text at all, or UTF-16 without its mark: said, kept in a copy, never written behind.
    for (const std::string& bytes : {std::string("\xFF\xFEx", 3), utf16(false).substr(2)}) {
        put(bytes);
        CHECK(app::load_config(file).warnings.size() == 1);
        CHECK_FALSE(app::change_program_settings(file, [](ProgramSettings& p) { p.vsync = false; }).empty());
        CHECK(read(file) == bytes);
        ComfortSettings changed;
        changed.music_volume = 8;
        CHECK(save_settings(file, changed).empty());
        CHECK(app::load_config(file).warnings.empty());
        CHECK(app::load_config(file).config.comfort.music_volume == 8);
        CHECK(read(dir / "openmoo2-old.ini") == bytes);
        fs::remove(dir / "openmoo2-old.ini");
    }
    // A plain file gets no copy.
    put(plain);
    ComfortSettings changed = app::load_config(file).config.comfort;
    changed.music_volume = 9;
    CHECK(save_settings(file, changed).empty());
    CHECK(copies() == 0);
}

TEST_CASE("configuration store: a line that is no UTF-8 counts, and the file is copied before a change (#1045)",
          "[app][config]") {
    const fs::path dir = test::unique_root("config-old-encoding");
    const fs::path file = dir / "openmoo2.ini";
    // Written by the program, then changed with an old editor: one line of each kind.
    const std::string bytes =
        "# mine: \xC3\xA4\n[sound]\nmusic_volume = 7\n[gameplay]\nsave_dir = D:/Spiele/M\xFCller\n";
    write(file, bytes);
    const app::LoadedConfig loaded = app::load_config(file);
    REQUIRE(loaded.warnings.size() == 1);  // the log says which line it is
    CHECK(loaded.warnings.front().find("line 5") != std::string::npos);
    CHECK(loaded.config.comfort.music_volume == 7);
    // On Windows the letter of this computer's old encoding; elsewhere the very bytes, for a folder is called so there.
    const std::string folder = kNamesAreText ? from_old_encoding("D:/Spiele/M\xFCller") : "D:/Spiele/M\xFCller";
    CHECK(loaded.config.comfort.save_dir == folder);
    CHECK(app::save_folder({}, loaded.config.comfort) == path_from_text(folder));
    CHECK(read(file) == bytes);  // reading changes nothing
    ComfortSettings changed = loaded.config.comfort;
    changed.music_volume = 8;
    CHECK(save_settings(file, changed).empty());
    CHECK(read(file).find("# mine: \xC3\xA4") != std::string::npos);
    CHECK(app::load_config(file).config.comfort.save_dir == folder);
    if constexpr (kNamesAreText) {
        CHECK(read(dir / "openmoo2-old.ini") == bytes);
        CHECK(is_utf8(read(file)));
        CHECK(app::load_config(file).warnings.empty());
    } else {
        CHECK_FALSE(fs::exists(dir / "openmoo2-old.ini"));
    }
}

TEST_CASE(
    "configuration store: a file of an older version in an old encoding is put in order, and one line says it (#1045)",
    "[app][config]") {
    const fs::path dir = test::unique_root("config-old-order");
    const auto notes = [](const app::ConfigCreation& done) {
        return std::ranges::count_if(done.problems, [](const std::string& problem) {
            return problem.find("not written as UTF-8 (line 2)") != std::string::npos;
        });
    };
    const std::string bytes = "music_volume = 7\nsave_dir = D:/M\xFCller\n";
    write(dir / "openmoo2.ini", bytes);
    CHECK(notes(app::refresh_file(dir / "openmoo2.ini")) == 1);
    CHECK(read(dir / "openmoo2-old.ini") == bytes);
    CHECK(app::load_config(dir / "openmoo2.ini").config.comfort.music_volume == 7);
    if constexpr (kNamesAreText) {
        CHECK(app::load_config(dir / "openmoo2.ini").warnings.empty());
    }
    // Taken over from another place.
    write(dir / "older" / "openmoo2.ini", bytes);
    app::ConfigLocation at;
    at.file = dir / "new" / "openmoo2.ini";
    at.older = {dir / "older" / "openmoo2.ini"};
    CHECK(notes(app::create_config(at)) == 1);
    CHECK(app::load_config(at.file).config.comfort.music_volume == 7);
}

TEST_CASE("settings file: one that another program holds at the start keeps the player's settings (#1113)",
          "[app][config]") {
    const fs::path dir = test::unique_root("settings-held");
    const fs::path file = dir / "openmoo2.ini";
    const std::string mine = "# mine\n[sound]\nmusic_volume = 7\nlanguage = de\nmy_line = 5\n";
    write(file, mine);
    app::SettingsFile run(file);
    ComfortSettings now;
    {
        const test::HeldFile held(file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const app::LoadedConfig loaded = run.load();
        CHECK(loaded.found);
        CHECK(loaded.unread == file);
        CHECK(loaded.warnings.size() == 1);
        CHECK(loaded.config == silent_file_config());  // the defaults count, but he is not a new player (#1055)
        now = loaded.config.comfort;
        CHECK_FALSE(run.misses(now));
        // Still held: nothing is written, and the change is not forgotten.
        now.game.last_slot = 4;
        CHECK_FALSE(run.save(now).empty());
        CHECK(run.misses(now));
        CHECK_FALSE(app::change_program_settings(file, [](ProgramSettings& p) { p.vsync = false; }).empty());
    }
    CHECK(read(file) == mine);
    // Free again: only what this run has changed.
    now.skip_intro = true;
    CHECK(run.save(now).empty());
    CHECK_FALSE(run.misses(now));
    ComfortSettings after = app::load_config(file).config.comfort;
    CHECK(after.music_volume == 7);
    CHECK(after.language == Language::german);
    CHECK(after.language_chosen);
    CHECK(after.game.last_slot == 4);
    CHECK(after.skip_intro);
    CHECK(read(file).find("\n# mine\n") != std::string::npos);
    CHECK(read(file).find("my_line = 5\n") != std::string::npos);
    // And what the player himself changes from now on counts.
    now.music_volume = 60;
    CHECK(run.save(now).empty());
    CHECK(app::load_config(file).config.comfort.music_volume == 60);
    CHECK(app::load_config(file).config.comfort.language == Language::german);
    CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);
}

TEST_CASE("settings file: what somebody else writes while the program runs stays (#1113)", "[app][config]") {
    const fs::path dir = test::unique_root("settings-shared");
    const fs::path file = dir / "openmoo2.ini";
    write(file, format_config({}));
    app::SettingsFile first(file);
    app::SettingsFile second(file);
    ComfortSettings a = first.load().config.comfort;
    ComfortSettings b = second.load().config.comfort;
    a.music_volume = 11;
    b.effects_volume = 22;
    b.game.last_slot = 3;
    CHECK(first.save(a).empty());
    CHECK(second.save(b).empty());
    a.skip_intro = true;
    CHECK(first.save(a).empty());
    const ComfortSettings both = app::load_config(file).config.comfort;
    CHECK(both.music_volume == 11);
    CHECK(both.effects_volume == 22);
    CHECK(both.game.last_slot == 3);
    CHECK(both.skip_intro);
    // Emptied, or gone: the program has everything it read at the start or has written since, also what is no comfort.
    CHECK(first.change_program([](ProgramSettings& p) { p.data_dir = "D:/Data"; }).empty());
    write(file, "");
    a.fade_speed = 200;
    CHECK(first.save(a).empty());
    CHECK(app::load_config(file).config.comfort == a);
    CHECK(app::load_config(file).config.program.data_dir == "D:/Data");
    fs::remove(file);
    a.fade_speed = 50;
    CHECK(first.save(a).empty());
    CHECK(app::load_config(file).config.comfort == a);
    CHECK(app::load_config(file).config.program.data_dir == "D:/Data");
    // An older encoding, put there meanwhile: kept as it was, as at the start (#669, #1045).
    const std::string old_ends = "# mine\r[sound]\rmusic_volume = 7\r";
    write(file, old_ends);
    a.skip_intro = false;
    CHECK(first.save(a).empty());
    CHECK(read(dir / "openmoo2-old.ini") == old_ends);
    CHECK(app::load_config(file).config.comfort.music_volume == 7);
    CHECK_FALSE(app::load_config(file).config.comfort.skip_intro);
}

TEST_CASE("settings file: a full disk and an end in the middle leave the file of before (#1113)", "[app][config]") {
    const fs::path dir = test::unique_root("settings-full");
    const fs::path file = dir / "openmoo2.ini";
    const std::string old_ends = "# mine\r[sound]\rmusic_volume = 7\r";  // needs a copy before a change
    const std::string plain = format_config({});
    for (const std::string& before : {plain, old_ends}) {
        fs::remove_all(dir);
        write(file, before);
        app::SettingsFile run(file);
        ComfortSettings now = run.load().config.comfort;
        now.music_volume = 33;
        for (const std::size_t room : {std::size_t{0}, std::size_t{20}, old_ends.size(), std::size_t{5000}}) {
            const DiskFullAfter disk(room);
            CHECK_FALSE(run.save(now).empty());
            CHECK(read(file) == before);
            CHECK(run.misses(now));
        }
        // A program that ended while it wrote: the unfinished file beside it does no harm.
        write(fs::path(file) += ".tmp", "[sou");
        CHECK(app::load_config(file).config.comfort.music_volume ==
              parse_config(*config_text(before)).config.comfort.music_volume);
        CHECK(run.save(now).empty());
        CHECK_FALSE(fs::exists(fs::path(file) += ".tmp"));
        CHECK(app::load_config(file).config.comfort.music_volume == 33);
        CHECK(fs::exists(dir / "openmoo2-old.ini") == (before == old_ends));
    }
}

TEST_CASE("settings file: without room for the new file the settings of the older place count, and come later (#1528)",
          "[app][config]") {
    const fs::path dir = test::unique_root("settings-older-no-room");
    app::ConfigLocation at;
    at.file = dir / "program" / "openmoo2.ini";
    at.older = {dir / "user" / "openmoo2.ini"};
    fs::create_directories(at.file.parent_path());
    write(at.older.front(), "music_volume = 7\nmode = classic\n");
    ComfortSettings now;
    std::optional<app::SettingsFile> run;
    {
        const DiskFullAfter disk(0);
        const app::ConfigCreation creation = app::create_config(at);
        CHECK(creation.waiting == at.older.front());
        CHECK(creation.unread.empty());
        CHECK_FALSE(fs::exists(at.file));
        // The start of the program and the windows read the same.
        const PlayerConfig start = app::load_config_in_use(at, creation).config;
        CHECK(start.program.mode == GameMode::classic);
        CHECK(start.comfort.music_volume == 7);
        run.emplace(at.file, creation.waiting, true);
        const app::LoadedConfig loaded = run->load();
        CHECK(loaded.found);
        CHECK(loaded.unread.empty());
        CHECK(loaded.config == start);
        now = loaded.config.comfort;
        now.skip_intro = true;
        CHECK_FALSE(run->save(now).empty());
        CHECK_FALSE(fs::exists(at.file));  // a file of defaults would hide the older one for good
    }
    CHECK(run->save(now).empty());  // there is room again
    const PlayerConfig after = app::load_config(at.file).config;
    CHECK(after.comfort.music_volume == 7);
    CHECK(after.comfort.skip_intro);
    CHECK(after.program.mode == GameMode::classic);
    CHECK(read(at.older.front()) == "music_volume = 7\nmode = classic\n");
}

TEST_CASE("settings file: an older place that cannot be read is taken over later, never forgotten (#1113)",
          "[app][config]") {
    const fs::path dir = test::unique_root("settings-older-held");
    app::ConfigLocation at;
    at.file = dir / "new" / "openmoo2.ini";
    at.older = {dir / "older" / "openmoo2.ini"};
    write(at.older.front(), "music_volume = 7\nmode = classic\n");
    fs::path unread;
    ComfortSettings now;
    {
        const test::HeldFile held(at.older.front());
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const app::ConfigCreation creation = app::create_config(at);
        CHECK(creation.unread == at.older.front());
        CHECK(creation.done.empty());
        CHECK_FALSE(fs::exists(at.file));
        unread = creation.unread;
        app::SettingsFile run(at.file, unread);
        CHECK(run.load().unread == unread);
        now.skip_intro = true;
        CHECK_FALSE(run.save(now).empty());
        CHECK_FALSE(fs::exists(at.file));  // else the older file would never be looked at again
    }
    app::SettingsFile run(at.file, unread);
    (void)run.load();
    CHECK(run.save(now).empty());
    const PlayerConfig after = app::load_config(at.file).config;
    CHECK(after.comfort.music_volume == 7);
    CHECK(after.comfort.skip_intro);
    CHECK(after.program.mode == GameMode::classic);
}

TEST_CASE("configuration store: the mods of the player keep their order, and Classic never gets them (#158)",
          "[app][config][mods]") {
    const auto root = test::unique_root("config-mods");
    const fs::path file = root / "openmoo2.ini";
    const std::vector<std::string> chosen{"example.zebra:1a2b3c4d", "-example.ant:folder"};
    app::SettingsFile run(file);
    ComfortSettings stored = run.load().config.comfort;
    CHECK(stored.mods.empty());
    stored.mods = chosen;
    CHECK(run.save(stored).empty());
    CHECK(read(file).find("\nmods = example.zebra:1a2b3c4d, -example.ant:folder\n") != std::string::npos);
    CHECK(app::load_config(file).config.comfort.mods == chosen);
    CHECK(effective_comfort_settings(stored, false).mods == chosen);
    CHECK(effective_comfort_settings(stored, true).mods.empty());
    // None again: the line of somebody who has never chosen one.
    stored.mods.clear();
    CHECK(run.save(stored).empty());
    CHECK(app::load_config(file).config.comfort.mods.empty());
    write(file, "[remembered]\nmods = ../../evil, example.a:folder\n");
    CHECK(app::load_config(file).config.comfort.mods.empty());
}
