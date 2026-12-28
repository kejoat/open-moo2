// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program ends hard while the result of a map, the story behind it or a choice is shown (#2017): CONTINUE goes on
// behind the end of the map and not before it. Needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE(
    "campaign crash: at the result, in the story and at the choice the ended map stays ended (needs MOO2_LBX_DIR)",
    "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    enum class Ends { result, story, choice };
    const auto package = test::sample_campaign();
    for (const Language language : {Language::english, Language::german}) {
        for (const Ends ends : {Ends::result, Ends::story, Ends::choice}) {
            INFO((language == Language::german ? "de " : "en ") << static_cast<int>(ends));
            const std::string defeat = language == Language::german ? "Niederlage: " : "Defeat: ";
            const fs::path saves = test::unique_root("campaign-crash") / "saves";
            {
                test::StoryProgram p{dir, saves, language};
                p.start(package);
                p.read();
                REQUIRE(p.top() == "galaxy-map");
                REQUIRE(app::write_auto_save(p.session).empty());  // before the turn that ends the map
                test::make_older(saves / "SAVE10.omsave", std::chrono::minutes{2});
                p.end_map("lost");  // the defeat leads on: first a story, then the choice
                REQUIRE(p.top() == "titled-box");
                while (ends != Ends::result && p.box().starts_with(defeat)) {  // it may have several pages
                    p.read(1);
                }
                if (ends == Ends::choice) {
                    p.read();
                    REQUIRE(p.top() == "choice-box");
                }
            }  // the crash
            test::StoryProgram p{dir, saves, language};
            p.go_on();
            CHECK(p.top() != "galaxy-map");
            // What was read is not told twice, what was not is.
            const bool result = p.box().starts_with(defeat);
            CHECK(result == (ends == Ends::result));
            p.read();
            CHECK(p.top() == "choice-box");
            if (p.top() == "choice-box") {
                p.choose(2);
                p.read();
                REQUIRE(p.session.campaign);
                CHECK(p.session.campaign->run.station == "storm");
                CHECK(p.session.campaign->run.results.size() == 1);
                CHECK(p.session.campaign->run.variables[0] == 1);  // the story in between has changed it
            }
            fs::remove_all(saves.parent_path());
        }
    }
}
