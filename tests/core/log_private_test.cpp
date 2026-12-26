// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The log's marks for calculations on a copy, its quiet reading and the folders it leaves out. No player data.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "../../src/core/src/log_internal.hpp"
#include "../log_to_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/crash.hpp"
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

TEST_CASE("of a path in a crash report only the last part is left (#1338)", "[core][log][crash]") {
    const auto shown = [](std::string text, bool cut = false) {
        text.resize(olog::internal::only_names(text.data(), text.size(), cut));
        return text;
    };
    CHECK(shown(R"(load=D:\Jane Doe\saves\SAVE1.GAM)") == "load=SAVE1.GAM");
    CHECK(shown("/home/jane/saves/SAVE1.GAM") == "SAVE1.GAM");
    CHECK(shown(R"(remove: Access is denied.: "D:\Jane Doe\a.txt", "E:\Jane Doe\b.txt")") ==
          R"(remove: Access is denied.: "a.txt", "b.txt")");
    CHECK(shown("filesystem error: cannot copy: No such file [/srv/jane doe/a] [/srv/jane doe/b]") ==
          "filesystem error: cannot copy: No such file [a] [b]");
    CHECK(shown(R"(cannot read 'D:\O'Neil\x.sav': held (13/2))") == "cannot read 'x.sav': held (13/2)");
    CHECK(shown(R"(cannot read D:\Jane Doe\x.sav: held)") == "cannot read x.sav: held");
    // An apostrophe before a blank inside a folder's name (#1400), and two paths of one line.
    CHECK(shown(R"(cannot read 'D:\Players' Games\Jane Doe\x.sav': held)") == "cannot read 'x.sav': held");
    CHECK(shown(R"('D:\Jane Doe\a' and 'E:\Jane Doe\b')") == "'a' and 'b'");
    CHECK(shown(R"('D:\Players' Games\Jane Do)", true) == "'");
    CHECK(shown(R"(\\server\Jane Doe\x.sav)") == "x.sav");
    CHECK(shown(R"(at ~\OpenMOO2\logs\)") == "at logs");
    CHECK(shown("'/srv/jane'\n/srv/jane/x\nend") == "'jane'\nx\nend");
    // No paths.
    for (const char* text :
         {"", "/", "a / b", "1/2 and/or 3", "./x ../y", "https://example.org", "t: x", "x:y", "~", "\\"}) {
        CHECK(shown(text) == text);
    }
    // A path that is still open where the text was cut: nobody knows whether its end is a folder.
    CHECK(shown(R"(load=D:\Jane Doe\Janes sa)", true) == "load=");
    CHECK(shown(R"('D:\Jane Doe\x' and mo)", true) == "'x' and mo");
}

TEST_CASE("the scopes of a crash report hold no folder, hidden or not (#1338)", "[core][log][crash]") {
    start();
    const std::string folder = "/srv/players/Jane Doe/saves";
    {
        OPENMOO2_LOG_SCOPE("Short", "load={}", folder + "/SAVE1.GAM");
        CHECK(olog::current_scopes().back().values == "load=SAVE1.GAM");
        // Longer than a scope can hold: the cut goes through the folder, the name of the file is still found.
        OPENMOO2_LOG_SCOPE("Long", "load={}", folder + "/" + std::string(600, 'y') + "/SAVE2.GAM");
        CHECK(olog::current_scopes().back().values == "load=SAVE2.GAM");
        OPENMOO2_LOG_SCOPE("LongName", "load={}", folder + "/" + std::string(600, 'y'));
        const std::string values = olog::current_scopes().back().values;
        CHECK(values.starts_with("load=yyy"));
        CHECK(values.ends_with("y..."));
        const std::string home = openmoo2::crash::home_folder();
        OPENMOO2_LOG_SCOPE("Home", "dir={}", home);
        CHECK((home.empty() || olog::current_scopes().back().values == "dir=~"));
    }
    olog::shutdown();
}

TEST_CASE("neither the home folder nor one above it is hidden as a folder: its name would stay (#1400)",
          "[core][log]") {
    const std::filesystem::path home = openmoo2::path_from_text(openmoo2::crash::home_folder());
    if (home.empty()) {
        SKIP("no home folder is set");
    }
    start();
    olog::hide_folder(home);  // as when the program is started there
    olog::hide_folder(home.parent_path());
    const std::string text = openmoo2::crash::home_folder();
    OPENMOO2_LOG_INFO("test", "in '{}' and '{}/x'", text, text);
    CHECK(newest() == "in '~' and '~/x'");
    olog::shutdown();
}
