// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The check says nothing about a campaign that is right: our samples, the tutorial and every ready-made story of the
// editor. A warning for a right campaign is worse than none, so every new warning has to pass here.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/story.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

// What openmoo2-tool campaign check says: the warnings of the files and what the trial of the script finds.
void says_nothing(campaign::PackageFiles files) {
    const auto package = campaign::open_package(std::move(files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    CHECK(campaign::sentences_of((*package)->warnings).empty());
    CHECK(campaign::sentences_of(campaign::try_script(**package).problems).empty());
}

}  // namespace

TEST_CASE("campaign check: our samples and the tutorial get no warning", "[campaign][editor][authors]") {
    const fs::path root{OPENMOO2_SOURCE_DIR};
    std::vector<fs::path> folders{root / "data" / "campaigns" / "tutorial"};
    for (const auto& entry : fs::directory_iterator(root / "docs" / "design" / "campaign-format")) {
        // "example" shows the whole format, also parts that the game does not play yet: it is no campaign to start.
        if (entry.is_directory() && entry.path().filename() != "example") {
            folders.push_back(entry.path());
        }
    }
    CHECK(folders.size() > 6);
    for (const fs::path& folder : folders) {
        INFO(folder.filename().string());
        auto files = campaign::read_folder(folder);
        REQUIRE(files);
        // Far from the limits that only a file made to cost work reaches (#2519).
        const auto package = campaign::open_package(*files);
        REQUIRE(package);
        CHECK(campaign::answer_conditions((*package)->campaign).together * 100 < campaign::kMaxAllAnswerConditions);
        says_nothing(std::move(*files));
    }
}

TEST_CASE("campaign check: the ready-made stories of the editor get no warning", "[campaign][editor][authors]") {
    std::string language;
    const NewMap new_map = [&language](Card card) -> Expected<Document, Words> {
        Plan plan{.language = language, .race = 5, .seed = 7};
        plan.title = plan.begin = plan.end = "A name";
        plan.rivals.push_back({.id = "rival", .race = 10});
        const GalaxyFacts facts = test::made_up_galaxy(plan);
        plan.fingerprint = facts.fingerprint;
        const auto task = new_task(card, plan, facts, false);
        if (!task) {
            return Unexpected<Words>{Words{"no goal for this card", "kein Ziel für diese Karte"}};
        }
        plan.tasks.push_back(*task);
        return new_document(plan);
    };
    for (const char* chosen : {"en", "de"}) {
        language = chosen;
        for (std::size_t s = 0; s < kStories; ++s) {
            INFO(language << ", story " << s);
            auto first = new_map(Card::hold);
            REQUIRE(first.has_value());
            const Chart chart = read_chart(*first);
            const auto map = std::ranges::find(chart.stations, StationKind::map, &ChartStation::kind);
            REQUIRE(map != chart.stations.end());
            const std::string id = map->id;
            const auto made = make_story(std::move(*first), static_cast<Story>(s), id, new_map);
            REQUIRE(made.has_value());
            says_nothing(made->files());
        }
    }
}

// The first script of the pages for authors with the text it shows, in both languages.
TEST_CASE("campaign check: the script of the pages with its text gets no warning", "[campaign][editor][authors]") {
    const fs::path docs = fs::path{OPENMOO2_SOURCE_DIR} / "docs";
    std::ifstream in(docs / "modding" / "scripts.md", std::ios::binary);
    std::string page{std::istreambuf_iterator<char>(in), {}};
    std::erase(page, '\r');
    const std::size_t from = page.find("```lua\n");
    REQUIRE(from != std::string::npos);
    auto files = campaign::read_folder(docs / "design" / "campaign-format" / "two-roads");
    REQUIRE(files);
    for (auto& [name, text] : files->files) {
        if (name == "campaign.json") {
            text.insert(text.find("\"start\""), "\"script\": \"script/main.lua\",\n  ");
        } else if (name.starts_with("text/")) {
            text.insert(text.find('{') + 1, "\n  \"story.help\": \"Help.\",");
        }
    }
    files->files.emplace_back("script/main.lua", page.substr(from + 7, page.find("\n```", from) - from - 7));
    std::ranges::sort(files->files);
    says_nothing(std::move(*files));
}
