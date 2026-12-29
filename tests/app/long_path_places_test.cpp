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
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/long_path.hpp"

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
        CHECK(says(app::data_folder_import_text(deep, named, Language::german), "zu lang"));
    }
}

TEST_CASE("long paths: a slot of the original that cannot be opened is counted (#2150)", "[app][long-path]") {
    if (!long_paths_usable()) {
        REQUIRE_FALSE(test::windows_has_long_paths());  // else the manifest is lost
        SKIP("long paths are switched off in this Windows");
    }
    const fs::path root = test::unique_root("openmoo2-places-original");
    const fs::path deep = test::long_folder(root);
    fs::create_directories(deep);
    std::ofstream(deep / "SAVE1.GAM") << "no save";
    const LongPathsAssumedOff off;
    app::SaveFolders folders;
    folders.original = {deep};
    auto errand = app::read_shelf(app::SavePlace::original, folders, std::make_shared<app::SaveHeads>());
    REQUIRE(errand.wait_for(std::chrono::seconds{10}));
    app::Shelf shelf;
    errand.look([&shelf](const app::Shelf& s, bool) { shelf = s; });
    CHECK(shelf.saves.empty());
    CHECK(shelf.files == 0);
    CHECK(shelf.too_long == 1);
}

}  // namespace
}  // namespace openmoo2
