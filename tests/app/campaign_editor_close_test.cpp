// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program is closed while a text of a campaign is being typed (#2515), without game data: what was just emptied is
// finished as if the author had left the field, and the files hold no blank text.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>

#include "../editor/made_up_galaxy.hpp"
#include "../editor/text_bench.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/work.hpp"
#include "openmoo2/ui/editor_screen.hpp"

using namespace openmoo2;

TEST_CASE("campaign editor: closing the program leaves no text blank that was just emptied",
          "[app][editor][texts][review]") {
    auto begun = editor::Work::begin("en", test::unique_root("editor-close"), 100, test::made_up_look());
    REQUIRE(begun.has_value());
    const auto desk = std::make_shared<ui::EditorDesk>();
    desk->work = std::move(*begun);
    editor::Work& work = *desk->work;
    REQUIRE(work.begin_language("l", "de").fault.empty());
    const editor::TextRow first = work.text_table().rows[0], second = work.text_table().rows[1];
    REQUIRE(work.type_translation("t", first.key, "de", "Hallo").empty());
    work.finish_typing();
    REQUIRE(work.save_now());
    app::Session session;
    session.editor_desk = desk;
    REQUIRE(work.type_translation("t", first.key, "de", "").empty());
    CHECK(app::save_open_editor(session).empty());
    REQUIRE(work.type_row("t", second, "").empty());
    CHECK(app::save_open_editor(session).empty());

    const auto files = campaign::read_folder(work.folder());
    REQUIRE(files);
    const auto opened = editor::Document::open(*files);
    REQUIRE(opened.has_value());
    CHECK(opened->find({std::string{"text/de.json"}, first.key}) == nullptr);  // the player reads the first language
    const JsonValue* words = opened->find({std::string{"text/en.json"}, second.key});
    REQUIRE(words != nullptr);
    CHECK(words->string == second.words);
}

TEST_CASE("campaign editor: closing the program says why a text was taken back (#2794)",
          "[app][editor][texts][limits]") {
    test::Bench b;
    b.fill(test::kEn, 40, {test::words(test::kEn, b.key(b.begin()), "X")});
    const auto desk = std::make_shared<ui::EditorDesk>();
    desk->work = std::move(b.work);
    app::Session session;
    session.editor_desk = desk;
    REQUIRE(desk->work->type(editor::Work::Text::begin, "t", "").empty());
    const std::string said = app::save_open_editor(session);
    CHECK(said.starts_with("The text says again what it said before"));
    CHECK(said.ends_with("Do you want to leave?"));
    CHECK(desk->work->lamp() == editor::Work::Lamp::saved);
    CHECK(app::save_open_editor(session).empty());  // it was said
}

TEST_CASE("campaign editor: closing the program tells of two versions only when there are two (#2840)",
          "[app][editor][review]") {
    test::Bench b;
    REQUIRE(b.work->save_now());
    const auto desk = std::make_shared<ui::EditorDesk>();
    desk->work = std::move(b.work);
    app::Session session;
    session.editor_desk = desk;
    REQUIRE(desk->work->type(editor::Work::Text::begin, "t", "Another word").empty());
    {
        bool first = true;  // the disk refuses once
        const InsteadOfFlush once{[&first](const std::filesystem::path&) { return !std::exchange(first, false); }};
        const std::string said = app::save_open_editor(session);
        CHECK(said.starts_with("Your campaign in the editor is not saved."));
        CHECK(said.find("two versions") == std::string::npos);
    }
    CHECK(app::save_open_editor(session).empty());
    CHECK(desk->work->lamp() == editor::Work::Lamp::saved);
    // And with two versions it says so, and how they are kept.
    REQUIRE(desk->work->type(editor::Work::Text::begin, "t", "Mine").empty());
    std::ofstream(desk->work->folder() / "text" / "en.json", std::ios::binary | std::ios::app) << "\n";
    const std::string two = app::save_open_editor(session);
    CHECK(two.starts_with("There are two versions of your campaign"));
    CHECK(two.find("Both versions are kept") != std::string::npos);
}
