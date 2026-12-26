// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A folder under the name of a file of the player (#1136): on Linux it opens like a file and fails at its first byte.
// Each reader gives an answer, none ends the program.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/app/display_store.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/settings_notice.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/sidecar.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A folder with something in it, at the place of a file.
fs::path folder_at(const fs::path& file) {
    fs::create_directories(file / "x");
    return file;
}

}  // namespace

TEST_CASE("unreadable files: a folder in the place of the settings gives a message and the defaults (#1136)",
          "[app][files][config]") {
    const fs::path dir = test::unique_root("unreadable-settings");
    const app::LoadedConfig loaded = app::load_config(folder_at(dir / "openmoo2.ini"));
    CHECK_FALSE(loaded.warnings.empty());
    CHECK(loaded.config == silent_file_config());  // he is no new player
    // The place of the window, and what the notice about the settings remembers.
    app::Options options;
    options.keep_dir = content::to_utf8(dir);
    const fs::path window = app::start_display(options).file;
    REQUIRE_FALSE(window.empty());
    folder_at(window);
    CHECK_FALSE(app::start_display(options).memory.has_value());
    const std::vector<ConfigMistake> mistakes{{.line = 1, .text = "x"}};
    CHECK(app::settings_notice_due(mistakes, folder_at(dir / "settings-notice.txt")));
}

TEST_CASE("unreadable files: a folder in the place of a rule file is named (#1136)", "[content][files]") {
    const fs::path root = test::unique_root("unreadable-rules") / "rules";
    fs::create_directories(root.parent_path());
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", root,
             fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    REQUIRE(content::load_game_rules(root).has_value());
    fs::path file;
    for (const auto& entry : fs::directory_iterator(root / "classic-1.31")) {
        if (entry.is_regular_file()) {
            file = entry.path();
            break;
        }
    }
    REQUIRE_FALSE(file.empty());
    fs::remove(file);
    folder_at(file);
    CHECK_FALSE(content::load_game_rules(root).has_value());
}

TEST_CASE("unreadable files: a folder in the place of a save or its companion file (#1136)", "[save][files]") {
    const fs::path dir = test::unique_root("unreadable-saves");
    for (const char* name : {"A.GAM", "A.omsave"}) {
        const fs::path file = folder_at(dir / name);
        CHECK_FALSE(save::load_save_with_sidecar(file).has_value());
        CHECK_FALSE(save::read_save_file(file).has_value());
        CHECK_FALSE(save::read_sidecar_file(file).has_value());
    }
}
