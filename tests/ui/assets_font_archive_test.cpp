// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which font archive the assets use: the data's language decides (issue #220), as it does for the names of the support
// ships (#2423); synthetic folders, no game data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../formats/gfx_builder.hpp"
#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../stack_depth.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/help_window.hpp"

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

// Two words of a Spanish help file have a code that the original draws nothing for (#2447). The words here are made up.
TEST_CASE("assets: the help shows no sign of ours for a code of the data", "[ui][assets][help]") {
    constexpr std::size_t kRecord = 1403, kText = 103;
    formats::Bytes table(4 + kRecord, 0);
    const auto put = [&table](std::size_t at, std::string_view words) {
        std::ranges::copy(words, table.begin() + static_cast<std::ptrdiff_t>(4 + at));
    };
    put(0, "ti\xA4tle");
    put(kText, "one\xA4two $ {");
    const auto dir = folder_with("help-codes", {"ESTRSPAN.LBX"});
    const auto archive = test::make_lbx({table});
    std::ofstream(dir / "SPA_HELP.LBX", std::ios::binary)
        .write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive.size()));
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        content::DataFiles files(dir);
        ui::Assets assets(files, classic);
        const auto record = assets.help_record(0);
        REQUIRE(record);
        CHECK(record->title == (classic ? "ti\xA4tle" : "title"));
        CHECK(record->text == (classic ? "one\xA4two $ {" : "onetwo $ {"));  // the letters of the data stay
        const auto pages = ui::load_help_pages(assets, 0);
        REQUIRE(pages);
        CHECK(pages->front().text == record->text);
        CHECK(pages->front().title == record->title);
    }
}

TEST_CASE(
    "assets: the help of every language shows nothing where the original draws nothing (#2447, needs MOO2_LBX_DIR)",
    "[ui][native][assets][help][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    std::set<std::string> seen;
    for (const DataLanguage language : {DataLanguage::english, DataLanguage::german, DataLanguage::french,
                                        DataLanguage::spanish, DataLanguage::italian}) {
        content::DataFiles files(content::from_utf8(dir));
        files.choose_language(language);
        ui::Assets remake(files, false), classic(files, true);
        const std::string archive = remake.font_archive_name();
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
        const auto shown = remake.fonts();
        REQUIRE(shown);
        constexpr std::size_t kTextFont = 2, kTitleFont = 4;
        // The codes of a text that have a picture in the Remake only.
        const auto added = [&](const std::string& text, std::size_t face) {
            return std::ranges::count_if(text, [&](char c) {
                const auto code = static_cast<std::uint8_t>(c);
                return code >= 0x20 && original->faces[face].advance[code] == 0 &&
                       (*shown)->faces[face].advance[code] != 0;
            });
        };
        const std::size_t records = ui::help_record_count(remake);
        CHECK(records > 600);
        for (std::size_t r = 0; r < records; ++r) {
            const auto record = remake.help_record(r);
            REQUIRE(record);
            INFO("record " << r);
            CHECK(added(record->title, kTitleFont) == 0);
            CHECK(added(record->text, kTextFont) == 0);
            // And nothing is left out that the original draws.
            const auto whole = classic.help_record(r);
            REQUIRE(whole);
            const auto drawn = [&](const std::string& text, std::size_t face) {
                return std::ranges::count_if(
                    text, [&](char c) { return original->faces[face].advance[static_cast<std::uint8_t>(c)] != 0; });
            };
            CHECK(drawn(record->title, kTitleFont) == drawn(whole->title, kTitleFont));
            CHECK(drawn(record->text, kTextFont) == drawn(whole->text, kTextFont));
        }
    }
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
        // A mod's names of these ships in the build list and in the queue; the records keep those of the data (#2769).
        for (const bool classic : {false, true}) {
            CAPTURE(classic);
            ui::Assets shown(files, classic);
            shown.set_own_names({.things = {{124, "Seed"}, {192, "Post"}, {272, "Bus"}}, .races = {}});
            const auto stored = shown.support_ship_names();
            REQUIRE(stored);
            ui::BuildScreenTexts texts;
            texts.support = *stored;
            texts.queued = shown.queued_ship_names();
            const auto format = std::make_shared<formats::StringTable>();
            format->strings.assign(0x200, "e");
            format->strings[0x2A] = "%s %d";
            format->strings[0x48] = "%s%d";
            texts.e = format;
            struct Ship {
                std::int16_t code;
                std::uint8_t kind;
                std::string data, own;
            };
            const std::array<Ship, 3> ships{{{sim::kQueueColonyShip, 1, c.colony, "Seed"},
                                             {sim::kQueueOutpostShip, 4, c.outpost, "Post"},
                                             {sim::kQueueTransport, 2, c.transport, "Bus"}}};
            for (std::size_t n = 0; n < ships.size(); ++n) {
                const Ship& s = ships.at(n);
                CAPTURE(s.code);
                const std::string name = classic ? s.data : s.own;
                sim::BuildScreenView view;
                view.new_ships = {{.code = s.code}};
                view.queue_ships = {{.code = -100}};
                view.queue_ships[0].design[0x11] = s.kind;
                view.ship_names = {{-100, s.data}};
                ui::BuildQueueEditor::Queue queue{};
                queue.fill(sim::kQueueEmpty);
                queue[0] = s.code;
                queue[1] = -100;
                CHECK(texts.record_name(view.new_ships[0]) == s.data);
                CHECK(texts.queue_name(view, queue, 0) == name);
                CHECK(texts.queue_name(view, queue, 1) == name);
                if (!classic) {
                    CHECK(texts.item_name(view, s.code) == name);
                }
                // With a number the name reads the same before and after OK, however long the own one is.
                view.numbered_ships = true;
                view.ship_numbers[0] = 3;
                const std::string recorded = s.data + (s.data.size() + 2 <= 14 ? " 3" : "");
                view.ship_names = {{-100, recorded}};
                const std::string with_number = name + recorded.substr(s.data.size());
                CHECK(texts.queue_name(view, queue, 0) == with_number);
                CHECK(texts.queue_name(view, queue, 1) == with_number);
                // The word of another language's data, which only begins like ours.
                view.ship_names = {{-100, s.data + "er"}};
                CHECK(texts.queue_name(view, queue, 1) == (classic ? s.data + "er" : name));
                // A ship that is being refitted is an old one.
                view.queue_ships[0].refit = true;
                view.ship_names = {{-100, recorded}};
                CHECK(texts.item_name(view, -100) == recorded);
            }
        }
    }
}
