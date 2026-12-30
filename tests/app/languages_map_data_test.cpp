// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A game in every language of the data (#2504): the texts of an edition's other languages are older and shorter, and
// the map asked for one that is not in them. Needs MOO2_LBX_DIR with an edition of several languages.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>

#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE("languages: every one of the data opens a map, a save and the next turn (needs MOO2_LBX_DIR)",
          "[app][language][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto languages = content::DataFiles(content::from_utf8(dir)).languages();
    REQUIRE_FALSE(languages.empty());
    languages.push_back(DataLanguage::automatic);  // as the copy or, when it does not say, the computer has it
    for (const DataLanguage language : languages) {
        INFO(data_language_word(language).code);
        const fs::path root = test::unique_root("languages-map");
        std::error_code ec;
        fs::remove_all(root, ec);
        {
            test::StoryProgram p{dir, root / "saves", Language::english, language};
            p.start(test::sample_campaign());
            p.read();
            REQUIRE(p.top() == "galaxy-map");
            INFO("played in " << data_language_word(p.session.files->language()).code);
            REQUIRE((language == DataLanguage::automatic || p.session.files->language() == language));
            const std::string error = app::end_turn(p.session);
            INFO(error);
            REQUIRE(error.empty());
            REQUIRE(app::save_to_slot(p.session, 1, "one").empty());
            // The words that came late: the last setting of the game menu (391), the research box of the map (392) and
            // the facts of a planet (393 to 396).
            const auto h = p.session.assets->h_strings();
            REQUIRE(h.has_value());
            for (std::size_t n = 391; n <= 396; ++n) {
                CAPTURE(n);
                const auto word = (*h)->at(n);
                REQUIRE(word.has_value());
                CHECK_FALSE(word->empty());
            }
        }
        {
            test::StoryProgram p{dir, root / "saves", Language::english, language};
            const auto map = app::load_into_session(p.options, p.session, root / "saves" / "SAVE1.omsave");
            INFO((map ? std::string{} : map.error()));
            CHECK(map.has_value());
        }
        fs::remove_all(root, ec);
    }
}
