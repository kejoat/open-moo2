// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// `openmoo2-tool campaign format` (#1498).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::vector<std::string> args) {
    const std::vector<std::string_view> v(args.begin(), args.end());
    std::ostringstream out, err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}
bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}
}  // namespace

TEST_CASE("campaign format: tidy once, the same the second time, mistakes with their lines", "[cli][editor]") {
    const fs::path folder = test::unique_root("campaign-tool") / "small";
    fs::create_directories(folder / "text");
    const auto write = [&](const campaign::PackageFiles& files) {
        for (const auto& [name, text] : files.files) {
            std::ofstream(folder / name, std::ios::binary) << text;
        }
    };
    write(test::small_files(test::with(test::small_campaign(), "\"star\": 3", "\"star\": 999")));
    const std::string name = folder.generic_string();

    const auto before = campaign::read_folder(folder);
    REQUIRE(before);
    const Run check = run({"campaign", "format", name, "--check"});
    CHECK(check.code == 1);
    CHECK(has(check.err, "text/en.json, campaign.json"));
    CHECK(campaign::read_folder(folder)->files == before->files);

    const Run first = run({"campaign", "format", name + "/campaign.json"});
    CHECK(first.code == 0);
    CHECK(has(first.out, "changed: 2"));
    CHECK(has(first.out, "mistake: campaign.json, line "));
    CHECK(has(first.out, "999 does not fit here (star)"));
    const auto tidy = campaign::read_folder(folder);
    REQUIRE(tidy);
    CHECK(tidy->files != before->files);

    const Run second = run({"--json", "campaign", "format", name});
    CHECK(second.code == 0);
    CHECK(has(second.out, "\"changed\": []"));
    CHECK(has(second.out, "\"place\": \"campaign.json: nodes[0].places[0].star\""));
    CHECK(campaign::read_folder(folder)->files == tidy->files);
    CHECK(run({"campaign", "format", name, "--check"}).code == 0);

    // Only the two files are there: no copy, no leftovers.
    std::size_t entries = 0;
    for (const auto& e : fs::recursive_directory_iterator(folder)) {
        entries += e.is_regular_file() ? std::size_t{1} : std::size_t{0};
    }
    CHECK(entries == 2);
}

TEST_CASE("campaign format: what is no campaign is not touched", "[cli][editor]") {
    const fs::path folder = test::unique_root("campaign-tool") / "none";
    fs::create_directories(folder);
    const std::string name = folder.generic_string();
    CHECK(run({"campaign", "format"}).code == 2);
    CHECK(run({"campaign", "format", name + "/other.json"}).code == 2);
    CHECK(run({"campaign", "format", name}).code == 1);
    for (const char* text : {"{ \"a\":1 }", "{ broken", "\"x\""}) {
        std::ofstream(folder / "campaign.json", std::ios::binary | std::ios::trunc) << text;
        const Run r = run({"--json", "campaign", "format", name});
        INFO(text << " " << r.out);
        CHECK(r.code == 1);
        CHECK(has(r.out, "bad-campaign"));
        std::ifstream in(folder / "campaign.json", std::ios::binary);
        std::ostringstream now;
        now << in.rdbuf();
        CHECK(now.str() == text);
    }
}

TEST_CASE("campaign format: --check names the mistakes, too, and writes nothing (#1748)", "[cli][editor]") {
    const fs::path folder = test::unique_root("campaign-tool") / "untidy";
    fs::create_directories(folder / "text");
    for (const auto& [name, text] :
         test::small_files(test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"heaven\"")).files) {
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    const auto before = campaign::read_folder(folder);
    const Run r = run({"campaign", "format", folder.generic_string(), "--check"});
    INFO(r.err);
    CHECK(r.code == 1);
    CHECK(has(r.err, "not in the layout of this command"));
    CHECK(has(r.err, "mistake: campaign.json, line 18, station first: The way leads to \"heaven\""));
    CHECK(campaign::read_folder(folder)->files == before->files);
}

TEST_CASE("campaign check: playable or every mistake, in both languages, and nothing is written (#1748)", "[cli]") {
    const fs::path folder = test::unique_root("campaign-tool") / "checked";
    fs::create_directories(folder / "text");
    const auto write = [&](const campaign::PackageFiles& files) {
        for (const auto& [name, text] : files.files) {
            std::ofstream(folder / name, std::ios::binary | std::ios::trunc) << text;
        }
    };
    const std::string name = folder.generic_string();
    CHECK(run({"campaign", "check"}).code == 2);
    CHECK(run({"campaign", "check", name, "--language", "fr"}).code == 2);
    const Run nothing = run({"campaign", "check", name});
    CHECK(nothing.code == 1);
    CHECK(has(nothing.err, "campaign.json.txt?"));
    const Run nichts = run({"campaign", "check", name, "--language", "de"});
    CHECK(nichts.code == 1);
    CHECK(has(nichts.err, "In diesem Ordner gibt es kein campaign.json."));
    CHECK_FALSE(has(nichts.err, "there is"));
    std::ofstream(folder / "campaign.json", std::ios::binary) << std::string(std::size_t{1024} * 1024 + 1, ' ');
    const Run large = run({"campaign", "check", name, "--language", "de"});
    CHECK(large.code == 1);
    INFO(large.err);
    CHECK_FALSE(has(large.err, "bytes"));
    fs::remove(folder / "campaign.json");
    write(test::small_files());
    const auto before = campaign::read_folder(folder);
    const Run good = run({"campaign", "check", name});
    INFO(good.out << good.err);
    CHECK(good.code == 0);
    CHECK(has(good.out, "warning: text/de.json: There are no texts in the language de at all."));
    CHECK(has(good.out, "The campaign can be played."));
    const Run german = run({"campaign", "check", name + "/campaign.json", "--language", "de"});
    CHECK(german.code == 0);
    CHECK(has(german.out, "Hinweis: text/de.json: In der Sprache de gibt es noch gar keine Texte."));
    CHECK(has(german.out, "Die Kampagne ist spielbar."));
    const Run json = run({"--json", "campaign", "check", name});
    CHECK(has(json.out, "\"id\": \"test.small\""));
    CHECK(campaign::read_folder(folder)->files == before->files);

    write(test::small_files(test::with(test::small_campaign(), "\"count\": 3", "\"cuont\": 3")));
    const Run bad = run({"campaign", "check", name});
    CHECK(bad.code == 1);
    CHECK(has(bad.err,
              "mistake: campaign.json, line 13, station first: the condition \"owns_systems\" does not know "
              "\"cuont\"; do you mean \"count\"?"));
    CHECK(has(run({"campaign", "check", name, "--language", "de"}).err, "Fehler: campaign.json, Zeile 13"));
}

TEST_CASE("campaign check: the script is tried, its mistakes are told with file and line (#159)", "[cli][script]") {
    const fs::path folder = test::unique_root("campaign-tool") / "scripted";
    fs::create_directories(folder / "text");
    fs::create_directories(folder / "script");
    const std::string name = folder.generic_string();
    const auto write = [&](const std::string& script) {
        std::ofstream(folder / "campaign.json", std::ios::binary)
            << test::with(test::small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": [");
        std::ofstream(folder / "text" / "en.json", std::ios::binary) << test::small_texts();
        std::ofstream(folder / "script" / "main.lua", std::ios::binary | std::ios::trunc) << script;
    };
    write("on('turn_end', function()\n  act.message('hello')\nend)");
    const Run good = run({"campaign", "check", name});
    INFO(good.out << good.err);
    CHECK(good.code == 0);
    CHECK(has(good.out, "listens to turn_end."));
    CHECK(has(good.out, "6 calls"));
    CHECK(has(run({"campaign", "check", name, "--language", "de"}).out, "hört auf turn_end."));
    CHECK(has(run({"--json", "campaign", "check", name}).out, "\"events\": [\"turn_end\"], \"trials\": 6"));

    write("on('turn_end', function()\n  act.message('helo')\n  act.show_goal('hold')\nend)");
    const Run bad = run({"campaign", "check", name});
    CHECK(bad.code == 1);
    CHECK(has(bad.err, "mistake: script/main.lua, line 2, station first: there is no text helo in text/en.json"));
    CHECK(has(run({"campaign", "check", name, "--language", "de"}).err,
              "Fehler: script/main.lua, Zeile 2, Station first: in text/en.json gibt es keinen Text helo"));

    // A call that the game would stop is no playable campaign.
    write("on('turn_end', function() table.create(2^31 - 1, 2^31 - 1) end)");
    const Run heavy = run({"campaign", "check", name});
    INFO(heavy.out);
    CHECK(heavy.code == 1);
    CHECK(has(heavy.err, "more than 2000000 instructions"));

    // It lies at a wrong place: said, and where it belongs.
    fs::rename(folder / "script" / "main.lua", folder / "main.lua");
    const Run lost = run({"campaign", "check", name});
    CHECK(lost.code == 1);
    CHECK(has(lost.err, "script/main.lua: campaign.json names it, but the file is missing"));
    CHECK(has(lost.err, "warning: main.lua: The file main.lua is not used."));
}

TEST_CASE("campaign pack: a folder becomes one file that check and info read (#465)", "[cli]") {
    const fs::path root = test::unique_root("campaign-pack"), folder = root / "mine", file = root / "mine.omcampaign";
    fs::create_directories(folder / "text");
    const auto write = [&](const std::string& name, const std::string& text) {
        std::ofstream(folder / name, std::ios::binary | std::ios::trunc) << text;
    };
    for (const auto& [name, text] : test::small_files().files) {
        write(name, text);
    }
    write("readme.txt", "Have fun.");
    write("notes.odt", "mine alone");
    const std::string from = folder.generic_string(), to = file.generic_string();
    CHECK(run({"campaign", "pack", from}).code == 2);
    CHECK(run({"campaign", "pack", from, (root / "mine.zip").generic_string()}).code == 2);
    const Run packed = run({"--json", "campaign", "pack", from, to});
    INFO(packed.out << packed.err);
    REQUIRE(packed.code == 0);
    CHECK(has(packed.out, "\"files\": \"3\""));
    const auto read_back = campaign::read_files(file);
    REQUIRE(read_back.has_value());
    CHECK(read_back->files == campaign::read_folder(folder)->files);
    CHECK(has(packed.out, read_back->file_sha256));
    CHECK(has(run({"campaign", "pack", from, to, "--force"}).out, "not packed: notes.odt"));

    // The same folder gives the same file; an existing one stays without --force.
    const Run there = run({"campaign", "pack", from, to});
    CHECK(there.code == 1);
    CHECK(has(there.err, "exists already"));
    CHECK(campaign::read_files(file)->file_sha256 == read_back->file_sha256);

    const Run check = run({"campaign", "check", to});
    INFO(check.out << check.err);
    CHECK(check.code == 0);
    CHECK(has(check.out, "The campaign can be played."));
    const Run info = run({"--json", "campaign", "info", to});
    CHECK(info.code == 0);
    for (const std::string& part :
         {std::string{"\"id\": \"test.small\""}, std::string{"\"title\": \"Small\""}, std::string{"\"maps\": 1"},
          std::string{"\"authors\": [\"A\"]"}, "\"file_sha256\": \"" + read_back->file_sha256 + "\""}) {
        INFO(info.out);
        CHECK(has(info.out, part));
    }
    CHECK(has(run({"campaign", "info", from}).out, "A folder, which may change at any time"));
    CHECK(has(run({"campaign", "info", from, "--language", "de"}).out, "Ein Ordner"));

    // One with a mistake is not packed, and a file that is no campaign says so.
    write("campaign.json", test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"heaven\""));
    const Run broken = run({"campaign", "pack", from, (root / "broken.omcampaign").generic_string()});
    CHECK(broken.code == 1);
    CHECK(has(broken.err, "heaven"));
    CHECK_FALSE(fs::exists(root / "broken.omcampaign"));
    std::ofstream(root / "page.omcampaign", std::ios::binary) << "<html>";
    for (const char* action : {"check", "info"}) {
        const Run page = run({"campaign", action, (root / "page.omcampaign").generic_string()});
        CHECK(page.code == 1);
        CHECK(has(page.err, "cannot be read"));
        const Run nothing = run({"campaign", action, (root / "nothing.omcampaign").generic_string()});
        CHECK(nothing.code == 1);
        CHECK(has(nothing.err, "no such file or folder"));
    }
}

TEST_CASE("campaign numbers: the kinds are listed without game data, the names need it (#1750)", "[cli]") {
    const Run kinds = run({"campaign", "numbers"});
    CHECK(kinds.code == 0);
    CHECK(has(kinds.out, "technology     0 to 211"));
    CHECK(has(run({"--json", "campaign", "numbers"}).out, "\"kind\": \"race\", \"lowest\": 0, \"highest\": 12"));
    CHECK(run({"campaign", "numbers", "spells"}).code == 2);
    const fs::path empty = test::unique_root("campaign-tool") / "no-data";
    fs::create_directories(empty);
    const Run none = run({"campaign", "numbers", "race", "--data-dir", empty.generic_string()});
    CHECK(none.code == 3);
    CHECK(has(none.err, "import run"));
}

TEST_CASE("campaign stars: the numbers of the stars of a saved game (#1750)", "[cli]") {
    CHECK(run({"campaign", "stars"}).code == 2);
    const fs::path folder = test::unique_root("campaign-tool") / "stars";
    fs::create_directories(folder);
    CHECK(run({"campaign", "stars", (folder / "none.gam").generic_string()}).code == 1);
    auto game = save::parse_save(test::loadable_galaxy_save_bytes(7), "s.gam");
    REQUIRE(game.has_value());
    REQUIRE(game->star_count > 2);
    game->header.header_u32_0 = save::kFormatVersion;
    game->header.colony_slot_high_water = 10;
    game->stars[1].name = "Needle Eye";
    const fs::path file = folder / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *game).has_value());
    const Run all = run({"campaign", "stars", file.generic_string()});
    INFO(all.out << all.err);
    CHECK(all.code == 0);
    CHECK(has(all.out, "stars: " + std::to_string(game->star_count)));
    CHECK(has(all.out, "   1  Needle Eye"));
    const Run one = run({"--json", "campaign", "stars", file.generic_string(), "--find", "needle"});
    CHECK(has(one.out, "\"stars\": [{\"number\": 1, \"name\": \"Needle Eye\""));
}

TEST_CASE("campaign numbers: every kind has its names in the player's data (#1750)", "[cli][data][campaign-numbers]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const auto& [kind, count] :
         {std::pair{"race", 13}, std::pair{"technology", 212}, std::pair{"building", 48}, std::pair{"leader", 67},
          std::pair{"hull", 6}, std::pair{"weapon", 39}, std::pair{"special", 38}, std::pair{"armour", 6},
          std::pair{"shield", 6}, std::pair{"computer", 6}, std::pair{"drive", 7}}) {
        const Run r = run({"campaign", "numbers", kind, "--data-dir", data});
        INFO(kind);  // never the names themselves
        CHECK(r.code == 0);
        CHECK(has(r.out, "names: " + std::to_string(count)));
    }
}
