// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The log's marks for calculations on a copy, its quiet reading and the folders it leaves out. No player data.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "../log_to_file.hpp"
#include "../test_tmp.hpp"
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
    const auto file = openmoo2::test::unique_root("log-long-message") / "x.log";
    openmoo2::test::log_to(file);
    const std::string ordinary(9000, 'x');
    OPENMOO2_LOG_INFO("test", "{}", ordinary);
    OPENMOO2_LOG_INFO("test", "it begins so: {}", std::string(20 * 1024 * 1024, 'x'));
    // Control signs do not make it long again, and letters of several bytes stay whole wherever the cut is.
    OPENMOO2_LOG_INFO("test", "{}", std::string(100000, '\x01'));
    for (std::size_t before = 0; before < 4; ++before) {
        std::string text(before, 'a');
        for (int k = 0; k < 5000; ++k) {
            text += "\xF0\x9F\x9A\x80";
        }
        OPENMOO2_LOG_INFO("test", "{}", text);
    }
    OPENMOO2_LOG_INFO("test", "short again");
    std::vector<std::string> texts;
    for (const std::string& line : openmoo2::test::end_log(file)) {
        if (line.find(" [test] ") != std::string::npos) {
            texts.push_back(line.substr(line.find("): ") + 3));
        }
    }
    REQUIRE(texts.size() == 8);
    CHECK((texts[0] == ordinary));  // in brackets: a failure prints no 9000 letters
    CHECK(texts[1].starts_with("it begins so: xxx"));
    CHECK(texts[1].ends_with("xxx...(20971534 bytes)"));
    for (std::size_t k = 1; k < 7; ++k) {
        INFO(k);
        CHECK(texts[k].size() > 8000);
        CHECK(texts[k].size() < 8300);
        CHECK((is_utf8(texts[k])));
    }
    CHECK(texts[7] == "short again");
}

TEST_CASE("of a hidden folder nothing is left where a long message is cut (#1115)", "[core][log]") {
    const auto file = openmoo2::test::unique_root("log-cut-folder") / "x.log";
    openmoo2::test::log_to(file);
    const std::string folder = "/srv/players/Somebody Special/saves";
    olog::hide_folder(folder);
    for (std::size_t before = 8000; before < 9400; ++before) {
        std::string text(before, 'x');
        text += " " + folder + "/SAVE1.omsave " + std::string(3000, 'y');
        OPENMOO2_LOG_INFO("test", "{}", text);
    }
    std::size_t cut = 0;
    std::size_t with_a_part = 0;
    for (const std::string& line : openmoo2::test::end_log(file)) {
        if (line.find(" [test] ") == std::string::npos) {
            continue;  // what the log says of itself
        }
        cut += line.ends_with(" bytes)") ? std::size_t{1} : std::size_t{0};
        const bool part = line.find("/s") != std::string::npos || line.find("players") != std::string::npos;
        with_a_part += part ? std::size_t{1} : std::size_t{0};
    }
    CHECK(cut == 1400);
    CHECK(with_a_part == 0);
}
