// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every language of a copy with several (#1565): its files can be read, and sentences and names come out whole. Needs
// the player's data; no text of them is written down here.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/leader_titles.hpp"
#include "openmoo2/ui/leaders_screen.hpp"

using namespace openmoo2;

TEST_CASE("languages: every one of the data has its texts, letters, credits and sentences (needs MOO2_LBX_DIR)",
          "[ui][language][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto languages = content::DataFiles(dir).languages();
    REQUIRE_FALSE(languages.empty());
    for (const DataLanguage language : languages) {
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        ui::Assets assets(files);
        REQUIRE(assets.language() == static_cast<unsigned>(language));
        REQUIRE(assets.fonts());
        const auto h = assets.h_strings();
        const auto e = assets.e_strings();
        const auto tech = assets.tech_names();
        REQUIRE(h);
        REQUIRE(e);
        REQUIRE(tech);
        REQUIRE(assets.r_strings());
        CHECK((*tech)->size() > 550);
        CHECK(assets.help_text(0));
        CHECK(assets.main_text(0));

        // The question before a trip of a leader holds all three facts (#1589).
        ui::LeadersTexts texts;
        texts.e = *e;
        texts.h = *h;
        texts.language = assets.language();
        const std::string question =
            format_game_text(texts.h_string(0x118),
                             std::array<FormatArg, 3>{7, std::string_view{"Somebody"}, std::string_view{"Somewhere"}});
        CHECK(question.find("Somebody") != std::string::npos);
        CHECK(question.find('7') != std::string::npos);
        CHECK(question.find("Somewhere") != std::string::npos);

        // Every title has its word before it, and the women another one than the others where the language has one.
        const auto words = [&texts](std::size_t number) { return texts.h_string(number); };
        for (int leader = 0; leader < 67; ++leader) {
            CHECK(ui::leader_title_joiner(words, leader, "Tester", texts.language).starts_with(", "));
            CHECK(ui::leader_title_joiner(words, leader, "Artist", texts.language).starts_with(", "));
        }
        // (The French and Italian texts of a German edition are older ones: they have the usual word only.)
        if (language == DataLanguage::german || language == DataLanguage::spanish) {
            CHECK(ui::leader_title_joiner(words, 10, "T", texts.language) !=
                  ui::leader_title_joiner(words, 11, "T", texts.language));
        }

        // The credits are those of the language: German has two rows more (#1594).
        const auto credits = content::load_credit_rows(files);
        REQUIRE(credits);
        CHECK(credits->size() == (language == DataLanguage::german ? 59U : 57U));
        CHECK((content::credits_archive(files) == "CREDITS.LBX") == (language == DataLanguage::english));

        // Names come out in letters: none of the signs that this language's fonts show as one is left (#1591).
        for (const std::string& name : **tech) {
            const std::string shown = render::font_text_to_utf8(name, language);
            CHECK(std::ranges::none_of(render::font_letters(language), [&shown](const render::FontLetter& letter) {
                return shown.find(letter.sign) != std::string::npos;
            }));
        }
    }
}
