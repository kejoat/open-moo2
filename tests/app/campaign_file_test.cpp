// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign as one file in the program (#465): which files of the folder count, what --campaign says about a bad one,
// and, with the player's data, the list, a start, a save and going on.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The files as one file on the disk; gives its number.
std::string pack(const fs::path& path, const campaign::PackageFiles& files) {
    std::vector<formats::ZipFile> entries;
    for (const auto& [name, text] : files.files) {
        entries.push_back({.name = name, .bytes = bytes_of(text)});
    }
    const std::vector<std::uint8_t> bytes = formats::write_stored_zip(entries);
    fs::create_directories(path.parent_path());
    REQUIRE_FALSE(replace_file(path, bytes).has_value());
    return sha256_hex(std::span<const std::uint8_t>{bytes});
}

}  // namespace

TEST_CASE("campaign file: the folder of the campaigns has files and folders, by name (#465)", "[app][campaign]") {
    const fs::path all = test::unique_root("campaign-file-list") / "campaigns";
    (void)pack(all / "b.omcampaign", test::small_files());
    (void)pack(all / "C.OMCAMPAIGN", test::small_files());
    (void)pack(all / "d.zip", test::small_files());  // C5 will tell its sender; it is no campaign by its name
    (void)pack(all / ".omcampaign", test::small_files());
    fs::create_directories(all / "a" / "text");
    std::ofstream(all / "a" / "campaign.json") << "{}";
    std::vector<std::string> names;
    for (const fs::path& path : app::campaigns_in(all)) {
        names.push_back(content::to_utf8(path.filename()));
    }
    std::ranges::sort(names);
    CHECK(names == std::vector<std::string>{"C.OMCAMPAIGN", "a", "b.omcampaign"});
}

TEST_CASE("campaign file: --campaign says what is wrong with a file, in the language of the game (#465)",
          "[app][campaign]") {
    const fs::path root = test::unique_root("campaign-file-start");
    fs::create_directories(root);
    std::ofstream(root / "page.omcampaign", std::ios::binary) << "<html>not found</html>";
    app::Options options;
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    options.campaign = content::to_utf8(root / "page.omcampaign");
    const auto page = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(page);
    INFO(page.error());
    CHECK(page.error().find("the archive cannot be read") != std::string::npos);
    CHECK(page.error().find("folder") == std::string::npos);
    session.language = Language::german;
    (void)pack(root / "broken.omcampaign",
               test::small_files(test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"heaven\"")));
    options.campaign = content::to_utf8(root / "broken.omcampaign");
    const auto broken = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(broken);
    INFO(broken.error());
    CHECK(broken.error().find("diese Station gibt es nicht") != std::string::npos);
}

TEST_CASE("campaign file: listed, started, saved and played on without the file (#465, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-file-play");
    const fs::path file = root / "campaigns" / "three-endings.omcampaign";
    const std::string number = pack(file, test::sample_campaign()->files);
    std::ofstream(root / "campaigns" / "z-page.omcampaign", std::ios::binary) << "<html>";
    {
        test::StoryProgram p{dir, root / "saves"};
        auto list = app::open_campaign_list(p.options, p.session);
        REQUIRE(list.has_value());
        p.stack.request(ui::Transition::push(std::move(*list)));
        const auto* screen = dynamic_cast<const ui::CampaignListScreen*>(p.stack.top());
        REQUIRE(screen != nullptr);
        REQUIRE(screen->rows().size() == 2);
        const ui::CampaignRow& row = screen->rows()[0];
        CHECK(row.playable);
        CHECK(row.title == "Three endings");
        CHECK(row.check == number);
        CHECK_FALSE(screen->rows()[1].playable);
        CHECK(screen->rows()[1].title == "z-page.omcampaign");
        CHECK(screen->rows()[1].summary.find("cannot be read") != std::string::npos);

        p.press(ui::Key::enter);  // PLAY
        p.read();
        INFO("on top: " << p.top());
        REQUIRE(p.top() == "galaxy-map");
        REQUIRE(p.session.campaign);
        CHECK(p.session.campaign->run.file_sha256 == number);
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
    }
    fs::remove(file);  // a game holds its own copy
    test::StoryProgram p{dir, root / "saves"};
    p.go_on();
    p.read();
    REQUIRE(p.top() == "galaxy-map");
    REQUIRE(p.session.campaign);
    CHECK(p.session.campaign->run.file_sha256 == number);
    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST_CASE("campaign file: its script is asked for, also by its name on the command line (#465, needs MOO2_LBX_DIR)",
          "[app][campaign][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto files = test::small_files(
        test::with(test::small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    files.files.insert(files.files.begin() + 1,
                       {std::string{campaign::kScriptFile}, "on('turn_end', function(event) end)\n"});
    REQUIRE(campaign::open_package(files).has_value());
    const fs::path root = test::unique_root("campaign-file-script");
    (void)pack(root / "s.omcampaign", files);
    fs::create_directories(root / "folder" / "text");
    fs::create_directories(root / "folder" / "script");
    for (const auto& [name, text] : files.files) {
        std::ofstream(root / "folder" / name, std::ios::binary) << text;
    }
    for (const bool packed : {true, false}) {
        CAPTURE(packed);
        test::StoryProgram p{dir, root / (packed ? "saves-file" : "saves-folder")};
        p.options.campaign = content::to_utf8(root / (packed ? "s.omcampaign" : "folder"));
        auto started = app::start_campaign_folder(p.options, p.session);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        p.stack.request(std::move(*started));
        INFO("on top: " << p.top());
        CHECK(static_cast<bool>(p.session.campaign) != packed);  // nothing has begun before the answer
    }
    std::error_code ec;
    fs::remove_all(root, ec);
}
