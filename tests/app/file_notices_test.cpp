// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The notices about files of the player that another program holds (#1113): the words, once each, none in Classic.
#include "openmoo2/app/file_notices.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/settings_notice.hpp"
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
