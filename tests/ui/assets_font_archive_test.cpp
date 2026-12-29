// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which font archive the assets use: the data's language decides (issue #220); synthetic folders, no game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <set>
#include <string>
#include <thread>

#include "../formats/gfx_builder.hpp"
#include "../formats/lbx_builder.hpp"
#include "../stack_depth.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/render/text.hpp"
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

// Loading a game reads the fonts deep in its calls. The debug build of Windows held nine copies of them at once and ran
// out of its 1 MiB (#2149).
TEST_CASE("assets: reading the fonts leaves the stack its room (#2149)", "[ui][assets]") {
    const auto dir = folder_with("font-stack", {"ESTRGERM.LBX"});
    const auto archive = test::make_lbx({test::make_font_entry()});
    for (const char* name : {"FONTS.LBX", "FONTSG.LBX"}) {
        std::ofstream(dir / name, std::ios::binary)
            .write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive.size()));
    }
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::size_t used = 0;
        bool read = false;
        std::thread([&] {
            content::DataFiles files(dir);
            ui::Assets assets(files, classic);
            read = assets.fonts().has_value();
            used = test::stack_used();
        }).join();
        CHECK(read);
        INFO("used " << used / 1024 << " KiB");
        CHECK(used < 256U * 1024U);  // 0 where the stack is not measured
    }
}

// Classic looks as the original: whatever its font file draws or leaves blank stays, in every language the data have.
TEST_CASE("assets: Classic keeps every picture of the original's fonts (#2149, needs MOO2_LBX_DIR)",
          "[ui][native][assets][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    std::set<std::string> seen;
    for (const DataLanguage language : {DataLanguage::english, DataLanguage::german, DataLanguage::french,
                                        DataLanguage::spanish, DataLanguage::italian}) {
        content::DataFiles files(content::from_utf8(dir));
        files.choose_language(language);
        ui::Assets classic(files, true);
        const std::string archive = classic.font_archive_name();
        if (!seen.insert(archive).second) {
            continue;  // the data do not have this language
        }
        INFO(archive);
        const auto bytes = files.entry(archive, 0);
        REQUIRE(bytes);
        const auto file = formats::parse_font_file(*bytes, archive);
        REQUIRE(file);
        const auto original = render::make_font_set(*file, archive);
        REQUIRE(original);
        const auto shown = classic.fonts();
        REQUIRE(shown);
        const auto same = [](const render::GlyphPixel& a, const render::GlyphPixel& b) {
            return a.x == b.x && a.y == b.y && a.slot == b.slot;
        };
        int other = 0, pictures = 0;
        for (std::size_t f = 0; f < original->faces.size(); ++f) {
            const render::FontFace &was = original->faces[f], &is = (*shown)->faces[f];
            for (std::size_t code = 0; code < was.advance.size(); ++code) {
                if (was.advance[code] == 0) {
                    continue;  // the original draws nothing there
                }
                ++pictures;
                other += is.advance[code] != was.advance[code] ||
                                 !std::ranges::equal(is.glyphs[code], was.glyphs[code], same)
                             ? 1
                             : 0;
            }
        }
        CHECK(pictures > 800);
        CHECK(other == 0);
    }
}
