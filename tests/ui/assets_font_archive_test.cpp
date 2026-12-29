// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which font archive the assets use: the data's language decides (issue #220), as it does for the names of the support
// ships (#2423); synthetic folders, no game data.
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <string>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_language.hpp"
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

// The original's words for the records of these ships are not in the list of the technologies (0x56484); each language
// has them in another place of its data. The words here are made up.
TEST_CASE("assets: the names of new support ships come from the place of the data's language (#2423)", "[ui][assets]") {
    const auto numbered = [](std::size_t count, const std::string& mark) {
        std::string all;
        for (std::size_t k = 0; k < count; ++k) {
            all += mark + std::to_string(k) + '\0';
        }
        return all;
    };
    const auto write = [](const std::filesystem::path& file, const formats::Bytes& bytes) {
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    struct Case {
        DataLanguage language;
        std::string colony, outpost, transport;
    };
    // Lists of 400 texts: "t<number>" the technologies, there with a soft hyphen in the long word, "e" and "h" the
    // rest.
    const std::vector<Case> cases{{DataLanguage::english, "t124", "t192\x08long", "t272"},
                                  {DataLanguage::german, "t124", "t192", "t272"},
                                  {DataLanguage::french, "e230", "h311", "t272"},
                                  {DataLanguage::spanish, "t124", "h353", "t272"},
                                  {DataLanguage::italian, "t124", "t192\x08long", "t272"}};
    std::string list = numbered(400, "t");
    list.insert(list.find("t192") + 4, "\x08long");
    const auto tech = test::make_lbx(std::vector<formats::Bytes>(6, test::bytes_of(list + '\0')));
    for (const Case& c : cases) {
        CAPTURE(static_cast<int>(c.language));
        const auto dir = test::unique_root("ship-names-" + std::to_string(static_cast<int>(c.language)));
        std::filesystem::create_directories(dir);
        const content::LanguageFiles& own = content::language_files(c.language);
        const auto table = [&](const std::string& mark) {
            const std::string text = numbered(400, mark);
            return test::make_lbx({test::make_table(1, static_cast<std::uint16_t>(text.size() + 1), text)});
        };
        write(dir / std::string{own.e_strings}, table("e"));
        write(dir / std::string{own.h_strings}, table("h"));
        write(dir / "TECHNAME.LBX", tech);
        content::DataFiles files(dir);
        ui::Assets assets(files);
        REQUIRE(assets.language() == static_cast<unsigned>(c.language));
        const auto names = assets.support_ship_names();
        REQUIRE(names.has_value());
        CHECK(names->colony == c.colony);
        CHECK(names->outpost == c.outpost);
        CHECK(names->transport == c.transport);
    }
}
