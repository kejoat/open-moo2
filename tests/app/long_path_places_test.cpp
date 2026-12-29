// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A path that is only too long for Windows is called too long, not missing: saving, the start of the program, the
// data folder and the slots of the original (#2150).
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "../long_folder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/render/plain_font.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2 {
namespace {

namespace fs = std::filesystem;

bool says(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

TEST_CASE("long paths: saving says that the path is too long, not that the folder is gone (#2150)",
          "[app][long-path]") {
    const fs::path deep = test::long_folder(test::unique_root("openmoo2-places-save"));  // never made
    const LongPathsAssumedOff off;
    app::Session session;
    session.save_dir = deep;
    session.auto_save_dir = deep;
    CHECK(says(app::slot_not_saved_text(session, 3), "the path of the save folder is too long"));
    CHECK_FALSE(says(app::auto_not_saved_text(session), "cannot be reached"));
    session.language = Language::german;
    CHECK(says(app::slot_not_saved_text(session, 3), "zu lang"));
}

TEST_CASE("long paths: a file too long in a folder that is short enough is named (#2150)", "[app][long-path]") {
    const fs::path root = test::unique_root("openmoo2-places-file");
    // 244 letters: the folder passes, SAVE3 with its ending does not.
    const std::size_t have = root.native().size() + 1;
    if (have >= 200) {
        SKIP("the temporary folder is too deep for this case");
    }
    const fs::path dir = root / std::string(244 - have, 'a');
    fs::create_directories(dir);
    const LongPathsAssumedOff off;
    app::Session session;
    session.save_dir = dir;
    CHECK(says(app::slot_not_saved_text(session, 3), "the path of the file SAVE3."));
    session.language = Language::german;
    CHECK(says(app::slot_not_saved_text(session, 3), "Der Pfad der Datei SAVE3."));
}

TEST_CASE("long paths: Classic keeps the sentence it had (#2150)", "[app][long-path][classic]") {
    const fs::path deep = test::long_folder(test::unique_root("openmoo2-places-classic"));
    const LongPathsAssumedOff off;
    app::Session session;
    session.game_mode = save::SidecarMode::classic;
    session.save_dir = deep;
    CHECK(says(app::slot_not_saved_text(session, 3), "the save folder cannot be reached"));
}

TEST_CASE("long paths: the start says that the save folder's path is too long (#2150)", "[app][long-path]") {
    const fs::path root = test::unique_root("openmoo2-places-start");
    const fs::path deep = test::long_folder(root);
    const LongPathsAssumedOff off;
    CHECK(says(app::long_save_folder_text(deep, Language::english), "too long"));
    CHECK(says(app::long_save_folder_text(deep, Language::german), "zu lang"));
    CHECK(app::long_save_folder_text(root, Language::english).empty());
    CHECK(app::long_save_folder_text({}, Language::english).empty());
}

TEST_CASE("long paths: the data folder is not called missing (#2150)", "[app][long-path]") {
    const fs::path deep = test::long_folder(test::unique_root("openmoo2-places-data"));
    const LongPathsAssumedOff off;
    for (const bool named : {true, false}) {
        const std::string english = app::data_folder_import_text(deep, named, Language::english);
        CHECK(says(english, "too long"));
        CHECK_FALSE(says(english, "not there"));
        // Only who has named a folder is told that no import is needed.
        CHECK(says(english, "you need no import") == named);
        CHECK(says(app::data_folder_import_text(deep, named, Language::german), "zu lang"));
    }
    // Classic keeps what it said.
    CHECK(says(app::data_folder_import_text(deep, true, Language::english, false), "not there"));
    CHECK(app::data_folder_import_text(deep, false, Language::english, false).empty());
}

// The page that stands in place of the main menu (#2160): the same words, the folder, and room for the hint at row 400.
TEST_CASE("long paths: the page without game data says that the path is too long (#2150)", "[app][long-path]") {
    app::Options person;
    person.data_dir = content::to_utf8(test::long_folder(test::unique_root("openmoo2-places-page")));
    const std::string end = person.data_dir.substr(person.data_dir.size() - 20);
    const LongPathsAssumedOff off;
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        INFO("german: " << german);
        person.presentation = app::Presentation::modern;
        const auto text = app::no_data_screen_text(person, language);
        REQUIRE(text.has_value());
        CHECK(says(*text, german ? "zu lang" : "too long"));
        CHECK_FALSE(says(*text, german ? "keine Spieldaten" : "no game data in"));
        CHECK(says(*text, end.c_str()));
        CHECK(120 + static_cast<int>(render::plain_wrap(*text, 560, 2).size()) * render::kPlainLineHeight * 2 <= 400);
        // Classic keeps its sentence.
        person.presentation = app::Presentation::classic;
        const auto classic = app::no_data_screen_text(person, language);
        REQUIRE(classic.has_value());
        CHECK_FALSE(says(*classic, german ? "zu lang" : "too long"));
        CHECK(says(*classic, "--import-screen"));
    }
}

TEST_CASE("long paths: a slot of the original that cannot be opened is counted (#2150)", "[app][long-path]") {
    const fs::path root = test::unique_root("openmoo2-places-original");
    const std::size_t have = root.native().size() + 1;
    if (have >= 200) {
        SKIP("the temporary folder is too deep for this case");
    }
    // Windows lists this folder also with long paths off, and cannot open SAVE1.GAM in it.
    const fs::path deep = root / std::string(251 - have, 'a');
    fs::create_directories(root);
    fs::create_directory(test::past_the_limit(deep));
    std::ofstream(test::past_the_limit(deep / "SAVE1.GAM")) << "no save";
    const LongPathsAssumedOff off;
    app::SaveFolders folders;
    folders.original = {deep};
    auto errand = app::read_shelf(app::SavePlace::original, folders, std::make_shared<app::SaveHeads>());
    REQUIRE(errand.wait_for(std::chrono::seconds{120}));
    app::Shelf shelf;
    errand.look([&shelf](const app::Shelf& s, bool) { shelf = s; });
    CHECK(shelf.saves.empty());
    CHECK(shelf.files == 0);
    CHECK(shelf.too_long == 1);
    fs::remove_all(test::past_the_limit(root));
}

TEST_CASE("long paths: the save of every turn names the longer file it writes first (#2150)", "[app][long-path]") {
    const fs::path root = test::unique_root("openmoo2-places-turn");
    const std::size_t have = root.native().size() + 1;
    if (have >= 200) {
        SKIP("the temporary folder is too deep for this case");
    }
    const fs::path dir = root / std::string(239 - have, 'a');  // AUTOSAVE.omsave.tmp fits, AUTOSAVE0 does not
    fs::create_directories(dir);
    const LongPathsAssumedOff off;
    app::Session session;
    session.turn_save_dir = dir;
    CHECK(says(app::turn_not_saved_text(session), "the path of the file AUTOSAVE0."));
}

TEST_CASE("long paths: a copy that can never be made is not called impossible now (#2150)", "[app][long-path]") {
    const fs::path root = test::unique_root("openmoo2-places-copy");
    const std::size_t have = root.native().size() + 1;
    if (have >= 200) {
        SKIP("the temporary folder is too deep for this case");
    }
    const fs::path dir = root / std::string(238 - have, 'a');  // SAVE3.omsave.tmp fits, its backup does not
    fs::create_directories(dir);
    const LongPathsAssumedOff off;
    app::Session session;
    session.save_dir = dir;
    session.own_files->in_the_way = {.why = app::InTheWay::Why::no_copy, .file = dir / "SAVE3.omsave"};
    for (const std::string& text : {app::slot_not_saved_text(session, 3), app::kept_question(session, 3)}) {
        CHECK(says(text, "too long"));
        CHECK_FALSE(says(text, "now"));
    }
    session.language = Language::german;
    CHECK(says(app::kept_question(session, 3), "zu lang"));
    CHECK_FALSE(says(app::kept_question(session, 3), "gerade"));
}

TEST_CASE("long paths: a save is not called damaged for its companion's path, at --load (#2150)", "[app][long-path]") {
    const fs::path root = test::unique_root("openmoo2-places-load");
    const std::size_t have = root.native().size() + 1;
    if (have >= 200) {
        SKIP("the temporary folder is too deep for this case");
    }
    fs::create_directories(root);
    const fs::path file = root / (std::string(255 - have - 4, 'a') + ".GAM");  // its companion has 264 letters
    std::ofstream(file) << "a save";
    std::ofstream(test::past_the_limit(save::sidecar_path(file))) << "its companion";
    const LongPathsAssumedOff off;
    app::Options options;
    options.load = content::to_utf8(file);
    app::Session session;
    const auto map = app::open_galaxy_map(options, session);
    REQUIRE_FALSE(map.has_value());
    CHECK(says(map.error(), "The path of the companion file of aaa"));
    CHECK_FALSE(says(map.error(), "damaged"));
    fs::remove_all(test::past_the_limit(root));
}

TEST_CASE("long paths: what quick load says about a companion's path (#2150)", "[app][long-path][classic]") {
    app::Session session;
    session.game_mode = save::SidecarMode::classic;
    session.program_mode = save::SidecarMode::modern;  // an original game in the Remake: its quick save is a .GAM
    const auto code = save::SaveErrorCode::path_too_long;
    CHECK(says(app::refused_load_text(session, "QUICKSAVE.GAM", code),
               "The path of the companion file of QUICKSAVE.GAM is too long"));
    CHECK(app::refused_load_text(session, "QUICKSAVE.GAM", save::SaveErrorCode::newer_program).empty());
    session.program_mode = save::SidecarMode::classic;  // keeps its sentence
    CHECK(app::refused_load_text(session, "QUICKSAVE.GAM", code).empty());
}

TEST_CASE("long paths: the question at Continue names the companion's path (#2150)", "[app][long-path]") {
    app::Session session;
    app::ContinueGame found;
    found.instead_of.emplace();
    found.instead_of->file = "SAVE10.GAM";
    found.instead_of->trouble = app::SaveTrouble::too_long;
    found.slot.file = "CLOSED.omsave";
    const std::string english = app::older_game_question(session, found);
    CHECK(says(english, "The path of the companion file of SAVE10.GAM is too long"));
    CHECK_FALSE(says(english, "damaged"));
    session.language = Language::german;
    CHECK(says(app::older_game_question(session, found), "Der Pfad der Begleitdatei von SAVE10.GAM ist zu lang"));
}

}  // namespace
}  // namespace openmoo2
