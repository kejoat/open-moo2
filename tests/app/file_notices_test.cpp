// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The notices about files of the player that another program holds (#1113): the words, once each, none in Classic.
#include "openmoo2/app/file_notices.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/settings_notice.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/render/plain_font.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
using Kind = app::FileNotice::Kind;

namespace {
// Stands there under the name of a real screen.
class Named final : public ui::Screen {
public:
    explicit Named(std::string name) : name_(std::move(name)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::pop(); }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
};
}  // namespace

TEST_CASE("file notices: whole sentences in both languages that name the file (#1113)", "[app][files]") {
    const std::filesystem::path file = std::filesystem::path{"somewhere"} / "openmoo2.ini";
    for (const Kind kind : {Kind::settings_unread, Kind::settings_not_saved, Kind::hall_unread, Kind::hall_not_saved}) {
        const std::string en = app::file_notice_text({.kind = kind, .file = file}, Language::english);
        const std::string de = app::file_notice_text({.kind = kind, .file = file}, Language::german);
        INFO(en << " / " << de);
        for (const std::string& text : {en, de}) {
            CHECK(text.find("openmoo2.ini") != std::string::npos);
            CHECK(text.find("somewhere") == std::string::npos);
            CHECK(text.ends_with('.'));
        }
        CHECK(en.find("erhaps") != std::string::npos);
        CHECK(de.find("ielleicht") != std::string::npos);
    }
    CHECK(app::file_notice_text({.kind = Kind::settings_not_saved, .file = file}, Language::english) ==
          "Your settings could not be saved. Perhaps the disk is full, or openmoo2.ini is write-protected or open in "
          "another program. OpenMOO2 tries it again when you leave.");
}

TEST_CASE("file notices: a picture that cannot be used, with the reason and what helps (#1177)", "[app][files][own]") {
    using Fault = formats::PictureFault;
    std::set<std::string> texts;
    for (const Fault fault :
         {Fault::unknown_kind, Fault::too_large, Fault::cut_off, Fault::damaged, Fault::unsupported}) {
        for (const Language language : {Language::english, Language::german}) {
            const app::FileNotice notice{
                .kind = Kind::picture_refused, .file = std::filesystem::path{"council"} / "16x9.jpg", .fault = fault};
            const std::string text = app::file_notice_text(notice, language);
            INFO(text);
            CHECK(text.starts_with(language == Language::german ? "Dein Bild 16x9.jpg " : "Your picture 16x9.jpg "));
            // Not "the usual picture": another one of the folder may be shown.
            CHECK(text.ends_with(language == Language::german ? " ein anderes Bild." : " another picture."));
            texts.insert(text);
        }
    }
    CHECK(texts.size() == 8);  // cut and damaged read the same
    // A long name does not fill the box.
    const app::FileNotice notice{.kind = Kind::picture_refused, .file = std::string(200, 'x') + ".jpg"};
    CHECK(app::file_notice_text(notice, Language::english).size() < 250);
    // Once a run of the program, and none in Classic.
    app::Session session;
    session.file_notices.add(Kind::picture_refused, "a.jpg", Fault::damaged);
    session.file_notices.add(Kind::picture_refused, "b.jpg", Fault::too_large);
    ui::ScreenStack stack;
    app::show_file_notice(session, stack, true);  // no screen yet: it waits
    const auto first = session.file_notices.take();
    REQUIRE(first);
    CHECK(first->file == "a.jpg");
    CHECK(first->fault == Fault::damaged);
    CHECK(session.file_notices.empty());
    app::Session classic;
    classic.file_notices.add(Kind::picture_refused, "a.jpg", Fault::damaged);
    app::show_file_notice(classic, stack, false);
    CHECK(classic.file_notices.empty());
}

TEST_CASE("file notices: the window of the first import names the settings file and has room for it (#1113)",
          "[app][files]") {
    for (const Language language : {Language::english, Language::german}) {
        const std::string text = app::settings_unread_import_text("openmoo2.ini", language);
        CHECK(text.starts_with("openmoo2.ini "));
        CHECK(render::plain_wrap(text, 608, 1).size() <= 4);  // the lines over the list
        // The same when nothing in it can be used, and about the folder of the game data (#1727, #1731).
        const std::string refused = app::settings_refused_import_text("openmoo2.ini", language);
        CHECK(refused.starts_with("openmoo2.ini "));
        CHECK(render::plain_wrap(refused, 608, 1).size() <= 4);
        const std::string away =
            app::data_folder_import_text("Q:/games of mine/openmoo2/the imported data", true, language);
        CHECK(away.find("the imported data") != std::string::npos);
        CHECK(render::plain_wrap(away, 608, 1).size() <= 4);
    }
}

TEST_CASE("file notices: once for each kind, and none where nobody is told (#1113)", "[app][files][classic]") {
    app::Session session;
    session.file_notices.add(Kind::settings_not_saved, "a.ini");
    session.file_notices.add(Kind::settings_not_saved, "a.ini");
    session.file_notices.add(Kind::hall_unread, "b.M2");
    ui::ScreenStack stack;
    app::show_file_notice(session, stack, true);  // no screen yet: it waits
    CHECK_FALSE(session.file_notices.empty());
    CHECK(session.file_notices.take()->kind == Kind::settings_not_saved);
    CHECK(session.file_notices.take()->kind == Kind::hall_unread);
    CHECK_FALSE(session.file_notices.take());
    session.file_notices.add(Kind::settings_not_saved, "a.ini");  // told already
    CHECK(session.file_notices.empty());
    session.file_notices.add(Kind::hall_unread, "b.M2");  // the page is empty again
    CHECK(session.file_notices.take()->kind == Kind::hall_unread);
    // Classic and runs by a machine.
    session.file_notices.add(Kind::hall_not_saved, "b.M2");
    app::show_file_notice(session, stack, false);
    CHECK(session.file_notices.empty());
    CHECK(stack.empty());
}

TEST_CASE("file notices: over a film they wait, the small one of an event too, and come after it (#1416)",
          "[app][files]") {
    for (const char* film : {"video", "event-clip"}) {
        INFO(film);
        app::Session session;
        session.files = std::make_unique<content::DataFiles>(test::make_galaxy_data("openmoo2-notices-film"));
        session.assets = std::make_unique<ui::Assets>(*session.files);
        session.file_notices.add(Kind::settings_not_saved, "a.ini");
        app::SettingsNotice lines{.waits = true};
        ui::ScreenStack stack;
        stack.push(std::make_unique<Named>("galaxy-map"));
        stack.push(std::make_unique<Named>(film));
        app::show_file_notice(session, stack, true);
        app::show_settings_notice(session, stack, lines);
        CHECK_FALSE(session.file_notices.empty());
        CHECK(lines.waits);
        CHECK(stack.top()->name() == film);
        stack.handle({.type = ui::InputEvent::Type::key_down});  // it ends
        REQUIRE(stack.top()->name() == "galaxy-map");
        app::show_file_notice(session, stack, true);
        app::show_settings_notice(session, stack, lines);
        CHECK(session.file_notices.empty());
        CHECK_FALSE(lines.waits);
    }
}

TEST_CASE("start without data: a person reads which folder has none, a run by a machine reads nothing (#2160)",
          "[app][files]") {
    app::Options person;
    person.data_dir = "Q:/games of mine/openmoo2/the imported data that are gone";
    app::Options machine = person;
    machine.headless = true;
    for (const Language language : {Language::english, Language::german}) {
        const auto text = app::no_data_screen_text(person, language);
        REQUIRE(text);
        CHECK(text->find("that are gone") != std::string::npos);
        CHECK(text->find("--import-screen") != std::string::npos);
        // Drawn as the screen draws it: 46 letters a line, above the hint at row 400.
        const auto lines = render::plain_wrap(*text, 560, 2).size();
        CHECK(120 + static_cast<int>(lines) * render::kPlainLineHeight * 2 <= 400);
        CHECK_FALSE(app::no_data_screen_text(machine, language));
        // A folder with a very long name keeps its end and leaves the hint free.
        app::Options deep = person;
        deep.data_dir = "Q:/" + std::string(250, 'm') + "/the last folder";
        const auto long_text = app::no_data_screen_text(deep, language);
        REQUIRE(long_text);
        CHECK(long_text->find("the last folder") != std::string::npos);
        CHECK(120 + static_cast<int>(render::plain_wrap(*long_text, 560, 2).size()) * render::kPlainLineHeight * 2 <=
              400);
    }
}

TEST_CASE("start without data: the first window follows the computer when no language is chosen (#2162)",
          "[app][files]") {
    for (const bool german : {true, false}) {
        const char* computer = german ? "de" : "en";
#if defined(_WIN32)
        _putenv_s("OPENMOO2_LANGUAGE", computer);
#else
        setenv("OPENMOO2_LANGUAGE", computer, 1);  // NOLINT(concurrency-mt-unsafe): one thread
#endif
        CHECK(app::language_without_data(std::nullopt) == (german ? Language::german : Language::english));
        CHECK(app::language_without_data(Language::english) == Language::english);
        CHECK(app::language_without_data(Language::german) == Language::german);
    }
#if defined(_WIN32)
    _putenv_s("OPENMOO2_LANGUAGE", "");
#else
    unsetenv("OPENMOO2_LANGUAGE");  // NOLINT(concurrency-mt-unsafe): one thread
#endif
}

TEST_CASE("import screen: every text over the list fits its four lines, also with two faults at once (#2164)",
          "[app][files]") {
    using State = content::DataState;
    const std::filesystem::path empty = test::unique_root("openmoo2-warning");
    std::filesystem::create_directories(empty);
    // Fixed folders that are not there, so that every computer reads the same (#2484). The long one is cut to its end,
    // but short enough for a Windows without long paths; the deep one is too long for that.
    const std::filesystem::path usual = "Q:/games of mine/openmoo2/the imported data";
    const std::filesystem::path lengthy = std::filesystem::path{"Q:/"} / std::string(100, 'a') / std::string(100, 'b');
    const std::filesystem::path deep = std::filesystem::path{"Q:/"} / std::string(130, 'a') / std::string(130, 'b');
    for (const Language language : {Language::english, Language::german}) {
        for (const State state :
             {State::no_data, State::unfinished, State::incomplete, State::outdated, State::usable}) {
            for (const int fault : {0, 1, 2}) {
                app::Options o;
                o.settings_file = "openmoo2.ini";
                o.settings_fault = "openmoo2.ini";
                o.settings_unread = fault == 1;
                o.settings_refused = fault == 2;
                o.data_dir_from_config = true;
                const std::string text = app::first_start_warning(o, empty, state, language, {});
                INFO(text);
                CHECK(render::plain_wrap(text, 608, 1).size() <= 4);
                if (fault != 0) {
                    CHECK(text.starts_with("openmoo2.ini "));
                }
            }
        }
        app::Options named;
        named.data_dir_from_config = true;
        for (const auto& folder : {usual, lengthy}) {
            const std::string text = app::first_start_warning(named, folder, State::no_data, language, {});
            INFO(text);
            CHECK(text.find(folder == usual ? std::string{"the imported data"} : "..." + std::string(39, 'a')) !=
                  std::string::npos);
            CHECK(render::plain_wrap(text, 608, 1).size() <= 4);
        }
        // Classic's sentence for the deep one, and the Remake's where Windows refuses its length (#2150).
        const std::string long_name = app::data_folder_import_text(deep, true, language, false);
        INFO(long_name);
        CHECK(long_name.find("..." + std::string(9, 'a')) != std::string::npos);
        CHECK(long_name.find(std::string(130, 'b')) != std::string::npos);
        CHECK(render::plain_wrap(long_name, 608, 1).size() <= 4);
        const LongPathsAssumedOff off;
        for (const bool chosen : {true, false}) {
            const std::string refused = app::data_folder_import_text(deep, chosen, language);
            INFO(refused);
            CHECK(refused.find(language == Language::german ? "zu lang" : "too long") != std::string::npos);
            CHECK(render::plain_wrap(refused, 608, 1).size() <= 4);
        }
    }
}
