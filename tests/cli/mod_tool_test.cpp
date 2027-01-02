// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tool for the authors of mods (#158): check, pack, rules. Only our own example and made-up mods.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../formats/wav_builder.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/core/json.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

const std::string kRules = (fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
const std::string kExample = (fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards").string();

// Exit code and output of one call, in this process, with the tables of the sources.
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::initializer_list<std::string_view> args) {
    std::vector<std::string_view> v(args);
    v.insert(v.end(), {"--rules", kRules});
    std::ostringstream out, err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}
bool has(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}
std::string bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST_CASE("mod tool: check says what a mod changes", "[cli][mods]") {
    const Run plain = run({"mod", "check", kExample});
    CHECK(plain.code == 0);
    CHECK(has(plain.out, "id: example.busy-yards"));
    CHECK(has(plain.out, "economy.building_cost.7: 45 instead of 60"));
    const Run json = run({"--json", "mod", "check", kExample});
    CHECK(json.code == 0);
    CHECK(has(json.out, "{\"name\": \"design.hull.2.0\", \"value\": 300, \"before\": 250}"));
    CHECK(has(json.out, "\"warnings\": []"));
    CHECK(run({"mod", "check", "no-such-file.ommod"}).code == 1);
    CHECK(run({"mod", "check"}).code == 2);
}

TEST_CASE("mod tool: a folder becomes one file, always the same, and a bad one does not", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-tool");
    fs::create_directories(root);
    const std::string one = (root / "one.ommod").string(), two = (root / "two.ommod").string();
    CHECK(run({"mod", "pack", kExample, one}).code == 0);
    CHECK(run({"mod", "pack", kExample, two}).code == 0);
    CHECK_FALSE(bytes(one).empty());
    CHECK(bytes(one) == bytes(two));
    CHECK(run({"mod", "check", one}).code == 0);
    CHECK_FALSE(has(run({"mod", "check", one}).out, "takes only files"));
    // The game does not take it under this name, so the tool says it (#1659).
    fs::copy_file(one, root / "one.ommod.zip");
    const Run zipped = run({"mod", "check", (root / "one.ommod.zip").string()});
    CHECK(zipped.code == 0);
    CHECK(has(zipped.out, "note: in its folder mods the game takes only files whose name ends in .ommod"));
    CHECK(run({"mod", "pack", kExample, one}).code == 1);  // it is there already
    CHECK(run({"mod", "pack", kExample, one, "--force"}).code == 0);
    CHECK(run({"mod", "pack", one, two}).code == 2);
    CHECK(run({"mod", "pack", kExample, (root / "one.zip").string()}).code == 2);
    // Two mistakes: both are told, and there is no file.
    const fs::path bad = root / "bad";
    fs::copy(kExample, bad, fs::copy_options::recursive);
    std::ofstream(bad / "rules" / "yards.json")
        << "{\"set\": {\n\"economy.building_cost.7\": -1,\n\"council.nothing\": 1}}";
    const Run failed = run({"mod", "pack", bad.string(), (root / "bad.ommod").string()});
    CHECK(failed.code == 1);
    CHECK(has(failed.err, "rules/yards.json, line 2"));
    CHECK(has(failed.err, "rules/yards.json, line 3: there is no rule"));
    CHECK_FALSE(fs::exists(root / "bad.ommod"));
    fs::remove_all(root);
}

TEST_CASE("mod tool: rules lists every number with its limits", "[cli][mods]") {
    const Run some = run({"mod", "rules", "economy.building"});
    CHECK(some.code == 0);
    CHECK(has(some.out, "economy.building_cost (0 to 30000)"));
    CHECK_FALSE(has(some.out, "council.interval"));
    CHECK(has(run({"mod", "rules", "combat.fighter_shots"}).out,
              "combat.fighter_shots (1 to 20; combat.fighter_shots.0 must be 1)"));
    const Run all = run({"--json", "mod", "rules"});
    CHECK(all.code == 0);
    CHECK(has(all.out, "{\"name\": \"council.interval\", \"rows\": 1, \"columns\": 1, "));
    CHECK(run({"mod", "rules", "nothing"}).code == 1);
}

namespace {

// An author's folder with one table file of his, called `rules`.
fs::path made_folder(const fs::path& root, const std::string& rules, const std::string& text,
                     const std::string& head = {}) {
    fs::create_directories(root / "rules");
    fs::create_directories(root / "text");
    std::ofstream(root / "mod.json") << R"({"format": "openmoo2-mod", "format_version": "1.0", "package": {
"id": "test.made", "version": "1.0.0", "title": "title", "authors": [{"name": "Test"}], "licence": "CC0-1.0",
"languages": ["en"], "default_language": "en")"
                                     << head << "}}";
    std::ofstream(root / "text" / "en.json") << R"({"title": "Made"})";
    std::ofstream(root / "rules" / rules) << text;
    return root;
}

}  // namespace

// The commands of the two guides for a first mod, as they stand there.
TEST_CASE("mod tool: the commands of the first guide work one after the other", "[cli][mods][docs]") {
    for (const char* page : {"getting-started.md", "getting-started.de.md"}) {
        INFO(page);
        const fs::path root = test::unique_root("openmoo2-mod-guide");
        fs::create_directories(root);
        const std::string one = (root / (std::string(page) + ".ommod")).string();  // a file for each guide
        std::istringstream lines(bytes(fs::path(OPENMOO2_SOURCE_DIR) / "docs" / "modding" / page));
        int packs = 0;
        for (std::string line; std::getline(lines, line);) {
            if (line.starts_with("openmoo2 ") && has(line, "--mod ")) {
                CHECK(has(line, "--modern"));  // a settings file that says Classic refuses --mod
            }
            if (line.starts_with("openmoo2-tool mod pack ")) {
                INFO(line);
                ++packs;
                const Run r = has(line, "--force") ? run({"mod", "pack", kExample, one, "--force"})
                                                   : run({"mod", "pack", kExample, one});
                CHECK(r.code == 0);  // the second one finds the file of the first
            }
        }
        CHECK(packs == 2);
    }
}

TEST_CASE("mod tool: check prints the mods whose place a mod takes (#2957)", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-places");
    made_folder(root, "none.json", R"({"set": {}})");
    std::ofstream(root / "mod.json") << R"({"format": "openmoo2-mod", "format_version": "1.0", "package": {
"id": "test.made", "version": "1.0.0", "title": "title", "authors": [{"name": "Test"}], "licence": "CC0-1.0",
"languages": ["en"], "default_language": "en"}, "replaces": ["test.old", "test.older"]})";
    const Run check = run({"mod", "check", root.string()});
    CHECK(check.code == 0);
    CHECK(has(check.out, "takes the place of test.old\n"));
    CHECK(has(check.out, "takes the place of test.older\n"));
    CHECK_FALSE(has(check.out, "changes nothing"));  // it does: others no longer count beside it
    CHECK(has(run({"--json", "mod", "check", root.string()}).out, R"("replaces": ["test.old", "test.older"])"));
    CHECK(has(run({"--json", "mod", "check", kExample}).out, R"("replaces": [])"));
    fs::remove_all(root);
}

TEST_CASE("mod tool: a file with a wrong name in the folder is told (#1659)", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-names");
    const std::string folder =
        made_folder(root / "mod", "council.json.txt", R"({"set": {"council.interval": 10}})").string();
    fs::create_directories(root / "mod" / "Rule");
    const Run check = run({"mod", "check", folder});
    CHECK(check.code == 0);
    CHECK(has(check.out, "note: rules/council.json.txt is left out"));
    CHECK(has(check.out, "note: Rule/ is left out"));
    CHECK(has(check.out, "note: this mod changes nothing"));
    CHECK(has(run({"--json", "mod", "check", folder}).out, R"("left_out": ["Rule/", "rules/council.json.txt"])"));
    const Run pack = run({"mod", "pack", folder, (root / "a.ommod").string()});
    CHECK(pack.code == 0);
    CHECK(has(pack.out, "note: rules/council.json.txt is left out"));
    CHECK(has(pack.out, "note: this mod changes nothing"));
    // Beside a mistake, too.
    made_folder(root / "mod", "other.json", R"({"set": {"council.nothing": 10}})");
    const Run failed = run({"mod", "check", folder});
    CHECK(failed.code == 1);
    CHECK(has(failed.err, "there is no rule"));
    CHECK(has(failed.err, "note: rules/council.json.txt is left out"));
    CHECK_FALSE(has(run({"mod", "check", kExample}).out, "changes nothing"));
    fs::remove_all(root);
}

TEST_CASE("mod tool: numbers that do not go together are told with the author's line (#1658)", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-pairs");
    const std::string numbers = "{\"set\": {\n\"council.interval\": 10,\n\"combat.weapons.2.3\": 30000}}";
    const std::string alone = made_folder(root / "alone", "weapons.json", numbers).string();
    const Run check = run({"mod", "check", alone});
    CHECK(check.code == 1);
    CHECK(has(check.err, "  rules/weapons.json, line 3: these numbers do not go together: 'combat.weapons.2.3': "));
    CHECK(has(check.err, "'combat.weapons.2.4'"));
    CHECK_FALSE(has(check.err, "combat.rules"));
    // One that needs another mod may be right together with it: only a note (#1666).
    const std::string needy = made_folder(root / "needy", "weapons.json", numbers,
                                          R"(, "needs_mods": [{"id": "test.other", "version": "1.0.0"}])")
                                  .string();
    const Run note = run({"mod", "check", needy});
    CHECK(note.code == 0);
    CHECK(has(note.out, "note: rules/weapons.json, line 3: these numbers do not go together"));
    CHECK(has(note.out, "(without the mods it needs)"));
    CHECK(run({"mod", "pack", needy, (root / "needy.ommod").string()}).code == 0);
    fs::remove_all(root);
}

TEST_CASE("mod tool: files with the mark of some Windows editors in front are read (#1661)", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-mark");
    made_folder(root, "council.json", R"({"set": {"council.interval": 10}})");
    for (const char* name : {"mod.json", "text/en.json", "rules/council.json"}) {
        const std::string text = bytes(root / name);
        std::ofstream(root / name, std::ios::binary) << "\xEF\xBB\xBF" << text;
    }
    const Run check = run({"mod", "check", root.string()});
    CHECK(check.code == 0);
    CHECK(has(check.out, "council.interval: 10 instead of"));
    CHECK(has(check.out, "title: Made"));
    fs::remove_all(root);
}

TEST_CASE("mod tool: check lists the own names of a mod (#2490)", "[cli][mods][names]") {
    const fs::path root = test::unique_root("openmoo2-mod-names");
    const std::string folder = made_folder(root / "mod", "a.json", R"({"set": {}})").string();
    fs::create_directories(root / "mod" / "names");
    const auto write = [&root](const std::string& text) {
        std::ofstream(root / "mod" / "names" / "en.json", std::ios::binary) << text;
    };
    write(R"({"hull:1": "Barge", "hull:2": "Lighter"})");
    const Run check = run({"mod", "check", folder});
    CHECK(check.code == 0);
    CHECK(has(check.out, "names: 2"));
    CHECK(has(check.out, "hull:1 (en): Barge"));
    CHECK_FALSE(has(check.out, "changes nothing"));
    CHECK(has(run({"--json", "mod", "check", folder}).out,
              R"("names": [{"thing": "hull:1", "language": "en", "name": "Barge"}, )"));
    write(R"({"hull:9": "Barge"})");
    const Run bad = run({"mod", "check", folder});
    CHECK(bad.code == 1);
    CHECK(has(bad.err, "names/en.json, line 1: there is no \"hull:9\", only hull:0 to hull:5"));
    fs::remove_all(root);
}

// A panel has a smaller limit than a page: an author must not read its 100,000 against the 500,000 of the page.
TEST_CASE("mod tool: check names the limit of a panel beside that of the page (#2846)", "[cli][mods][script]") {
    const auto said = [](const std::string& more, const std::string& window, bool as_json) {
        test::ModFiles files = test::mod_files("test.panels", "", more);
        std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
        files.emplace_back("script/main.lua", "on('turn_end', function() end)");
        files.emplace_back("script/window.lua", window);
        const fs::path root = test::unique_root("openmoo2-mod-tool-panels");
        test::write_mod(root / "panels.ommod", files);
        const std::string file = (root / "panels.ommod").string();
        const Run made = as_json ? run({"--json", "mod", "check", file}) : run({"mod", "check", file});
        INFO(made.err);
        CHECK(made.code == 0);
        return made.out;
    };
    const std::string page = "on('page', function() page.text('title') end)\n";
    const std::string panel = "on('panel', function() page.text('title') for i = 1, 100000 do end end)\n";
    const std::string both = said(R"("panels": ["map"])", page + panel, false);
    INFO(both);
    CHECK(both.find(" of 500000 instructions to fill its page\n") != std::string::npos);
    CHECK(both.find(" of 150000 instructions to fill a panel\n") != std::string::npos);
    REQUIRE(both.find("at most 10") != std::string::npos);
    CHECK(both.rfind("at most 10") > both.find("to fill its page"));  // the work of the panel stands in its line alone
    const std::string json = said(R"("panels": ["map"])", page + panel, true);
    INFO(json);
    CHECK(json.find("\"panel_instructions\": 10") != std::string::npos);
    CHECK(said("", page, false).find("to fill a panel") == std::string::npos);
    CHECK(said("", page, true).find("\"panel_instructions\": 0}") != std::string::npos);
}

TEST_CASE("mod tool: the sounds of a mod, and the names there are (#1883)", "[cli][mods][own]") {
    const fs::path root = test::unique_root("openmoo2-mod-sounds");
    const std::string folder = made_folder(root / "mod", "a.json", R"({"set": {}})").string();
    const auto write = [&](const std::string& name, const test::Tone& tone) {
        const auto bytes = test::wav(tone);
        fs::create_directories((root / "mod" / name).parent_path());
        std::ofstream(root / "mod" / name, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    write("sounds/click.wav", {.rate = 44100, .channels = 2});
    write("sounds/clik.wav", {});
    const Run check = run({"mod", "check", folder});
    CHECK(check.code == 0);
    CHECK(has(check.out,
              "sounds/click.wav: a click on a line, a star, a switch (0.50 s, 44100 Hz, stereo, 16 bit, WAV)"));
    CHECK(has(check.out, "note: sounds/clik.wav: the game has no sound of this name"));
    CHECK_FALSE(has(check.out, "changes nothing"));
    CHECK(has(run({"--json", "mod", "check", folder}).out,
              R"("seconds": 0.50, "rate": 44100, "channels": 2, "bits": 16)"));
    CHECK(run({"mod", "pack", folder, (root / "a.ommod").string()}).code == 0);
    CHECK(run({"mod", "check", (root / "a.ommod").string()}).code == 0);
    write("music/map-1.wav", {.rate = 96000, .seconds = 1.0});
    const Run bad = run({"mod", "check", folder});
    CHECK(bad.code == 1);
    CHECK(has(bad.err, "music/map-1.wav: the file has another form (16 bit, 1 channels, 96000 Hz)"));
    fs::remove_all(root);
    std::ostringstream out, err;
    const std::vector<std::string_view> list{"mod", "sounds"};
    CHECK(cli::Tool{}.run(list, out, err) == 0);
    CHECK(has(out.str(), "music/battle-1.wav"));
    CHECK(has(out.str(), "sounds/click.wav"));
}

TEST_CASE("mod tool: own rule tables beyond a limit are taken as the game takes them (#2157)", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-own");
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(kRules, root / "rules", fs::copy_options::recursive);
    std::size_t changed = 0;
    for (const auto& entry : fs::recursive_directory_iterator(root / "rules")) {
        if (!entry.is_regular_file() || entry.path().filename() != "leaders.rules") {
            continue;
        }
        std::string text = bytes(entry.path());
        const std::string key = "value leaders.max_per_kind ";
        const std::size_t at = text.find(key);
        REQUIRE(at != std::string::npos);
        const std::size_t number = at + key.size();
        text.replace(number, text.find_first_not_of("0123456789", number) - number, "9");
        std::ofstream(entry.path(), std::ios::binary) << text;
        ++changed;
    }
    REQUIRE(changed == 1);
    const std::string own = (root / "rules").string();
    const auto with_own = [&own](std::initializer_list<std::string_view> args) {
        std::vector<std::string_view> v(args);
        v.insert(v.end(), {"--rules", own});
        std::ostringstream out, err;
        const int code = cli::Tool{}.run(v, out, err);
        return Run{code, out.str(), err.str()};
    };
    const Run check = with_own({"mod", "check", kExample});
    INFO(check.err);
    CHECK(check.code == 0);
    CHECK(has(check.out, "note: your rule tables: "));
    CHECK(has(check.out, "leaders.max_per_kind"));
    CHECK(with_own({"mod", "rules", "leaders."}).code == 0);
    CHECK(with_own({"mod", "pack", kExample, (root / "one.ommod").string()}).code == 0);
    // The mod's own number beyond the limit is still refused.
    const std::string folder =
        made_folder(root / "mod", "leaders.json", R"({"set": {"leaders.max_per_kind": 9}})").string();
    const Run beyond = with_own({"mod", "check", folder});
    CHECK(beyond.code == 1);
    CHECK(has(beyond.err, "leaders.max_per_kind"));
    // A mod that puts a research branch there twice is told just that.
    const std::string doubled =
        made_folder(root / "twice", "research.json", R"({"set": {"research.column_order.1": 4}})").string();
    const Run twice = with_own({"mod", "check", doubled});
    CHECK(twice.code == 1);
    CHECK(has(twice.err, "branch 4 stands twice"));
    CHECK_FALSE(has(twice.err, "whole number from"));
    // A branch that stands twice in the player's own tables is said, as the game says it.
    for (const auto& entry : fs::recursive_directory_iterator(root / "rules")) {
        if (entry.is_regular_file() && entry.path().filename() == "research.rules") {
            std::string text = bytes(entry.path());
            const std::string row = "4 2 6 8 7 1 3 5";
            const std::size_t at = text.find(row);
            REQUIRE(at != std::string::npos);
            text.replace(at, row.size(), "4 4 6 8 7 1 3 5");
            std::ofstream(entry.path(), std::ios::binary) << text;
        }
    }
    const Run own_twice = with_own({"mod", "check", kExample});
    CHECK(own_twice.code == 0);
    CHECK(has(own_twice.out, "branch 4 stands twice, the game shows branch"));
    fs::remove_all(root);
}

TEST_CASE("mod tool: the switches a mod sets, and those there are (#2942)", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-switches");
    const fs::path folder =
        made_folder(root / "made", "switches.json",
                    R"({"switches": {"opt.galaxy.no_wormholes": true, "fix.ui.score_icons": false}})");
    const Run plain = run({"mod", "check", folder.string()});
    CHECK(plain.code == 0);
    CHECK(has(plain.out, "opt.galaxy.no_wormholes: on instead of off (No wormholes)"));
    CHECK(has(plain.out, "fix.ui.score_icons: off instead of on"));
    CHECK_FALSE(has(plain.out, "changes nothing"));
    const Run json = run({"--json", "mod", "check", folder.string()});
    CHECK(has(json.out, R"({"name": "opt.galaxy.no_wormholes", "value": true, "before": false})"));
    // What an author would not expect is told, and is no mistake: a repair every network game needs, two settings of
    // which one makes the other idle, and a whole setting back to the original.
    std::ofstream(folder / "rules" / "switches.json")
        << R"({"switches": {"fix.turn.order_of_people": false, "opt.galaxy.no_space_monsters": true,
"opt.galaxy.more_space_monsters": true, "opt.galaxy.shape_16_9": false}})";
    const Run notes = run({"mod", "check", folder.string()});
    CHECK(notes.code == 0);
    CHECK(has(notes.out, "every network game needs \"fix.turn.order_of_people\""));
    CHECK(has(notes.out, "\"opt.galaxy.more_space_monsters\" does nothing beside"));
    CHECK(has(notes.out, "opt.galaxy.shape_16_9: off instead of off (Galaxy for 16:9): the whole setting"));
    CHECK_FALSE(has(plain.out, "the whole setting"));
    CHECK_FALSE(has(plain.out, "network game"));
    std::ofstream(folder / "rules" / "switches.json") << "{\"switches\": {\n\"opt.galaxy.no_hole\": true}}";
    const Run bad = run({"mod", "check", folder.string()});
    CHECK(bad.code == 1);
    CHECK(has(bad.err, "rules/switches.json, line 2: there is no switch \"opt.galaxy.no_hole\""));
    std::ostringstream out, err;
    CHECK(cli::Tool{}.run(std::vector<std::string_view>{"mod", "switches", "opt.galaxy."}, out, err) == 0);
    CHECK(has(out.str(), "opt.galaxy.no_wormholes: off (No wormholes)"));
    CHECK(has(out.str(), "not together with"));
    CHECK_FALSE(has(out.str(), "opt.galaxy.wide:"));
    CHECK(cli::Tool{}.run(std::vector<std::string_view>{"mod", "switches", "nothing"}, out, err) == 1);
    fs::remove_all(root);
}

// A still picture of an author's own copy as a file, painted over, checked and packed (#2945).
TEST_CASE("mod tool: pictures are written out of the author's copy and checked against it", "[cli][mods][pictures]") {
    const fs::path root = test::unique_root("openmoo2-mod-tool-pictures");
    const fs::path data = test::make_galaxy_data("openmoo2-mod-tool-data");
    std::vector<formats::Bytes> fonts{test::make_galaxy_font_entry()};
    fonts.resize(14, test::make_palette_entry());
    test::write_galaxy_file(data / "FONTS.LBX", test::make_lbx(fonts));
    const std::string copy = data.string(), mod = (root / "mod").string(), out = (root / "mod" / "pictures").string();
    const auto call = [](std::vector<std::string_view> v) {
        std::ostringstream text, err;
        const int code = cli::Tool{}.run(v, text, err);
        return Run{code, text.str(), err.str()};
    };
    const Run told = call({"mod", "picture", "buffer0", "148", "--data-dir", copy});
    INFO(told.err);
    CHECK(told.code == 0);
    CHECK(has(told.out, "pictures/buffer0/148.png"));
    CHECK(has(told.out, "7 x 7"));
    CHECK_FALSE(fs::exists(out));
    CHECK(call({"mod", "picture", "BUFFER0.LBX", "148", "--data-dir", copy, "--out", out, "--colours"}).code == 0);
    CHECK(fs::exists(root / "mod" / "pictures" / "buffer0" / "148.png"));
    CHECK(bytes(root / "mod" / "pictures" / "buffer0" / "148.gpl").starts_with("GIMP Palette\n"));
    CHECK(call({"mod", "picture", "buffer0", "148", "--data-dir", copy, "--out", out}).code == 1);  // it is there
    CHECK(call({"mod", "picture", "buffer0", "148", "--data-dir", copy, "--out", out, "--force"}).code == 0);
    CHECK(has(call({"mod", "picture", "buffer0", "9999", "--data-dir", copy}).err, "has no picture 9999"));
    CHECK(has(call({"mod", "picture", "nothing", "1", "--data-dir", copy}).err, "has no archive NOTHING.LBX"));
    CHECK(call({"mod", "picture", "buffer0", "148", "--data-dir", copy, "--out", copy}).code == 1);
    CHECK(call({"mod", "picture", "buffer0", "x"}).code == 2);
    CHECK(call({"mod", "picture", "buffer0", "148", "--colours"}).code == 2);

    // What the tool has written fits as it is.
    for (const auto& [name, text] : test::mod_files("test.painted", "")) {
        fs::create_directories((root / "mod" / name).parent_path());
        std::ofstream(root / "mod" / name, std::ios::binary) << text;
    }
    const Run good = run({"mod", "check", mod, "--data-dir", copy});
    INFO(good.err);
    CHECK(good.code == 0);
    CHECK(has(good.out, "pictures/buffer0/148.png: 7 x 7"));
    CHECK_FALSE(has(good.out, "were not checked"));
    CHECK(has(
        run({"--json", "mod", "check", mod, "--data-dir", copy}).out,
        R"("pictures": [{"file": "pictures/buffer0/148.png", "archive": "BUFFER0.LBX", "number": 148, "width": 7, "height": 7, "fits": true}])"));
    const Run packed = run({"mod", "pack", mod, (root / "one.ommod").string(), "--data-dir", copy});
    CHECK(packed.code == 0);
    CHECK_FALSE(has(packed.out, ".png"));
    // What the game will leave out is told by pack, too, and not only by check.
    fs::copy_file(root / "mod" / "pictures" / "buffer0" / "148.png",
                  root / "mod" / "pictures" / "buffer0" / "148-1.png");
    const Run noted = run({"mod", "pack", mod, (root / "two.ommod").string(), "--data-dir", copy});
    CHECK(noted.code == 0);
    CHECK(has(noted.out, "note: pictures/buffer0/148-1.png: "));
    fs::remove(root / "mod" / "pictures" / "buffer0" / "148-1.png");
    // The same file for a smaller picture.
    fs::copy_file(root / "mod" / "pictures" / "buffer0" / "148.png", root / "mod" / "pictures" / "buffer0" / "149.png");
    const Run wrong = run({"mod", "check", mod, "--data-dir", copy});
    CHECK(wrong.code == 1);
    CHECK(has(wrong.err, "pictures/buffer0/149.png: the picture has 7 x 7 dots, the one it replaces has 5 x 5"));
    CHECK(run({"mod", "check", mod, "--data-dir", (root / "no-copy").string()}).code == 1);
    fs::remove_all(root);
    fs::remove_all(data);
}

// The lists that the pieces of 0.174.0 brought, side by side in one answer: it must still be read as JSON.
TEST_CASE("mod tool: one mod with numbers, a switch, a picture and a script (#2942 to #2951)", "[cli][mods][script]") {
    const fs::path root = test::unique_root("openmoo2-mod-tool-all");
    const fs::path data = test::make_galaxy_data("openmoo2-mod-tool-all-data");
    std::vector<formats::Bytes> fonts{test::make_galaxy_font_entry()};
    fonts.resize(14, test::make_palette_entry());
    test::write_galaxy_file(data / "FONTS.LBX", test::make_lbx(fonts));
    const std::string copy = data.string(), mod = (root / "mod").string();
    test::ModFiles files = test::mod_files("test.all", R"("economy.building_food.21": 5, "design.rack_shots.1": 11)");
    files.emplace_back("rules/switches.json", R"({"switches": {"opt.galaxy.no_wormholes": true}})");
    files.emplace_back("script/main.lua",
                       "on('turn_end', function() for s = 1, game.stars() do game.star(s, 'colonies') end end)");
    for (const auto& [name, text] : files) {
        fs::create_directories((root / "mod" / name).parent_path());
        std::ofstream(root / "mod" / name, std::ios::binary) << text;
    }
    const std::string pictures = (root / "mod" / "pictures").string();
    std::ostringstream out, err;
    REQUIRE(cli::Tool{}.run(std::vector<std::string_view>{"mod", "picture", "buffer0", "148", "--data-dir", copy,
                                                          "--out", pictures},
                            out, err) == 0);
    const Run all = run({"--json", "mod", "check", mod, "--data-dir", copy});
    INFO(all.err);
    REQUIRE(all.code == 0);
    for (const std::string_view part :
         {R"({"name": "design.rack_shots.1", "value": 11, "before": 5})",
          R"({"name": "economy.building_food.21", "value": 5, "before": 2})",
          R"("switches": [{"name": "opt.galaxy.no_wormholes", "value": true, "before": false}])",
          R"("pictures": [{"file": "pictures/buffer0/148.png")", R"("fits": true)", R"("all_tried": true)",
          R"("warnings": [])"}) {
        INFO(part);
        CHECK(has(all.out, part));
    }
    const JsonParseResult read = parse_json(all.out);
    INFO(read.error);
    CHECK(read.value.has_value());
    // And as one file, without a note.
    const Run pack = run({"mod", "pack", mod, (root / "all.ommod").string(), "--data-dir", copy});
    CHECK(pack.code == 0);
    CHECK_FALSE(has(pack.out, "note: "));
    fs::remove_all(root);
    fs::remove_all(data);
}
