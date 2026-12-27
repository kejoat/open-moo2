// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game and the author of a campaign (#1723), without game data: the sentences of a start that fails in the player's
// language, and folders in which the campaign lies in the wrong place.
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
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

void write(const fs::path& folder, const campaign::PackageFiles& files) {
    fs::create_directories(folder / "text");
    for (const auto& [name, text] : files.files) {
        std::ofstream(folder / name, std::ios::binary) << text;
    }
}

}  // namespace

TEST_CASE("campaign authors: a start that fails says why in the language of the game", "[app][campaign]") {
    const fs::path folder = test::unique_root("campaign-authors-start") / "mine";
    write(folder, test::small_files(test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"heaven\"")));
    app::Options options;
    options.campaign = content::to_utf8(folder);
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    session.language = Language::german;
    const auto german = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(german);
    INFO(german.error());
    CHECK(german.error().find("sie ist nicht spielbar:\ncampaign.json, Zeile ") != std::string::npos);
    CHECK(german.error().find("diese Station gibt es nicht") != std::string::npos);
    CHECK(german.error().find("line") == std::string::npos);
    session.language = Language::english;
    const auto english = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(english);
    CHECK(english.error().find("it cannot be played:\ncampaign.json, line ") != std::string::npos);
    // Only the mistakes: the missing German texts are no reason.
    CHECK(english.error().find("text/de.json") == std::string::npos);
    // The folder around the campaign says where it is.
    options.campaign = content::to_utf8(folder.parent_path());
    const auto around = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(around);
    CHECK(around.error().find("lies one folder deeper") != std::string::npos);
    CHECK(around.error().ends_with(": mine"));
}

TEST_CASE("campaign authors: a campaign in the wrong place is in the list, a stranger's folder is not",
          "[app][campaign]") {
    const fs::path all = test::unique_root("campaign-authors-list") / "campaigns";
    const campaign::PackageFiles files = test::small_files();
    write(all / "good", files);
    write(all / "unpacked" / "unpacked", files);  // one folder too deep
    write(all / "hidden", files);
    fs::rename(all / "hidden" / "campaign.json", all / "hidden" / "campaign.json.txt");
    write(all / "work" / "own", files);  // the editor's folders hold campaigns of their own
    write(all / "copies" / "own", files);
    fs::create_directories(all / "pictures");
    std::ofstream(all / "pictures" / "a.png") << "x";
    std::vector<std::string> found;
    for (const fs::path& path : app::campaigns_in(all)) {
        found.push_back(path.filename().generic_string());
    }
    CHECK(found == std::vector<std::string>{"good", "hidden", "unpacked"});
}
