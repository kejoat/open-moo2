// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box of a start that failed (#1093): who gets one, and what it says. No test opens a real one: the function that
// does stands in main() of the program.
#include "openmoo2/app/start_box.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;
using Args = std::vector<std::string_view>;

namespace {

// Sets a variable of this test's process; an empty value takes it away.
bool set_variable(const char* name, const std::string& value) {
#if defined(_WIN32)
    return _putenv_s(name, value.c_str()) == 0;
#else
    // NOLINTNEXTLINE(concurrency-mt-unsafe): one thread
    return (value.empty() ? unsetenv(name) : setenv(name, value.c_str(), 1)) == 0;
#endif
}

// Takes the names of a video driver out of the environment of this test's process as long as it lives. They come back
// when the test ends, also when it fails: they keep every later test from opening a window.
class NoVideoDriver {
public:
    NoVideoDriver() {
        for (Variable& v : variables_) {
            v.before = content::environment_variable(v.name);
            REQUIRE(set_variable(v.name, ""));
        }
    }
    ~NoVideoDriver() {
        for (const Variable& v : variables_) {
            set_variable(v.name, v.before);
        }
    }
    NoVideoDriver(const NoVideoDriver&) = delete;
    NoVideoDriver& operator=(const NoVideoDriver&) = delete;
    NoVideoDriver(NoVideoDriver&&) = delete;
    NoVideoDriver& operator=(NoVideoDriver&&) = delete;

private:
    struct Variable {
        const char* name;
        std::string before{};
    };
    std::array<Variable, 2> variables_{{{.name = "SDL_VIDEO_DRIVER"}, {.name = "SDL_VIDEODRIVER"}}};
};

}  // namespace

TEST_CASE("start box: only for a person who would learn nothing otherwise (#1093)", "[app][start]") {
    const app::Options plain;
    CHECK(app::start_box_wanted(Args{}, &plain, "", true));
    CHECK(app::start_box_wanted(Args{"--clasic"}, nullptr, "", true));  // the options could not be read
    CHECK(app::start_box_wanted(Args{}, &plain, "windows", true));
    // Somebody reads the console, a file or a pipe.
    CHECK_FALSE(app::start_box_wanted(Args{}, &plain, "", false));
    // Without a window, whatever is known of the options.
    app::Options headless;
    headless.headless = true;
    CHECK_FALSE(app::start_box_wanted(Args{"--headless"}, &headless, "", true));
    CHECK_FALSE(app::start_box_wanted(Args{"--headless", "--clasic"}, nullptr, "", true));
    CHECK_FALSE(app::start_box_wanted(Args{"--clasic", "--headless=yes"}, nullptr, "", true));
    // Runs by a machine: a video driver that shows nothing, a limit of frames, a script.
    CHECK_FALSE(app::start_box_wanted(Args{}, &plain, "offscreen", true));
    CHECK_FALSE(app::start_box_wanted(Args{"--clasic"}, nullptr, "dummy", true));
    app::Options frames;
    frames.frames = 5;
    CHECK_FALSE(app::start_box_wanted(Args{"--frames", "5"}, &frames, "", true));
    app::Options script;
    script.input_script = "keys.txt";
    CHECK_FALSE(app::start_box_wanted(Args{"--input-script", "keys.txt"}, &script, "", true));
}

TEST_CASE("start box: the reason and the folder of the log, in both languages (#1093)", "[app][start]") {
    const std::filesystem::path logs = std::filesystem::path{"Games"} / "logs";
    const std::string folder = content::to_utf8(logs);
    CHECK(app::start_box("no rule tables", logs, Language::english) ==
          app::StartBox{.title = "OpenMOO2",
                        .text = "OpenMOO2 cannot start.\n\nThe reason:\nno rule tables\n\n"
                                "The log file in this folder says more:\n" +
                                folder});
    CHECK(app::start_box("no rule tables", logs, Language::german) ==
          app::StartBox{.title = "OpenMOO2",
                        .text = "OpenMOO2 kann nicht starten.\n\nDer Grund (auf Englisch):\nno rule tables\n\n"
                                "Mehr steht im Protokoll in diesem Ordner:\n" +
                                folder});
    // No log yet; no reason known.
    CHECK(app::start_box("x", {}, Language::english).text == "OpenMOO2 cannot start.\n\nThe reason:\nx");
    CHECK(app::start_box("", {}, Language::german).text == "OpenMOO2 kann nicht starten.");
    // A text out of a file: no control signs, and never longer than a box can be.
    CHECK(app::start_box("a\x1B[31mb", {}, Language::english).text.find('\x1B') == std::string::npos);
    CHECK(app::start_box(std::string(100000, 'x'), logs, Language::english).text.size() < 1200);
}

TEST_CASE("start box: main_entry hands it over once, and never without a window (#1093)", "[app][start]") {
    std::vector<app::StartBox> shown;
    const auto host = [&shown](bool unseen) {
        return app::StartBoxHost{.show = [&shown](const app::StartBox& box) { shown.push_back(box); },
                                 .output_unseen = unseen};
    };
    // An option nobody knows: the start ends before it reads or writes any file.
    CHECK(app::main_entry(Args{"--headless", "--no-such-option"}, host(true)) == 2);
    CHECK(app::main_entry(Args{"--no-such-option"}, host(false)) == 2);
    CHECK(app::main_entry(Args{"--no-such-option"}) == 2);
    CHECK(app::main_entry(Args{"--version"}, host(true)) == 0);
    CHECK(shown.empty());
    // As a player's start: no video driver is named. Only the function above is called, no window opens.
    const auto drivers = [] {
        return content::environment_variable("SDL_VIDEO_DRIVER") + "," +
               content::environment_variable("SDL_VIDEODRIVER");
    };
    const std::string before = drivers();
    {
        const NoVideoDriver none;
        CHECK(drivers() == ",");
        app::note_picture_shown();  // of an earlier start in this process: it does not count
        CHECK(app::main_entry(Args{"--no-such-option"}, host(true)) == 2);
    }
    CHECK(drivers() == before);
    REQUIRE(shown.size() == 1);
    CHECK(shown.front().text.find("--no-such-option") != std::string::npos);
}

TEST_CASE("start box: a run that ends before its first picture leaves its reason (#1093)", "[app][start]") {
    app::Options options;
    options.headless = true;
    options.mute = true;
    options.skip_intro = true;
    options.frames = 1;
    options.window_size = {640, 480};
    options.rules_dir = content::to_utf8(test::unique_root("start-box") / "no-rules-here");
    for (const bool again : {false, true}) {  // the second time after a game that was shown, as after another import
        INFO("again: " << again);
        CHECK(app::run(options) == 1);
        CHECK_FALSE(app::picture_shown());
        CHECK(app::start_failure().find("no-rules-here") != std::string::npos);
        app::note_picture_shown();
    }
    app::note_picture_shown();  // from here on an error is none of the start
    app::note_start_failure("later");
    CHECK(app::start_failure().find("later") == std::string::npos);
}
