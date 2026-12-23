// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which font archive the assets use: the data's language decides (issue #220); synthetic folders, no game data.
#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "../test_tmp.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;

namespace {

// A data folder holding empty files of these names.
std::filesystem::path folder_with(const std::string& name, std::initializer_list<const char*> files) {
    const auto dir = test::unique_root(name);
    std::filesystem::create_directories(dir);
    for (const char* f : files) {
        std::ofstream(dir / f) << "x";
    }
    return dir;
}

}  // namespace

TEST_CASE("assets: German data take the German font archive, English data FONTS.LBX", "[ui][assets]") {
    content::DataFiles german(folder_with("font-de", {"ESTRGERM.LBX", "FONTS.LBX", "FONTSG.LBX", "FONTSF.LBX"}));
    ui::Assets de(german);
    CHECK(de.font_archive_name() == "FONTSG.LBX");
    content::DataFiles english(folder_with("font-en", {"FONTS.LBX", "FONTSG.LBX"}));
    ui::Assets en(english);
    CHECK(en.font_archive_name() == "FONTS.LBX");  // a language file alone does not make the data German
}

TEST_CASE("assets: the other languages and a missing language font file", "[ui][assets]") {
    content::DataFiles french(folder_with("font-fr", {"ESTRFREN.LBX", "FONTS.LBX", "FONTSF.LBX"}));
    CHECK(ui::Assets(french).font_archive_name() == "FONTSF.LBX");
    content::DataFiles italian(folder_with("font-it", {"ESTRITAL.LBX", "FONTS.LBX", "FONTSI.LBX"}));
    CHECK(ui::Assets(italian).font_archive_name() == "FONTSI.LBX");
    content::DataFiles spanish(folder_with("font-es", {"ESTRSPAN.LBX", "FONTS.LBX", "FONTSS.LBX"}));
    CHECK(ui::Assets(spanish).font_archive_name() == "FONTSS.LBX");
    content::DataFiles bare(folder_with("font-xx", {"ESTRGERM.LBX", "FONTS.LBX"}));
    CHECK(ui::Assets(bare).font_archive_name() == "FONTS.LBX");  // no FONTSG.LBX: fall back
}
