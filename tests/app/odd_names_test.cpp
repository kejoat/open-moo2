// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A file whose name is no text lies in a folder the program lists (#1044): it is passed over, the others count.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Such a name, in front of an ending; on the systems where every name is bytes, bytes that are no UTF-8.
fs::path odd_name(std::string_view ending) {
#if defined(_WIN32)
    fs::path name{std::wstring{L"SAVE1-\xD800"}};
#else
    fs::path name{"SAVE1-\xFF"};
#endif
    name += ending;
    return name;
}

void write(const fs::path& file, std::string_view text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}

// Whether the file system of this computer takes the name at all.
bool made(const fs::path& file) {
    write(file, "x");
    std::error_code ec;
    return fs::exists(file, ec);
}

// A made-up save as a file.
void write_save(const fs::path& file) {
    auto save = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(save.has_value());
    save->header.header_u32_0 = save::kFormatVersion;
    save->header.colony_slot_high_water = 10;
    save->header.stardate_x10 = 35001;
    REQUIRE(save::write_original_save_file(file, *save).has_value());
}

// The whole program with a made-up game and a script, headless.
int run_program(const fs::path& dir, app::Options options, std::string_view script) {
    write_save(dir / "START.GAM");
    write(dir / "script.txt", script);
    options.headless = true;
    options.mute = true;
    options.skip_intro = true;
    options.window_size = {640, 480};
    options.presentation = app::Presentation::modern;
    options.data_dir = content::to_utf8(test::make_galaxy_data("odd-names-data"));
    options.load = content::to_utf8(dir / "START.GAM");
    options.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    options.input_script = content::to_utf8(dir / "script.txt");
    return app::run(options);
}

}  // namespace

TEST_CASE("odd names: the program starts with one in the folders of saves, campaigns and settings (#1044)",
          "[app][saves][platform]") {
    const fs::path dir = test::unique_root("odd-names-start");
    for (const char* folder : {"saves", "campaigns/first", "campaigns/second", "settings"}) {
        fs::create_directories(dir / folder);
    }
    write(dir / "campaigns" / "first" / "campaign.json", "{}");
    write(dir / "campaigns" / "second" / "campaign.json", "{}");
    write(dir / "settings" / "openmoo2.ini", "[sound]\nmusic_volume = 7\n");
    write_save(dir / "saves" / "SAVE3.GAM");
    const fs::path campaign = dir / "campaigns" / odd_name("");
    std::error_code ec;
    fs::create_directories(campaign, ec);
    if (!made(campaign / "campaign.json") || !made(dir / "campaigns" / odd_name(".txt")) ||
        !made(dir / "saves" / odd_name(".txt")) || !made(dir / "saves" / odd_name(".omsave")) ||
        !made(dir / "settings" / odd_name(".ini"))) {
        SKIP("this file system refuses such a name");
    }
    app::Options options;
    options.save_dir = content::to_utf8(dir / "saves");
    options.campaign_dir = content::to_utf8(dir / "campaigns");
    options.settings_file = content::to_utf8(dir / "settings" / "openmoo2.ini");
    options.language = GENERATE(Language::english, Language::german);
    CHECK(run_program(dir, options, "at 0 close\nat 9 key escape\n") == 0);
    CHECK(fs::exists(dir / "saves" / "SAVE10.omsave"));  // the window was closed: the game goes to slot 10

    // The other files are still there for the lists.
    app::Session session;
    session.save_dir = dir / "saves";
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    const std::vector<app::SaveList> lists = app::list_saves(session);
    const auto ready = [&lists](std::size_t slot) {
        return std::ranges::any_of(
            lists, [slot](const app::SaveList& l) { return l.slots.at(slot - 1).state == app::SlotState::ready; });
    };
    CHECK(ready(3));
    CHECK(ready(10));
    const std::vector<fs::path> found = app::campaigns_in(dir / "campaigns");
    CHECK(std::ranges::count(found, dir / "campaigns" / "first") == 1);
    CHECK(std::ranges::count(found, dir / "campaigns" / "second") == 1);
#if defined(_WIN32)
    CHECK(found.size() == 2);
    // One line in the log for the file, however often its folder is listed.
    static_cast<void>(app::campaigns_in(dir / "campaigns"));
    const std::string told = "'" + log::path_str(campaign) + "' is passed over";
    const auto lines = log::recent_lines();
    CHECK(std::ranges::count_if(
              lines, [&told](const std::string& line) { return line.find(told) != std::string::npos; }) <= 1);
#endif
}

TEST_CASE("old encoding: the program starts, and the folder with the umlaut counts (#1045)",
          "[app][config][platform]") {
    const Language language = GENERATE(Language::english, Language::german);
    const fs::path dir = test::unique_root(language == Language::german ? "old-encoding-de" : "old-encoding-en");
    fs::create_directories(dir);
    std::string folder = content::to_utf8(dir);
    std::ranges::replace(folder, '\\', '/');
    write(dir / "openmoo2.ini", "[gameplay]\nsave_dir = " + folder + "/M\xFCller\n");
    app::Options options;
    options.settings_file = content::to_utf8(dir / "openmoo2.ini");
    options.language = language;
    CHECK(run_program(dir, options, "at 5 move 1 1\n") == 0);
    const app::LoadedConfig loaded = app::load_config(dir / "openmoo2.ini");
    CHECK(app::save_folder(options, loaded.config.comfort) == path_from_text(folder + "/M\xFCller"));
}

TEST_CASE("odd names: a save folder with one is listed and written to (#1044)", "[app][saves]") {
    const fs::path dir = test::unique_root("odd-names-saves");
    fs::create_directories(dir);
    if (!made(dir / odd_name(".omsave")) || !made(dir / odd_name(".LBX.txt"))) {
        SKIP("this file system refuses such a name");
    }
    app::Session session;
    session.save_dir = dir;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    std::vector<app::SaveList> lists;
    REQUIRE_NOTHROW(lists = app::list_saves(session));
    REQUIRE_FALSE(lists.empty());
    CHECK(lists.front().empty());
    CHECK(app::save_folder_problem(dir).empty());
    CHECK_NOTHROW(log::path_str(dir / odd_name(".omsave")));
}

TEST_CASE("odd names: a campaign and a data folder with one (#1044)", "[app][campaign]") {
    const fs::path dir = test::unique_root("odd-names-campaign");
    fs::create_directories(dir / "text");
    write(dir / "campaign.json", "{}");
    write(dir / "text" / "en.json", "{}");
    if (!made(dir / "text" / odd_name(".json")) || !made(dir / odd_name(".LBX"))) {
        SKIP("this file system refuses such a name");
    }
    const auto files = campaign::read_folder(dir);
    REQUIRE(files.has_value());
    CHECK(files->files.size() == 2);
    CHECK_NOTHROW(content::DataFiles{dir});
    const auto look = [&] {
        try {
            (void)content::detect(dir, content::builtin_edition_table());
        } catch (const content::ImportError&) {  // NOLINT(bugprone-empty-catch): it is no game, and may say so
        }
    };
    CHECK_NOTHROW(look());
}
