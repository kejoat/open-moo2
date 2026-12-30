// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A help box higher than the screen is whole in the Remake, and cut in Classic as in the original (#2481): with made-up
// pages, and with the help of every language of a copy (needs the player's data).
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>
#include <string>

#include "lettered_fonts.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/message_box.hpp"

using namespace openmoo2;

TEST_CASE("help window: the Remake shows a long box whole, Classic cuts it as the original (#2481)",
          "[ui][help][classic]") {
    const auto box = [](std::size_t lines, bool remake, ui::HelpLook look) {
        auto art = std::make_shared<ui::HelpWindowArt>();
        art->box = ui::plain_notice_box_art();
        art->fonts = test::lettered_fonts();
        art->wrap_table_lines = art->whole_on_screen = remake;
        std::string text;
        for (std::size_t k = 0; k < lines; ++k) {
            text += (k == 0 ? "" : "\n") + std::string{"word"};
        }
        for (int page = 0; page < 5; ++page) {
            art->pages.push_back({.title = "Title", .text = text});
        }
        return ui::HelpWindow(art, look).box();
    };
    for (const ui::HelpLook look : {ui::HelpLook::plain, ui::HelpLook::map}) {
        CAPTURE(static_cast<int>(look));
        for (std::size_t lines = 1; lines <= 6; ++lines) {
            CAPTURE(lines);
            const render::Rect classic = box(lines, false, look);
            const render::Rect remake = box(lines, true, look);
            const bool cut = classic.y < 0 || classic.y + classic.h > 480;
            CHECK(cut == (lines >= 5));
            CHECK((remake.h < classic.h) == cut);  // the others stay as they are
            CHECK(remake.y >= 0);
            CHECK(remake.y + remake.h <= 480);
        }
    }
}

TEST_CASE("languages: every one of the data has its help boxes whole on the screen (needs MOO2_LBX_DIR)",
          "[ui][language][help][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const DataLanguage language : content::DataFiles(dir).languages()) {
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        ui::Assets assets(files);
        for (std::size_t record = 0; record < ui::help_record_count(assets); ++record) {
            INFO("record " << record);
            const auto classic = ui::load_help_window(assets, record, false);
            const auto remake = ui::load_help_window(assets, record, true);
            REQUIRE(classic);
            REQUIRE(remake);
            for (const ui::HelpLook look : {ui::HelpLook::plain, ui::HelpLook::map}) {
                const render::Rect box = ui::HelpWindow(*remake, look).box();
                CHECK(box.y >= 0);
                CHECK(box.y + box.h <= 480);
                // Only a box that is cut in Classic gets lower.
                const render::Rect original = ui::HelpWindow(*classic, look).box();
                if (original.y >= 0 && original.y + original.h <= 480) {
                    CHECK(box.h >= original.h);
                }
            }
        }
    }
}
