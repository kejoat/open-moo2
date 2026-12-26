// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box of a start that failed (#1093): who gets one, and what it says. No test opens a real one: the function that
// does stands in main() of the program.
#include "openmoo2/app/start_box.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <new>
#include <stdexcept>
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
    CHECK(app::start_box(app::StartFault::start, "no rule tables", logs, Language::english) ==
          app::StartBox{.title = "OpenMOO2",
                        .text = "OpenMOO2 cannot start.\n\nThe reason:\nno rule tables\n\n"
                                "What you can do:\nTry it once more. If that does not help, install OpenMOO2 again, "
                                "into the same folder.\n\n"
                                "The log file in this folder says more:\n" +
                                folder});
    CHECK(app::start_box(app::StartFault::start, "no rule tables", logs, Language::german) ==
          app::StartBox{.title = "OpenMOO2",
                        .text = "OpenMOO2 kann nicht starten.\n\nDer Grund:\nno rule tables\n\n"
                                "Was du tun kannst:\nVersuche es noch einmal. Hilft das nicht, installiere OpenMOO2 "
                                "neu, in denselben Ordner.\n\n"
                                "Mehr steht in der Logdatei in diesem Ordner:\n" +
                                folder});
    // No log yet; no reason known.
    CHECK(app::start_box(app::StartFault::start, "x", {}, Language::english).text ==
          "OpenMOO2 cannot start.\n\nThe reason:\nx\n\n"
          "What you can do:\nTry it once more. If that does not help, install OpenMOO2 again, into the same folder.");
    CHECK(
        app::start_box(app::StartFault::start, "", {}, Language::german).text ==
        "OpenMOO2 kann nicht starten.\n\n"
        "Was du tun kannst:\nVersuche es noch einmal. Hilft das nicht, installiere OpenMOO2 neu, in denselben Ordner.");
    // A text out of a file: no control signs, and never longer than a box can be.
    CHECK(app::start_box(app::StartFault::start, "a\x1B[31mb", {}, Language::english).text.find('\x1B') ==
          std::string::npos);
    CHECK(app::start_box(app::StartFault::start, std::string(100000, 'x'), logs, Language::english).text.size() < 1200);
}

TEST_CASE("start box: after an error in a running game it says what became of the game (#1179)", "[app][start]") {
    using Game = app::AfterError::Game;
    const auto text = [](app::StartFault fault, Language language, const app::AfterError& game) {
        return app::start_box(fault, "x", {}, language, game).text;
    };
    const auto running = app::StartFault::running;
    const std::string none = text(running, Language::english, {});
    CHECK(none.starts_with("OpenMOO2 had to stop because of an error.\n\nThe reason:"));
    const app::AfterError saved{.game = Game::saved, .file = std::filesystem::path{"saves"} / "RESCUED.omsave"};
    CHECK(text(running, Language::english, saved)
              .starts_with("OpenMOO2 had to stop because of an error.\n\nYour game was saved first, in the file "
                           "RESCUED.omsave. The load list shows it.\n\nThe reason:"));
    CHECK(text(running, Language::german, saved).find("in der Datei RESCUED.omsave.") != std::string::npos);
    CHECK(text(app::StartFault::start, Language::english, saved).find("RESCUED") == std::string::npos);
    for (const Language language : {Language::english, Language::german}) {
        CHECK(text(running, language, {.game = Game::unchanged, .file = "SAVE3.GAM"}).find("SAVE3.GAM") !=
              std::string::npos);
        const std::string lost = text(running, language, {.game = Game::lost, .file = {}, .why = "disk full"});
        CHECK(lost.size() > text(running, language, {}).size());
        CHECK(lost.find("disk full") == std::string::npos);  // that is for the log
        // Nobody knows whether there is an older one.
        CHECK(lost.find(language == Language::german ? "letzten Spielstand" : "last saved game") == std::string::npos);
    }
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
    // What to do fits: a wrong option is no broken installation.
    CHECK((shown.front().text.find("without any options") != std::string::npos ||
           shown.front().text.find("ohne Zusätze") != std::string::npos));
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

TEST_CASE("start box: an error that ends a running game is told too, never without a window (#1337)", "[app][start]") {
    // The words.
    const std::filesystem::path logs = std::filesystem::path{"Games"} / "logs";
    const std::string en = app::start_box(app::StartFault::running, "unhandled error: x", logs, Language::english).text;
    CHECK(en.starts_with("OpenMOO2 had to stop because of an error.\n\nThe reason:\nunhandled error: x\n\n"));
    CHECK(en.find("load your last saved game") != std::string::npos);
    CHECK(en.ends_with(content::to_utf8(logs)));
    const std::string de = app::start_box(app::StartFault::running, "x", logs, Language::german).text;
    CHECK(de.starts_with("OpenMOO2 musste wegen eines Fehlers beendet werden.\n\nDer Grund:\nx\n\n"));
    // --test-error is such an error: a run without a window ends with code 1, and nobody is asked to open a box.
    const std::filesystem::path root = test::unique_root("start-box-running");
    const std::string settings = content::to_utf8(root / "openmoo2.ini");
    const std::string saves = content::to_utf8(root / "saves");
    const std::string log = content::to_utf8(root / "log" / "x.log");
    std::vector<app::StartBox> shown;
    const app::StartBoxHost host{.show = [&shown](const app::StartBox& box) { shown.push_back(box); },
                                 .output_unseen = true};
    CHECK(app::main_entry(Args{"--headless", "--mute", "--skip-intro", "--frames", "5", "--window", "640x480",
                               "--settings", settings, "--save-dir", saves, "--log-file", log, "--test-error",
                               "--rules", OPENMOO2_SOURCE_DIR "/data/rules"},
                          host) == 1);
    CHECK(shown.empty());
    CHECK(app::picture_shown());
    CHECK_FALSE(std::filesystem::is_empty(root / "log" / "crash"));
}

TEST_CASE("start box: what to send along is named, and only that (#1400)", "[app][start]") {
    const std::filesystem::path logs = std::filesystem::path{"Games"} / "logs";
    const std::filesystem::path report = std::filesystem::path{"Temp"} / "crash-1.txt";
    const auto text = [](const std::filesystem::path& folder, const std::filesystem::path& file, Language language) {
        return app::start_box(app::StartFault::running, "x", folder, language, {}, file).text;
    };
    // The report lies elsewhere than the log: its own path stands there, with or without a log.
    for (const std::filesystem::path& folder : {logs, std::filesystem::path{}}) {
        const std::string en = text(folder, report, Language::english);
        CHECK(en.find("send the file with the report.") != std::string::npos);
        CHECK(en.find("The report about the error:\n" + content::to_utf8(report)) != std::string::npos);
        CHECK(
            text(folder, report, Language::german).find("Der Bericht über den Fehler:\n" + content::to_utf8(report)) !=
            std::string::npos);
    }
    // No report: the log files, by their ending, because a .dmp may lie there. Neither: no word of a folder.
    CHECK(text(logs, {}, Language::english).find("log files (.log) of the folder below.") != std::string::npos);
    CHECK(text(logs, {}, Language::german).find("Logdateien (.log) aus dem Ordner unten mit.") != std::string::npos);
    CHECK(text({}, {}, Language::english).ends_with("please report it."));
    CHECK(text({}, {}, Language::german).ends_with("dann melde ihn bitte."));
}

TEST_CASE("start box: an error is known also when its report fails (#1400)", "[app][start]") {
    app::begin_start();
    app::StartFailure before;
    app::take_error(before, std::runtime_error("first"), [](const std::string&) { return std::filesystem::path{"r"}; });
    CHECK(before.fault == app::StartFault::start);
    CHECK(before.reason == "unhandled error: first");
    CHECK(before.report == std::filesystem::path{"r"});
    app::note_picture_shown();
    app::StartFailure failure;
    app::take_error(failure, std::bad_alloc{},
                    [](const std::string&) -> std::filesystem::path { throw std::bad_alloc{}; });
    CHECK(failure.fault == app::StartFault::running);
    CHECK(failure.reason.starts_with("unhandled error: "));
    CHECK(failure.report.empty());
    app::begin_start();
}

TEST_CASE("start box: a wrong file on the command line is no broken installation (#1400)", "[app][start]") {
    const std::filesystem::path root = test::unique_root("start-box-files");
    app::Options options;
    options.headless = true;
    options.mute = true;
    options.skip_intro = true;
    options.frames = 1;
    options.window_size = {640, 480};
    options.rules_dir = OPENMOO2_SOURCE_DIR "/data/rules";
    const std::string gone = content::to_utf8(root / "gone.GAM");
    for (const auto file : std::array{&app::Options::load, &app::Options::tactical, &app::Options::campaign}) {
        app::Options wrong = options;
        wrong.*file = gone;
        CHECK(app::run(wrong) == 1);
        CHECK_FALSE(app::start_failure().empty());
        CHECK(app::start_failed_by_options());
    }
    app::Options no_rules = options;  // this one is
    no_rules.load = gone;
    no_rules.rules_dir = gone;
    CHECK(app::run(no_rules) == 1);
    CHECK_FALSE(app::start_failed_by_options());
}
