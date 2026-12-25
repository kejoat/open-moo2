// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The log's marks for calculations on a copy, its quiet reading and the folders it leaves out. No player data.
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

using openmoo2::is_utf8;
namespace olog = openmoo2::log;

namespace {

// A ring-only log at trace.
void start() {
    olog::Config config;
    config.levels = "trace";
    config.read_env = false;
    REQUIRE(olog::init(config));
}

// The text of the newest line, after its location.
std::string newest() {
    const auto lines = olog::recent_lines();
    REQUIRE(!lines.empty());
    const std::string& line = lines.back();
    return line.substr(line.find("): ") + 3);
}

}  // namespace

TEST_CASE("a mark stands before every line of its time", "[core][log]") {
    start();
    {
        const olog::Mark mark{"[preview] "};
        OPENMOO2_LOG_DEBUG("test", "one {}", 1);
        CHECK(newest() == "[preview] one 1");
        {
            const olog::Mark inner{"[replay] "};
            OPENMOO2_LOG_DEBUG("test", "two");
            CHECK(newest() == "[replay] two");
        }
        OPENMOO2_LOG_DEBUG("test", "three");
        CHECK(newest() == "[preview] three");
    }
    OPENMOO2_LOG_DEBUG("test", "four");
    CHECK(newest() == "four");
    olog::shutdown();
}

TEST_CASE("quiet reading leaves out everything below a warning", "[core][log]") {
    start();
    OPENMOO2_LOG_DEBUG("test", "before");
    {
        const olog::Quiet quiet;
        OPENMOO2_LOG_INFO("test", "not written");
        CHECK(newest() == "before");
        OPENMOO2_LOG_WARN("test", "a warning stays");
        CHECK(newest() == "a warning stays");
    }
    OPENMOO2_LOG_DEBUG("test", "after");
    CHECK(newest() == "after");
    olog::shutdown();
}

TEST_CASE("hidden folders are left out of the lines", "[core][log]") {
    start();
    olog::hide_folder("/srv/games/My Orion/saves");
    olog::hide_folder("runs");  // a bare word is no folder to hide
    OPENMOO2_LOG_INFO("test", "written to {}", "/srv/games/My Orion/saves/SAVE1.omsave: 3 bytes");
    CHECK(newest() == "written to SAVE1.omsave: 3 bytes");
    OPENMOO2_LOG_INFO("test", "folder '{}' and {}", "/srv/games/My Orion/saves", "/srv/games/My Orion/saves2/x");
    CHECK(newest() == "folder 'saves' and /srv/games/My Orion/saves2/x");
    OPENMOO2_LOG_INFO("test", "12 runs/s");
    CHECK(newest() == "12 runs/s");
    olog::shutdown();
    start();  // after a shutdown they are forgotten
    OPENMOO2_LOG_INFO("test", "{}", "/srv/games/My Orion/saves/a");
    CHECK(newest() == "/srv/games/My Orion/saves/a");
    olog::shutdown();
}

TEST_CASE("a message of any length becomes a line of some kilobytes (#1115)", "[core][log]") {
    start();
    const std::string ordinary(8000, 'x');
    OPENMOO2_LOG_INFO("test", "{}", ordinary);
    CHECK(newest() == ordinary);
    OPENMOO2_LOG_INFO("test", "it begins so: {}", std::string(20 * 1024 * 1024, 'x'));
    CHECK(newest().starts_with("it begins so: xxx"));
    CHECK(newest().ends_with("xxx...(20971534 bytes)"));
    CHECK(newest().size() < 8300);
    // Letters of several bytes stay whole wherever the cut is, and control signs do not make it long again.
    for (std::size_t before = 0; before < 4; ++before) {
        std::string text(before, 'a');
        for (int k = 0; k < 5000; ++k) {
            text += "\xF0\x9F\x9A\x80";
        }
        OPENMOO2_LOG_INFO("test", "{}", text);
        CHECK(is_utf8(newest()));
    }
    OPENMOO2_LOG_INFO("test", "{}", std::string(100000, '\x01'));
    CHECK(newest().size() < 8300);
    olog::shutdown();
}

TEST_CASE("of a hidden folder nothing is left where a long message is cut (#1115)", "[core][log]") {
    start();
    const std::string folder = "/srv/players/Somebody Special/saves";
    olog::hide_folder(folder);
    for (std::size_t before = 8000; before < 9400; ++before) {
        std::string text(before, 'x');
        text += " " + folder + "/SAVE1.omsave " + std::string(3000, 'y');
        OPENMOO2_LOG_INFO("test", "{}", text);
        const std::string line = newest();
        INFO(before);
        REQUIRE(line.find("/srv") == std::string::npos);
        REQUIRE(line.find("players") == std::string::npos);
    }
    olog::shutdown();
}
