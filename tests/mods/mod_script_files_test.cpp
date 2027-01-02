// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A mod whose script has several files (#2953): script/lib/NAME.lua in its file, in a game, in the save, in an older
// program, and in the trial of the tool. What use() itself does: tests/scripting/script_files_test.cpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mod_support.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "script_play.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace script_play;

namespace {

using Lib = std::vector<std::pair<std::string, std::string>>;  // NAME and text of script/lib/NAME.lua

test::ModFiles with_lib(const std::string& main, const Lib& lib, const std::string& window = {}) {
    test::ModFiles files = scripted(main);
    if (!window.empty()) {
        files.emplace_back("script/window.lua", window);
    }
    for (const auto& [name, text] : lib) {
        files.emplace_back("script/lib/" + name + ".lua", text);
    }
    return files;
}

std::shared_ptr<const mods::Mod> made(const test::ModFiles& files) {
    const mods::ReadMod read = test::read_mod(files);
    INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);
    return read.mod;
}
std::shared_ptr<const mods::Mod> made(const std::string& main, const Lib& lib, const std::string& window = {}) {
    return made(with_lib(main, lib, window));
}

std::string wrong(const std::string& main, const Lib& lib, const std::string& window = {}) {
    return mistake(test::read_mod(with_lib(main, lib, window)));
}

// What the tool says, one sentence to a line; a note begins with "note: ".
std::string tried(const std::string& main, const Lib& lib, const std::string& window = {}) {
    std::string out;
    for (const package::Problem& p : mods::try_script(*made(main, lib, window)).problems) {
        out += (out.empty() ? "" : "\n") + std::string{p.warning ? "note: " : ""} + p.sentence(Language::english);
    }
    return out;
}

}  // namespace

// ---- the file ----

TEST_CASE("mod script files: they belong to the script and to what the player allows", "[mods][script][files]") {
    const Lib lib{{"words", "return 1"}, {"debts", "return 2"}};
    const auto mod = made("local a = 1", lib);
    REQUIRE(mod->lib.size() == 2);
    CHECK(mod->lib[0].name == "debts");  // by name
    CHECK(mod->lib[0].text == "return 2");
    CHECK(mod->lib[1].name == "words");
    CHECK(mod->rule_script().bytes() == 11 + 16);
    // Each letter of each of them is another mark and another content.
    std::vector<std::string> marks{mods::script_mark(*mod), mods::script_mark(*made("local a = 1", {})),
                                   mods::script_mark(*made("local a = 1", {lib[0]})),
                                   mods::script_mark(*made("local a = 1", {{"words", "return 3"}, lib[1]})),
                                   mods::script_mark(*made("local a = 1", {{"word", "return 1"}, lib[1]}))};
    std::ranges::sort(marks);
    CHECK(std::ranges::adjacent_find(marks) == marks.end());
    CHECK(mod->content != made("local a = 1", {lib[0]})->content);
}

// What a save holds of a mod without such files is what it was before there were any, so nobody is asked again.
TEST_CASE("mod script files: a mod without them keeps its mark", "[mods][script][files][saves]") {
    const test::ModFiles files = with_lib("local a = 1", {}, "local b = 2");
    std::vector<formats::ZipFile> carried;
    for (const char* name : {"mod.json", "text/de.json", "text/en.json", "script/main.lua", "script/window.lua"}) {
        const auto at = std::ranges::find(files, name, &std::pair<std::string, std::string>::first);
        REQUIRE(at != files.end());
        carried.push_back(
            {.name = name, .bytes = {reinterpret_cast<const std::uint8_t*>(at->second.data()), at->second.size()}});
    }
    const auto mod = made(files);
    CHECK(mod->carried == formats::write_stored_zip(carried));
    CHECK(mods::script_mark(*mod) == sha256_hex(std::span<const std::uint8_t>{mod->carried}));
}

TEST_CASE("mod script files: what is wrong in the file is said with its place", "[mods][script][files][security]") {
    for (const char* name : {"a-b", "1a", "_a"}) {
        INFO(name);
        CHECK_THAT(wrong("local a = 1", {{name, "return 1"}}),
                   ContainsSubstring(std::format("script/lib/{}.lua: the name of a file for use()", name)));
    }
    CHECK_THAT(wrong("local a = 1", {{std::string(41, 'a'), "return 1"}}), ContainsSubstring("at most 40 characters"));
    CHECK_THAT(wrong("local a = 1", {{"a", "local a = 1\nlocal b = '\xE2\x80\xAE'"}}),
               ContainsSubstring("script/lib/a.lua, line 2"));
    CHECK_THAT(wrong("local a = 1", {{"a", ""}}), ContainsSubstring("script/lib/a.lua: the script is empty"));
    CHECK_THAT(wrong("local a = 1", {{"b/a", "return 1"}}), ContainsSubstring("does not belong into the package"));

    Lib many;
    for (std::size_t n = 0; n <= scripting::kMostLibFiles; ++n) {
        many.emplace_back(std::format("f{}", n), "return 1");
    }
    CHECK_THAT(wrong("local a = 1", many), ContainsSubstring("17 files in it, at most 16"));
    many.pop_back();
    CHECK(made("local a = 1", many)->lib.size() == 16);

    // Each of the two scripts has the limit together with all files.
    const std::string half(scripting::kMaxScriptBytes / 2, '\n'), more = half + "\n";
    CHECK(made(half, {{"a", half}}, half));
    CHECK_THAT(wrong(more, {{"a", half}}), ContainsSubstring("script/main.lua: it has 65537 bytes together"));
    CHECK_THAT(wrong(half, {{"a", half}}, more), ContainsSubstring("script/window.lua: it has 65537 bytes together"));
    CHECK(made(half, {}, more));  // without such files nothing is added up

    test::ModFiles alone = with_lib("x", {{"a", "return 1"}});
    std::erase_if(alone, [](const auto& f) { return f.first == "script/main.lua"; });
    for (auto& [name, text] : alone) {
        if (name == "mod.json") {
            text = scripted("x", "test.script", "").front().second;
        }
    }
    CHECK_THAT(mistake(test::read_mod(alone)),
               ContainsSubstring("script/lib/a.lua: a mod with this file needs script/main.lua, too"));
    // A broken one is a mod all the same, as with main.lua: nothing of it runs before the player has said yes.
    CHECK(made("local a = 1", {{"a", "this is no Lua"}}));
}

// ---- in a game ----

TEST_CASE("mod script files: the files count in a game and in its save", "[mods][script][files][saves]") {
    const Lib lib{{"steps", "local sums = use('sums')\nreturn function() act.add('count', sums.twice(2)) end"},
                  {"sums", "return { twice = function(n) return 2 * n end }"}};
    const auto mod = made("on('turn_end', use('steps'))", lib);
    Played whole(std::vector{mod}), cut(std::vector{mod});
    for (int n = 0; n < 4; ++n) {
        const mods::ReadScripts read = again(cut.scripts);
        REQUIRE(read.lost == 0);
        REQUIRE(read.scripts.size() == 1);
        REQUIRE(read.scripts[0].runs());
        CHECK(read.scripts[0].mod->lib.size() == 2);
        CHECK(mods::script_files(read.scripts) == mods::script_files(cut.scripts));
        cut.scripts = read.scripts;
        (void)whole.turn();
        (void)cut.turn();
    }
    CHECK_FALSE(whole.stopped());
    CHECK(whole.value("count") == 3 + 4 * 4);
    CHECK(mods::script_lines(whole.scripts) == mods::script_lines(cut.scripts));
    CHECK(same_game(whole.game, cut.game));
}

TEST_CASE("mod script files: a mistake in one of them ends the script, and Classic runs none",
          "[mods][script][files][classic]") {
    const auto mod = made(on_end("act.give_money(1, 5) use('bad')"), {{"bad", "error('x')"}});
    Played p(std::vector{mod});
    p.set_money(0, 0);
    const auto before = p.game;
    (void)mods::run_scripts(p.scripts, p.game, rules(), GameMode::classic);
    CHECK_FALSE(p.stopped());
    CHECK(same_game(p.game, before));
    CHECK(p.turn().news.size() == 1);
    CHECK(p.stopped());
    CHECK(p.money(0) == 0);
}

// An older program knows no folder script/lib: it cannot read the script of such a save, and the game goes on without.
TEST_CASE("mod script files: an older program cannot use a script with them", "[mods][script][files][saves]") {
    std::vector<package::Place> places{mods::mod_format().places.begin(), mods::mod_format().places.end()};
    REQUIRE(std::erase_if(places, [](const package::Place& p) { return p.folder == mods::kLibFolder; }) == 1);
    package::Format older = mods::mod_format();
    older.places = places;
    const auto with = made("use('a')", {{"a", "return 1"}}), without = made("local a = 1", {});
    CHECK(package::Archive::read_bytes(older, without->carried, "save"));
    const auto refused = package::Archive::read_bytes(older, with->carried, "save");
    REQUIRE_FALSE(refused);
    CHECK_THAT(refused.error().sentence(Language::english), ContainsSubstring("script/lib/a.lua"));

    // What this program does with a file it does not know, in the same place of a save: lost, and the other one runs.
    auto strange = std::make_shared<mods::Mod>(*without);
    strange->carried = test::mod_bytes(with_lib("local a = 1", {{"a-b", "return 1"}}));
    mods::GameScripts scripts = mods::scripts_of(std::vector<std::shared_ptr<const mods::Mod>>{strange, without});
    const mods::ReadScripts read = again(scripts);
    CHECK(read.lost == 1);
    REQUIRE(read.scripts.size() == 1);
    CHECK(read.scripts[0].runs());
}

TEST_CASE("mod script files: a game begun with the list before them goes on without use()",
          "[mods][script][files][saves]") {
    const auto mod = made(on_end("assert(use == nil and API_VERSION == 4) act.add('count', 1)"), {});
    Played p(std::vector{mod});
    std::vector<std::string> lines = mods::script_lines(p.scripts);
    REQUIRE(lines.at(0) == std::format("script {} 5 runs 0 0 0 0", mods::script_mark(*mod)));
    lines[0] = std::format("script {} 4 runs 0 0 0 0", mods::script_mark(*mod));
    p.scripts =
        mods::read_scripts(mods::script_files(p.scripts), lines, *test::shipped_rules().numbers, test::shipped_limits())
            .scripts;
    REQUIRE(p.scripts.size() == 1);
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.value("count") == 4);
}

// ---- window.lua ----

TEST_CASE("mod script files: window.lua has the files, too, and sees no more through them",
          "[mods][script][files][window]") {
    const Lib lib{{"both", "return { head = 'hello', rule = function() return game.treasury(1) end }"}};
    const auto fill = [&lib](const std::string& window) {
        const auto mod = made("local a = 1", lib, window);
        return mods::fill_window(*mod, {}, {.turn = 3}, "en");
    };
    const mods::FilledWindow good = fill("on('page', function() page.heading(use('both').head) end)");
    CHECK(good.detail == "");
    REQUIRE(good.parts.size() == 1);
    CHECK(good.parts[0].text == "Hello from test.script");
    CHECK(good.used == 1U);
    const mods::FilledWindow bad = fill("on('page', function() use('both').rule() end)");
    CHECK(bad.fault == scripting::Fault::error);
    CHECK_THAT(bad.detail, ContainsSubstring("lib/both.lua:1: "));
}

// ---- the trial of the tool ----

TEST_CASE("mod script files: the trial names the file of a mistake, and one that nobody uses",
          "[mods][script][files]") {
    const Lib good{{"a", "return function() act.add('count', 1) end"}};
    CHECK(tried("on('turn_end', use('a'))", good) == "");
    CHECK(tried("local a = 1", good, "on('page', function() page.heading('hello') use('a') end)") == "");
    CHECK(tried("local a = 1", good) ==
          "note: script/lib/a.lua: the trial came to no use(\"a\"), so nothing in this file was tried");

    CHECK_THAT(tried("\nlocal a = use('a')", {{"a", "local x = 1\nthis is no Lua"}}),
               ContainsSubstring("script/lib/a.lua, line 2: "));
    CHECK_THAT(tried("on('turn_end', use('a'))", {{"a", "return function()\n  game.tresury(1)\nend"}}),
               ContainsSubstring("script/lib/a.lua, line 2: "));
    CHECK_THAT(tried("on('turn_end', use('a'))", {{"a", "return function()\n  act.add('none', 1)\nend"}}),
               ContainsSubstring("script/lib/a.lua, line 2: "));
    CHECK_THAT(tried("on('turn_end', use('a'))", {{"a", "return function()\n\n  local x = game.flag('none')\nend"}}),
               ContainsSubstring("script/lib/a.lua, line 3: "));
    CHECK_THAT(tried("local a = 1", {{"a", "return function()\n  page.heading(1)\nend"}}, "on('page', use('a'))"),
               ContainsSubstring("script/lib/a.lua, line 2: "));
    // The same words at the same line of two files are two mistakes.
    const std::string two =
        tried("on('turn_end', function() use('a')() use('b')() end)",
              {{"a", "return function() act.add('none', 1) end"}, {"b", "return function() act.add('none', 1) end"}});
    CHECK(two.find("script/lib/a.lua, line 1") != std::string::npos);
    CHECK(two.find("script/lib/b.lua, line 1") != std::string::npos);

    // A file that is not there can never work: no note but a mistake, also in one turn only, and also caught.
    for (const std::string main :
         {"use('none')", "on('turn_end', function(e) if e.turn == 37 then use('none') end end)", "pcall(use, 'none')",
          "on('turn_end', function() pcall(use, 'none') end)"}) {
        INFO(main);
        CHECK(tried(main, {}) == "script/main.lua, line 1: use(): there is no file script/lib/none.lua");
    }
    for (const std::string window : {"use('none')", "on('page', function() pcall(use, 'none') end)"}) {
        INFO(window);
        CHECK(tried("local a = 1", {}, window) ==
              "script/window.lua, line 1: use(): there is no file script/lib/none.lua");
    }
    CHECK(tried("use('a')", {{"a", "\nuse('b')"}, {"b", "\n\nuse('a')"}}) ==
          "script/lib/b.lua, line 3: use(): script/lib/a.lua and script/lib/b.lua need each other");
}

// main.lua and window.lua come to the same mistake of a file that both use.
TEST_CASE("mod script files: a mistake in a file that both scripts use is told once", "[mods][script][files]") {
    const std::string use = "local a = use('a')";
    CHECK(tried(use, {{"a", "\nuse('none')"}}, use) ==
          "script/lib/a.lua, line 2: use(): there is no file script/lib/none.lua");
    const std::string broken = tried(use, {{"a", "local x = 1\nthis is no Lua"}}, use);
    CHECK_THAT(broken, ContainsSubstring("script/lib/a.lua, line 2: "));
    CHECK(std::ranges::count(broken, '\n') == 0);
    // Two different ones stay two.
    const std::string two = tried("use('a')", {{"a", "error('x')"}, {"b", "error('y')"}}, "use('b')");
    CHECK(std::ranges::count(two, '\n') == 1);
}

// The sample of the pages for authors, copied as it stands there: each block of Lua begins with the name of its file,
// the others have it in the line above.
TEST_CASE("mod script files: the sample of the pages for authors runs when it is copied",
          "[mods][script][files][authors]") {
    for (const auto& [name, words] : {std::pair{"scripts.md", "text/en.json"}, {"scripts.de.md", "text/de.json"}}) {
        INFO(name);
        std::ifstream in(std::string{OPENMOO2_SOURCE_DIR "/docs/modding/"} + name, std::ios::binary);
        REQUIRE(in);
        std::string page{std::istreambuf_iterator<char>(in), {}};
        std::erase(page, '\r');
        test::ModFiles files;
        for (const std::string file : {"mod.json", words}) {
            const std::string begins = "`" + file + "`:\n\n```json\n";
            const std::size_t at = page.find(begins);
            INFO(file);
            REQUIRE(at != std::string::npos);
            const std::size_t from = at + begins.size(), end = page.find("```", from);
            REQUIRE(end != std::string::npos);
            files.emplace_back(file, page.substr(from, end - from));
        }
        // The version that knows such files, which this program may not have reached yet.
        constexpr std::string_view kNeeds = R"("needs_game": "0.176.0")";
        const std::size_t needs = files[0].second.find(kNeeds);
        REQUIRE(needs != std::string::npos);
        files[0].second.replace(needs, kNeeds.size(), R"("needs_game": "0.174.0")");
        constexpr std::string_view kBegins = "```lua\n-- ";
        for (std::size_t at = page.find(kBegins); at != std::string::npos; at = page.find(kBegins, at + 1)) {
            const std::size_t from = at + kBegins.size(), line = page.find('\n', from), end = page.find("```", from);
            REQUIRE(end != std::string::npos);
            files.emplace_back(page.substr(from, line - from), "-- " + page.substr(from, end - from));
        }
        REQUIRE(files.size() == 2 + 3);
        const mods::ReadMod read = test::read_mod(files, true);
        INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
        REQUIRE(read.mod);
        CHECK(read.problems.empty());
        REQUIRE(read.mod->lib.size() == 1);
        REQUIRE_FALSE(read.mod->window.empty());
        const mods::ScriptReport report = mods::try_script(*read.mod);
        INFO((report.problems.empty() ? std::string{} : report.problems.front().sentence(Language::english)));
        CHECK(report.problems.empty());
        Played p(std::vector{read.mod});
        p.set_money(0, -50);
        for (int n = 0; n < 5; ++n) {
            (void)p.turn();
        }
        CHECK_FALSE(p.stopped());
        CHECK(p.money(0) == 150);  // the loan, once
    }
}
