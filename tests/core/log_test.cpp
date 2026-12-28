// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The log (core/log.hpp): levels per module, the ring of recent lines, the log file and its rotation. No player data.
#include "openmoo2/core/log.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <latch>
#include <string>
#include <thread>

#include "../test_tmp.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/folder_lock.hpp"

namespace {

using openmoo2::log::Level;

// A log set-up that ignores the developer's environment.
openmoo2::log::Config test_config(std::string levels) {
    openmoo2::log::Config config;
    config.levels = std::move(levels);
    config.read_env = false;  // OPENMOO2_LOG of the developer must not change test results
    config.recent_capacity = 16;
    return config;
}

// Logs from a named function, to check the location.
void log_from_helper(int value) {
    OPENMOO2_LOG_INFO("test", "helper value {}", value);
}

// The whole file.
std::string read_file(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

}  // namespace

TEST_CASE("parse_level accepts names case-insensitively", "[core][log]") {
    CHECK(openmoo2::log::parse_level("trace") == Level::trace);
    CHECK(openmoo2::log::parse_level("DEBUG") == Level::debug);
    CHECK(openmoo2::log::parse_level(" Info ") == Level::info);
    CHECK(openmoo2::log::parse_level("warning") == Level::warn);
    CHECK(openmoo2::log::parse_level("critical") == Level::fatal);
    CHECK(openmoo2::log::parse_level("off") == Level::off);
    CHECK(!(openmoo2::log::parse_level("loud").has_value()));
    CHECK(!(openmoo2::log::parse_level("").has_value()));
    CHECK(openmoo2::log::to_string(Level::fatal) == "FATAL");
}

TEST_CASE("parse_level_spec splits default and module levels", "[core][log]") {
    const auto parsed = openmoo2::log::parse_level_spec("info, sim=trace ,render=warn,");
    REQUIRE(parsed.has_value());
    const openmoo2::log::LevelSpec spec = parsed.value_or(openmoo2::log::LevelSpec{});
    CHECK(spec.default_level == Level::info);
    REQUIRE(spec.modules.size() == 2);
    CHECK(spec.modules[0] == std::pair<std::string, Level>{"sim", Level::trace});
    CHECK(spec.modules[1] == std::pair<std::string, Level>{"render", Level::warn});

    const auto empty = openmoo2::log::parse_level_spec("");
    REQUIRE(empty.has_value());
    CHECK(empty.value_or(openmoo2::log::LevelSpec{.default_level = Level::off}).default_level == std::nullopt);

    std::string error;
    CHECK(!(openmoo2::log::parse_level_spec("info,sim=loud", &error).has_value()));
    CHECK(error.find("'loud'") != std::string::npos);
    CHECK(error.find("info,sim=loud") != std::string::npos);
    CHECK(!(openmoo2::log::parse_level_spec("=debug", &error).has_value()));
    CHECK(!(openmoo2::log::parse_level_spec("bad name=debug", &error).has_value()));
}

TEST_CASE("per-module levels are applied and merged at runtime", "[core][log]") {
    REQUIRE(openmoo2::log::init(test_config("warn,sim=trace")));
    CHECK(openmoo2::log::level("sim") == Level::trace);
    CHECK(openmoo2::log::level("render") == Level::warn);
    CHECK(openmoo2::log::module("sim").enabled(Level::trace));
    CHECK(!(openmoo2::log::module("render").enabled(Level::trace)));  // below sink and ring level

    REQUIRE(openmoo2::log::set_levels("render=debug"));
    CHECK(openmoo2::log::level("render") == Level::debug);
    CHECK(openmoo2::log::level("sim") == Level::trace);   // untouched
    CHECK(openmoo2::log::level("other") == Level::warn);  // default unchanged

    std::string error;
    CHECK(!(openmoo2::log::set_levels("error,sim=nonsense", &error)));
    CHECK(openmoo2::log::level("other") == Level::warn);  // invalid spec changes nothing
    CHECK(!(error.empty()));
}

TEST_CASE("ring buffer keeps the last lines in order, including levels below the sink level", "[core][log]") {
    auto config = test_config("info");
    config.recent_capacity = 4;
    config.recent_level = Level::debug;
    REQUIRE(openmoo2::log::init(config));
    for (int i = 0; i < 5; ++i) {
        OPENMOO2_LOG_INFO("test", "line {}", i);
    }
    OPENMOO2_LOG_DEBUG("test", "debug line");  // below the sink level, recorded by the ring
    OPENMOO2_LOG_TRACE("test", "trace line");  // below the ring level: not even formatted

    const auto lines = openmoo2::log::recent_lines();
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].ends_with("line 2"));
    CHECK(lines[1].ends_with("line 3"));
    CHECK(lines[2].ends_with("line 4"));
    CHECK(lines[3].ends_with("debug line"));
    CHECK(lines[3].find(" DEBUG ") != std::string::npos);
}

TEST_CASE("a turn of the simulation does not push the player's steps out of the ring", "[core][log]") {
    auto config = test_config("info");
    REQUIRE(openmoo2::log::init(config));
    const std::size_t before = openmoo2::log::recent_lines().size();
    OPENMOO2_LOG_DEBUG("sim", "a result of the rules");
    CHECK_FALSE(openmoo2::log::module("sim").enabled(Level::debug));  // not even formatted
    CHECK(openmoo2::log::recent_lines().size() == before);
    OPENMOO2_LOG_INFO("sim", "a step");
    CHECK(openmoo2::log::recent_lines().size() == before + 1);
    REQUIRE(openmoo2::log::set_levels("info,sim=trace"));
    CHECK(openmoo2::log::module("sim").enabled(Level::trace));
}

TEST_CASE("formatted lines carry level, module, thread and source location", "[core][log]") {
    REQUIRE(openmoo2::log::init(test_config("info")));
    log_from_helper(42);
    const auto lines = openmoo2::log::recent_lines();
    REQUIRE(!(lines.empty()));
    const std::string& line = lines.back();
    INFO(line);
    CHECK(line.find(" INFO  [test] t" + std::to_string(openmoo2::log::thread_id()) + " ") != std::string::npos);
    CHECK(line.find("log_from_helper (") != std::string::npos);
    CHECK(line.find("log_test.cpp:") != std::string::npos);
    CHECK(line.ends_with("helper value 42"));
    CHECK(line.find('Z') == 23);  // "2026-12-04 13:45:12.123Z"
}

TEST_CASE("function names and source paths are shortened", "[core][log]") {
    using openmoo2::log::detail::short_function_name;
    CHECK(short_function_name("void openmoo2::sim::Train::tick(int) const") == "openmoo2::sim::Train::tick");
    CHECK(short_function_name("std::vector<int> openmoo2::f<std::pair<int, int>>(T) [with T = int]") ==
          "openmoo2::f<std::pair<int, int>>");
    CHECK(short_function_name("void (anonymous namespace)::run(int)") == "(anonymous namespace)::run");
    CHECK(short_function_name("void __cdecl `anonymous-namespace'::run(int)") == "`anonymous-namespace'::run");
    CHECK(short_function_name("auto Foo::operator()(int) const") == "Foo::operator()");
    CHECK(short_function_name("void __cdecl ns::f::<lambda_1>::operator ()(void) const") ==
          "ns::f::<lambda_1>::operator ()");
    CHECK(short_function_name("main") == "main");

    const std::string_view relative = openmoo2::log::detail::relative_source_path(__FILE__);
    INFO(relative);
    CHECK(relative.starts_with("tests"));
    CHECK(relative.ends_with("log_test.cpp"));
}

TEST_CASE("a log line names the function and the file alone", "[core][log]") {
    using openmoo2::log::detail::own_function_name;
    using openmoo2::log::detail::source_file_name;
    CHECK(own_function_name("void openmoo2::sim::Train::tick(int) const") == "tick");
    CHECK(own_function_name("void __cdecl openmoo2::app::`anonymous-namespace'::run(int)") == "run");
    CHECK(own_function_name("void openmoo2::(anonymous namespace)::run(int)") == "run");
    CHECK(own_function_name("void __cdecl openmoo2::ns::f::<lambda_1>::operator ()(void) const") == "f");
    CHECK(own_function_name("openmoo2::ns::f()::<lambda(int)>") == "f");
    CHECK(own_function_name("auto openmoo2::f()::(anonymous class)::operator()() const") == "f");
    CHECK(own_function_name("bool openmoo2::Foo<std::pair<int, a::B>>::operator<(const Foo &) const") == "operator<");
    CHECK(own_function_name("int ns::f<std::pair<int, a::B>>(T)") == "f");
    CHECK(own_function_name("void __cdecl ns::withdraw<class ns::`anonymous-namespace'::Step>(T &)") == "withdraw");
    CHECK(own_function_name("main") == "main");
    CHECK(source_file_name("C:\\repo\\src/core\\src/log.cpp") == "log.cpp");
    CHECK(source_file_name("log.cpp") == "log.cpp");
}

TEST_CASE("a path is printed with one kind of separator", "[core][log]") {
    const std::filesystem::path mixed = std::filesystem::path{"saves/games"} / "SAVE1.GAM";
    const std::string text = openmoo2::log::path_str(mixed);
#if defined(_WIN32)
    CHECK(text == "saves\\games\\SAVE1.GAM");
#else
    CHECK(text == "saves/games/SAVE1.GAM");
#endif
}

TEST_CASE("the small log holds starts and errors only, whatever the levels are (#317)", "[core][log]") {
    const auto dir = openmoo2::test::unique_root("small-log");
    auto config = test_config("off");
    config.file = dir / "detail.log";
    config.small_file = dir / "logs" / "small.log";
    config.small_modules = {"start"};
    REQUIRE(openmoo2::log::init(config));
    OPENMOO2_LOG_INFO("start", "the program starts");
    OPENMOO2_LOG_INFO("test", "a step");
    OPENMOO2_LOG_WARN("test", "a warning");
    OPENMOO2_LOG_ERROR("test", "an error with value {}", 5);
    CHECK(openmoo2::log::log_files().size() == 2);
    openmoo2::log::shutdown();
    OPENMOO2_LOG_ERROR("test", "after the end");

    const std::string text = read_file(config.small_file);
    INFO(text);
    CHECK(text.find("the program starts") != std::string::npos);
    CHECK(text.find("an error with value 5") != std::string::npos);
    CHECK(text.find("a step") == std::string::npos);
    CHECK(text.find("a warning") == std::string::npos);
    CHECK(text.find("after the end") == std::string::npos);
    CHECK(read_file(config.file).empty());  // the detailed one follows the levels
}

TEST_CASE("the small log rotates and keeps the number of files asked for", "[core][log]") {
    const auto dir = openmoo2::test::unique_root("small-log-rotation");
    auto config = test_config("off");
    config.small_file = dir / "small.log";
    config.small_modules = {"start"};
    config.small_max_bytes = 2000;
    config.small_max_files = 2;
    REQUIRE(openmoo2::log::init(config));
    for (int i = 0; i < 200; ++i) {
        OPENMOO2_LOG_INFO("start", "line {}", i);
    }
    const auto files = openmoo2::log::log_files();
    openmoo2::log::shutdown();
    CHECK(files.size() == 3);
    std::size_t on_disk = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        ++on_disk;
        CHECK(entry.file_size() <= 2000);
    }
    CHECK(on_disk == 3);
    CHECK(read_file(config.small_file).find("line 199") != std::string::npos);
}

TEST_CASE("the user's home folder never stands in a log line or breadcrumb", "[core][log]") {
    const std::string home = openmoo2::crash::home_folder();
    if (home.empty()) {
        SKIP("no home folder is set");
    }
    REQUIRE(openmoo2::log::init(test_config("info")));
    OPENMOO2_LOG_INFO("test", "file '{}/games/a.sav', other '{}x/b', again {}/c", home, home, home);
    const std::string line = openmoo2::log::recent_lines().back();
    INFO(line);
    CHECK(line.ends_with("file '~/games/a.sav', other '" + home + "x/b', again ~/c"));
    OPENMOO2_LOG_SCOPE("Home", "file={}/x", home);
    CHECK(openmoo2::log::current_scopes().back().values == "file=x");  // of a path only its last part (#1338)
}

TEST_CASE("log: control signs of a foreign text stand there as numbers (#1063)", "[core][log]") {
    namespace log = openmoo2::log;
    CHECK(log::printable("a\tb \xC3\xA4 \xE2\x82\xAC") == "a\tb \xC3\xA4 \xE2\x82\xAC");
    CHECK(log::printable("\x1B[31mred\x07") == "\\x1b[31mred\\x07");
    CHECK(log::printable("x\x7F\r\n2026-01-01 ERROR") == "x\\x7f\\x0d\n    | 2026-01-01 ERROR");
    CHECK(log::printable("one\ntwo", false) == "one\ntwo");
    CHECK(log::printable("\xC2\x9B"
                         "31m \xC2\xA0") == "\\x9b31m \xC2\xA0");  // the short form of ESC [, and a blank
    CHECK(log::printable("cut off \xC2") == "cut off \xC2");

    // Every line of the log by itself.
    REQUIRE(log::init(test_config("trace")));
    OPENMOO2_LOG_WARN("test", "name '{}'", "\x1B]0;title\x07\nforged");
    const auto lines = log::recent_lines();
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.back().ends_with("name '\\x1b]0;title\\x07\n    | forged'"));
}

TEST_CASE("a second program writes its log beside that of the first (#1856)", "[core][log]") {
    const auto dir = openmoo2::test::unique_root("log-second");
    std::filesystem::create_directories(dir);
    auto config = test_config("off");
    config.file = dir / "detail.log";
    config.small_file = dir / "small.log";
    config.small_modules = {"start"};
    // The first program: it holds the folder of its logs, here from another thread.
    std::latch held{1};
    std::latch done{1};
    std::thread first([&] {
        const openmoo2::FolderLock lock{dir};
        held.count_down();
        done.wait();
    });
    held.wait();
    REQUIRE(openmoo2::log::init(config));
    OPENMOO2_LOG_INFO("start", "the second one");
    const auto files = openmoo2::log::log_files();
    openmoo2::log::shutdown();
    done.count_down();
    first.join();
    REQUIRE_FALSE(files.empty());
    CHECK(files.front() == dir / "detail-2.log");
    CHECK(read_file(dir / "small-2.log").find("the second one") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir / "small.log"));
    // Alone again, the next start takes the usual names.
    REQUIRE(openmoo2::log::init(config));
    CHECK(openmoo2::log::log_files().front() == dir / "detail.log");
    openmoo2::log::shutdown();
}

TEST_CASE("a log file named by hand keeps its name and locks no folder (#1856)", "[core][log]") {
    const auto dir = openmoo2::test::unique_root("log-by-hand");
    std::filesystem::create_directories(dir);
    auto config = test_config("off");
    config.file = dir / "bug.log";  // no small log: nothing of the program's own
    REQUIRE(openmoo2::log::init(config));
    bool free = false;
    std::thread other([&] { free = openmoo2::FolderLock{dir, std::chrono::milliseconds{0}}.held(); });
    other.join();
    CHECK(free);  // the saves and the settings of this folder wait for nothing
    CHECK(openmoo2::log::log_files().front() == dir / "bug.log");
    openmoo2::log::shutdown();
}
