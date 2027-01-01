// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Slips of an author that the checks have to name before somebody plays the campaign: a map one of the races cannot
// win, numbers the game does not have, a value twice, a name that is cut. A game that was saved with one of them still
// opens.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/start.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::small_files;
using openmoo2::test::with;

namespace {

constexpr std::string_view kPlayer = "\"player\": { \"race\": 3, \"banner\": 2 },";
constexpr std::string_view kTwoRaces = "\"player\": { \"race\": [3, 5], \"banner\": 2 },";
constexpr std::string_view kOwns = "{ \"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }";
constexpr std::string_view kTreasury = "{ \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }";
constexpr std::string_view kMessage = "{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }";
constexpr std::string_view kEnglishOnly = "[\"en\"]";
constexpr std::string_view kBoth = "[\"en\", \"de\"]";

using Changes = std::initializer_list<std::pair<std::string_view, std::string_view>>;

std::string changed(Changes all, std::string out = small_campaign()) {
    for (const auto& [from, to] : all) {
        out = with(std::move(out), from, to);
    }
    return out;
}
// The small campaign without stars of its own, for two races.
std::string for_two(Changes all) {
    return changed(all, changed({{"\"seed\": 7", "\"seed\": \"random\""},
                                 {"\"places\": [{ \"id\": \"gate\", \"star\": 3 }],\n", ""},
                                 {"\"failures\": [{ \"id\": \"gate_lost\", \"when\": { \"is\": \"owns_star\", \"who\": "
                                  "\"rival\", \"place\": \"gate\" }, \"hold_turns\": 2 }],\n",
                                  ""},
                                 {kPlayer, kTwoRaces}}));
}
bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// What the checks say of a file: a mistake with this sentence, and only a warning when a saved game brings it.
void says(const std::string& json, std::string_view english, std::string_view german) {
    const ReadResult r = read_campaign(json);
    const std::string en = sentences_of(r.problems), de = sentences_of(r.problems, true);
    INFO(en << "\n" << de);
    CHECK_FALSE(r.campaign.has_value());
    CHECK(contains(en, english));
    CHECK(contains(de, german));
    const ReadResult saved = read_campaign(json, "campaign.json", FilesFrom::save);
    INFO(sentences_of(saved.problems));
    CHECK(saved.campaign.has_value());
}
void opens(const std::string& json) {
    const ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    CHECK(r.campaign.has_value());
}
// Everything that is told about the files of a campaign that opens.
std::string warnings_of(const PackageFiles& files) {
    const auto package = open_package(files);
    if (!package) {
        INFO(sentences_of(package.error()));
        REQUIRE(package.has_value());
    }
    return sentences_of((*package)->warnings);
}

}  // namespace

TEST_CASE("campaign checks: a goal that waits for a goal of another race can never be reached", "[campaign]") {
    const auto waits = [&](std::string_view when) {
        return for_two(
            {{kOwns, when},
             {"\"id\": \"rich\",",
              "\"id\": \"rich\", \"only_if\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] },"}});
    };
    const std::string after = "{ \"is\": \"after\", \"goal\": \"rich\", \"turns\": 2 }";
    says(waits(after), "the race 3 can never reach the goal hold", "das Volk 3 kann das Ziel hold nie erreichen");
    opens(waits("{ \"any\": [" + after + ", " + std::string{kOwns} + "] }"));
    opens(waits("{ \"not\": " + after + " }"));
    // The last look before the first turn, when every answer is given.
    ReadResult r = read_campaign(waits(after), "campaign.json", FilesFrom::save);
    REQUIRE(r.campaign);
    Choices choices = first_choices(*r.campaign);
    choices.set(StartOption::race, 3);
    CHECK(lost_map(settled(*r.campaign, choices, Level::normal), Level::normal) == "first");
    choices.set(StartOption::race, 5);
    CHECK(lost_map(settled(*r.campaign, choices, Level::normal), Level::normal).empty());
}
