// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// In-process parts of the crash handler (report writing without crashing, support bundle). A real crash is
// tested with the program itself (tests/crash_option.cmake).
#include "openmoo2/core/crash.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/core/log.hpp"

namespace {

namespace fs = std::filesystem;

// Scratch folder below the test working directory (the build folder), emptied first.
fs::path scratch(const std::string& name) {
    const fs::path dir = openmoo2::test::unique_root("openmoo2-test-tmp", fs::current_path()) / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

// The whole file.
std::string read_file(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

}  // namespace

TEST_CASE("write_report contains reason, scopes, recent lines and app info", "[core][crash]") {
    const fs::path dir = scratch("crash-report");
    openmoo2::log::Config config;
    config.read_env = false;
    config.levels = "info";
    REQUIRE(openmoo2::log::init(config));
    REQUIRE(openmoo2::crash::install({.report_dir = dir / "reports", .app_info = [] {
                                          return openmoo2::crash::AppInfo{{"edition", "test"}, {"cash", "4711"}};
                                      }}));
    CHECK(openmoo2::crash::report_dir() == fs::absolute(dir / "reports"));

    OPENMOO2_LOG_SCOPE("Outer", "map={}", "TEST.MAP");
    OPENMOO2_LOG_SCOPE("Inner", "x={} y={}", 5, 9);
    OPENMOO2_LOG_INFO("test", "before the report");
    OPENMOO2_LOG_DEBUG("test", "debug before the report");
    const fs::path report = openmoo2::crash::write_report("test reason 123");
    REQUIRE(!(report.empty()));
    REQUIRE(fs::exists(report));
    CHECK(report.filename().string().starts_with("crash-"));

    const std::string text = read_file(report);
    INFO(text);
    CHECK(text.find("reason:   test reason 123") != std::string::npos);
    CHECK(text.find("#0 Outer [map=TEST.MAP]") != std::string::npos);
    CHECK(text.find("#1 Inner [x=5 y=9]") != std::string::npos);
    CHECK(text.find("before the report") != std::string::npos);
    CHECK(text.find("debug before the report") != std::string::npos);
    CHECK(text.find("cash: 4711") != std::string::npos);
    CHECK(text.find("== End of report ==") != std::string::npos);

    // A second report in the same second gets its own file.
    const fs::path second = openmoo2::crash::write_report("second");
    REQUIRE(!(second.empty()));
    CHECK(second != report);
}

TEST_CASE("support bundle collects logs, reports and extra files", "[core][crash]") {
    const fs::path dir = scratch("support-bundle");
    openmoo2::log::Config config;
    config.read_env = false;
    config.file = dir / "logs" / "openmoo2.log";
    REQUIRE(openmoo2::log::init(config));
    OPENMOO2_LOG_INFO("test", "line for the bundle");
    REQUIRE(openmoo2::crash::install({.report_dir = dir / "logs"}));
    REQUIRE(!(openmoo2::crash::write_report("bundle test").empty()));
    {
        std::ofstream extra{dir / "settings.ini"};
        extra << "scale=2\n";
    }
    const std::vector<fs::path> extras{dir / "settings.ini", dir / "does-not-exist.cfg"};

    const fs::path bundle = openmoo2::crash::write_support_bundle(dir / "out", extras);
    REQUIRE(!(bundle.empty()));
    CHECK(fs::exists(bundle / "logs" / "openmoo2.log"));
    CHECK(fs::exists(bundle / "extra" / "1-settings.ini"));
    bool has_report = false;
    for (const auto& entry : fs::directory_iterator(bundle / "crash")) {
        has_report = has_report || entry.path().filename().string().starts_with("crash-");
    }
    CHECK(has_report);
    const std::string manifest = read_file(bundle / "manifest.txt");
    INFO(manifest);
    CHECK(manifest.find("missing: ") != std::string::npos);
    CHECK(manifest.find("does-not-exist.cfg") != std::string::npos);
    CHECK(read_file(bundle / "logs" / "openmoo2.log").find("line for the bundle") != std::string::npos);
    openmoo2::log::shutdown();  // release the log file before the next test removes the folder
}

TEST_CASE("support bundle lists the app info (e.g. the active mods)", "[core][crash]") {
    const fs::path dir = scratch("support-bundle-info");
    REQUIRE(openmoo2::crash::install({.report_dir = dir / "crash", .app_info = [] {
                                          return openmoo2::crash::AppInfo{
                                              {"mods.active[1]", "demo 1.2.0 sha256:ab running"}};
                                      }}));
    const fs::path bundle = openmoo2::crash::write_support_bundle(dir / "out");
    REQUIRE(!(bundle.empty()));
    const std::string manifest = read_file(bundle / "manifest.txt");
    INFO(manifest);
    CHECK(manifest.find("[app info]\nmods.active[1]: demo 1.2.0 sha256:ab running\n") != std::string::npos);
    REQUIRE(openmoo2::crash::install({.report_dir = dir / "crash"}));  // no provider: the section says so
    CHECK(read_file(openmoo2::crash::write_support_bundle(dir / "out2") / "manifest.txt")
              .find("(no provider installed)") != std::string::npos);
    // Extra lines of the caller (the CLI's installed mods) follow the provider's, or stand alone without one.
    const openmoo2::crash::AppInfo extra{{"mods.installed[1]", "demo 1.2.0 sha256:ab (demo; on, load order 1)"}};
    const std::string alone =
        read_file(openmoo2::crash::write_support_bundle(dir / "out3", {}, nullptr, extra) / "manifest.txt");
    INFO(alone);
    CHECK(alone.find("[app info]\nmods.installed[1]: demo 1.2.0 sha256:ab (demo; on, load order 1)\n") !=
          std::string::npos);
    CHECK(alone.find("(no provider installed)") == std::string::npos);
}

// Security re-review (M8.13) R11: the bundle's text files show the home folder (it holds the user name) as "~".
TEST_CASE("support bundle hides the home folder in its text files", "[core][crash][security]") {
    using openmoo2::crash::hide_home_folder;
    CHECK(hide_home_folder(R"(open 'C:\Users\Jane Doe\OpenMOO2\x.log' and C:/Users/Jane Doe/y)",
                           R"(C:\Users\Jane Doe)") == R"(open '~\OpenMOO2\x.log' and ~/y)");
    CHECK(hide_home_folder(R"({"path": "C:\Users\Jane\a"})", R"(C:\Users\Jane)") == R"({"path": "~\a"})");
    CHECK(hide_home_folder("/home/jane/.local/share/x and /home/janet", "/home/jane") ==
          "~/.local/share/x and /home/janet");
    CHECK(hide_home_folder("nothing here", "") == "nothing here");
#if defined(_WIN32)
    CHECK(hide_home_folder(R"(c:\users\jane\x)", R"(C:\Users\Jane)") == R"(~\x)");
#endif

    const std::string home = openmoo2::crash::home_folder();
    if (home.empty()) {
        SKIP("no home folder in the environment");
    }
    const fs::path dir = scratch("support-bundle-home");
    openmoo2::log::Config config;
    config.read_env = false;
    config.file = dir / "logs" / "openmoo2.log";
    REQUIRE(openmoo2::log::init(config));
    OPENMOO2_LOG_INFO("test", "the user's folder is '{}'", home);
    const fs::path bundle = openmoo2::crash::write_support_bundle(dir / "out");
    openmoo2::log::shutdown();
    REQUIRE(!(bundle.empty()));
    const std::string copy = read_file(bundle / "logs" / "openmoo2.log");
    CHECK(copy.find("the user's folder is '~'") != std::string::npos);
    CHECK(copy.find(home) == std::string::npos);
}

TEST_CASE("a crash report holds no folder in its reason, its app info and its stack trace (#1338)", "[core][crash]") {
    const fs::path dir = scratch("crash-private");
    openmoo2::log::Config config;
    config.read_env = false;
    REQUIRE(openmoo2::log::init(config));
    REQUIRE(openmoo2::crash::install({.report_dir = dir / "reports", .app_info = [] {
                                          return openmoo2::crash::AppInfo{{"file", "/srv/Jane Doe/game.sav"}};
                                      }}));
    // Longer than what a report keeps of a reason: a path that the cut goes through is left out.
    for (const std::string& before : {std::string{}, std::string(8160, 'x') + " "}) {
        const std::string text = read_file(
            openmoo2::crash::write_report(before + "cannot open \"/srv/Jane Doe/a.sav\", \"D:\\Jane Doe\\b.sav\" in " +
                                          openmoo2::crash::home_folder()));
        INFO(text);
        CHECK(text.find("Jane") == std::string::npos);
        CHECK(text.find("file: game.sav") != std::string::npos);
        CHECK((!before.empty() || text.find("cannot open \"a.sav\", \"b.sav\"") != std::string::npos));
        // Neither the program nor the sources with a folder outside the repository.
        const auto between = [&text](std::string_view from, std::string_view to) {
            const std::size_t at = text.find(from);
            REQUIRE(at != std::string::npos);
            return text.substr(at, text.find(to, at) - at);
        };
        const std::string traces =
            between("== Stack trace (raw", "== Last log lines") + between("== Stack trace (symbolized)", "== App info");
        CHECK(traces.find(openmoo2::log::path_str(fs::current_path())) == std::string::npos);
        const std::string home = openmoo2::crash::home_folder();
        CHECK((home.empty() || traces.find(home) == std::string::npos));
    }
    openmoo2::log::shutdown();
}

TEST_CASE("the spare folder takes the reports when the first one cannot (#1340)", "[core][crash]") {
    const fs::path dir = scratch("crash-spare");
    std::ofstream{dir / "logs"} << "a file where the folder should be";
    // The folder cannot even be made.
    CHECK_FALSE(openmoo2::crash::install({.report_dir = dir / "logs" / "crash"}));
    REQUIRE(openmoo2::crash::install({.report_dir = dir / "logs" / "crash", .spare_dir = dir / "spare"}));
    CHECK(openmoo2::crash::write_report("one").parent_path() == fs::absolute(dir / "spare"));
    // It was there and takes no file later on; the spare one is made only then.
    const fs::path later = dir / "later";
    REQUIRE(openmoo2::crash::install({.report_dir = later, .spare_dir = dir / "spare-2"}));
    CHECK_FALSE(fs::exists(dir / "spare-2"));
    fs::remove(later);
    std::ofstream{later} << "gone";
    const fs::path report = openmoo2::crash::write_report("two");
    CHECK(report.parent_path() == fs::absolute(dir / "spare-2"));
    CHECK(fs::exists(report));
    CHECK(openmoo2::crash::report_dir() == fs::absolute(dir / "spare-2"));
    // As soon as the first one works again, it is used again.
    fs::remove(later);
    fs::create_directories(later);
    CHECK(openmoo2::crash::write_report("three").parent_path() == fs::absolute(later));
}

TEST_CASE("the last log lines of a crash report hold no folder, also one nobody has named (#1400)", "[core][crash]") {
    const fs::path dir = scratch("crash-lines");
    openmoo2::log::Config config;
    config.read_env = false;
    config.levels = "info";
    REQUIRE(openmoo2::log::init(config));
    REQUIRE(openmoo2::crash::install({.report_dir = dir}));
    OPENMOO2_LOG_INFO("test", "checked /srv/Jane Doe/games");
    OPENMOO2_LOG_INFO("test", "file 'D:\\Jane Doe\\a.sav': 3 bytes");
    // The ring keeps the beginning of a line only: here it ends inside the folder's name.
    for (std::size_t letters = 380; letters < 500; ++letters) {
        OPENMOO2_LOG_INFO("test", "{} /srv/Jane Doe/games/a.sav", std::string(letters, 'x'));
    }
    const std::string text = read_file(openmoo2::crash::write_report("lines"));
    CHECK(text.find("checked games\n") != std::string::npos);
    CHECK(text.find("file 'a.sav': 3 bytes\n") != std::string::npos);
    CHECK(text.find("Jane") == std::string::npos);
    // An error that was caught needs no copy of the memory.
    for (const auto& entry : fs::directory_iterator(dir)) {
        CHECK(entry.path().extension() == ".txt");
    }
    openmoo2::log::shutdown();
}
