// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of source discovery, edition recognition and the importer (issue #30). All fixtures are synthetic: fake
// folders with dummy files and a test-only edition table with fake hashes. The data-gated test at the end runs only
// when MOO2_IMPORT_SOURCES lists real game folders.
#include "openmoo2/content/importer.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <utility>

#include "../held_folder.hpp"  // windows.h
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;

namespace {

// File helpers, and a fresh scratch folder.
void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << content;
}

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Content of the dummy file `name` in "variant" v.
std::string dummy(const std::string& name, int v = 0) {
    // Starts with a valid empty LBX header: the dummies are sound archives (#292).
    return std::string("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12) + "dummy data of " + name + " variant " +
           std::to_string(v) + std::string(100 + name.size(), 'x');
}

// The file names of the made-up edition.
constexpr std::array<const char*, 4> kNames{"FONTS.LBX", "MAINMENU.LBX", "HESTRNGS.LBX", "HGSTRNGS.LBX"};

// Test table: profile 0 "fake-a" (variants 0), profile 1 "fake-b" (same files, but FONTS.LBX is variant 1).
c::EditionTable fake_table() {
    c::EditionTable t;
    t.profiles = {{"fake-a", "Fake edition A", "en"}, {"fake-b", "Fake edition B", "de"}};
    for (const char* n : kNames) {
        const std::string name = n;
        if (name == "FONTS.LBX") {
            t.files.push_back({name, dummy(name, 0).size(), openmoo2::sha256_hex(dummy(name, 0)), 1U});
            t.files.push_back({name, dummy(name, 1).size(), openmoo2::sha256_hex(dummy(name, 1)), 2U});
        } else {
            t.files.push_back({name, dummy(name).size(), openmoo2::sha256_hex(dummy(name)), 3U});
        }
    }
    return t;
}

// A made-up game folder; `fonts_variant` changes FONTS.LBX and so the recognised edition.
void make_game(const fs::path& dir, int fonts_variant = 0) {
    for (const char* n : kNames) {
        const std::string name = n;
        write_file(dir / name, dummy(name, name == "FONTS.LBX" ? fonts_variant : 0));
    }
    write_file(dir / "ORION2.EXE", "not an LBX");  // never copied
    write_file(dir / "README.TXT", "text");
}

// Doubles backslashes, as Steam's library file writes paths.
std::string vdf_escape(const std::string& path) {
    std::string out;
    for (const char ch : path) {
        out += ch == '\\' ? std::string("\\\\") : std::string(1, ch);
    }
    return out;
}

fs::path scratch(const std::string& base) {
    const fs::path root = openmoo2::test::unique_root(base);
    fs::remove_all(root);
    fs::create_directories(root);
    return root;
}

}  // namespace

TEST_CASE("steam: libraryfolders.vdf, new and old format", "[content][import]") {
    const std::string new_format = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"123"
		}
	}
	"1"
	{
		"path"		"D:\\SteamLibrary"
	}
}
)";
    const auto libs = c::parse_library_folders(new_format);
    REQUIRE(libs.size() == 2);
    CHECK(c::to_utf8(libs[0]) == "C:\\Program Files (x86)\\Steam");
    CHECK(c::to_utf8(libs[1]) == "D:\\SteamLibrary");

    const std::string old_format =
        "\"LibraryFolders\"\n{\n\t\"TimeNextStatsReport\"\t\"1\"\n\t\"1\"\t\"E:\\\\Games\"\n}\n";
    const auto old_libs = c::parse_library_folders(old_format);
    REQUIRE(old_libs.size() == 1);
    CHECK(c::to_utf8(old_libs[0]) == "E:\\Games");

    // A folder in the old encoding of Windows, and bytes that are no text: a path all the same (#1045).
    REQUIRE_NOTHROW(c::parse_library_folders("\"LibraryFolders\"\n{\n\t\"1\"\t\"E:\\\\M\xFCller\"\n}\n"));
#if defined(_WIN32)
    CHECK(c::to_utf8(c::parse_library_folders("\"LibraryFolders\"\n{\n\t\"1\"\t\"E:\\\\M\xFCller\"\n}\n").at(0)) ==
          "E:\\M\xC3\xBCller");
#endif
    CHECK_NOTHROW(c::from_utf8("\xED\xA0\x80\xFF"));

    CHECK(c::parse_library_folders("").empty());
    CHECK(c::parse_library_folders("\"libraryfolders\" { \"0\" { \"path\" \"unterminated").size() <= 1);
}

TEST_CASE("steam: appmanifest_410980.acf", "[content][import]") {
    const std::string acf = R"("AppState"
{
	"appid"		"410980"
	"name"		"Master of Orion 2"
	"installdir"		"Master of Orion 2"
	"buildid"		"1251164"
	"InstalledDepots"
	{
		"410981"
		{
			"manifest"		"1"
		}
	}
}
)";
    const auto m = c::parse_app_manifest(acf);
    REQUIRE(m.has_value());
    CHECK(m->installdir == "Master of Orion 2");
    CHECK(m->buildid == "1251164");
    CHECK(m->name == "Master of Orion 2");
    CHECK_FALSE(c::parse_app_manifest("\"AppState\" { \"appid\" \"1\" }").has_value());
    CHECK_FALSE(c::parse_app_manifest("garbage").has_value());
}

TEST_CASE("discover: GOG folder and Steam library layout", "[content][import]") {
    const fs::path root = scratch("imp-discover");
    make_game(root / "gog" / "Master of Orion 2");
    // Steam: a root with a second library that holds the game.
    const fs::path steam = root / "steam";
    const fs::path lib2 = root / "lib2";
    write_file(steam / "steamapps" / "libraryfolders.vdf",
               "\"libraryfolders\"\n{\n\"0\" { \"path\" \"" + vdf_escape(c::to_utf8(steam)) +
                   "\" }\n\"1\" { \"path\" \"" + vdf_escape(c::to_utf8(lib2)) + "\" }\n}\n");
    write_file(lib2 / "steamapps" / "appmanifest_410980.acf",
               "\"AppState\"\n{\n\"installdir\" \"Master of Orion 2\"\n\"buildid\" \"7\"\n}\n");
    make_game(lib2 / "steamapps" / "common" / "Master of Orion 2");
    // A manifest of a library whose game folder is gone: ignored.
    write_file(steam / "steamapps" / "appmanifest_410980.acf", "\"AppState\"\n{\n\"installdir\" \"Gone\"\n}\n");

    c::Locations where;
    where.gog_game_dirs = {root / "gog" / "Master of Orion 2", root / "nonexistent"};
    where.steam_roots = {steam, steam, root / "no-steam"};
    const auto found = c::discover_sources(where);
    REQUIRE(found.size() == 2);
    CHECK(found[0].kind == c::SourceKind::gog);
    CHECK(found[1].kind == c::SourceKind::steam);
    CHECK(found[1].root == lib2 / "steamapps" / "common" / "Master of Orion 2");
    CHECK(found[1].note.find("build 7") != std::string::npos);
}

TEST_CASE("find_data_root: folder, nested folder, disc image, nothing", "[content][import]") {
    const fs::path root = scratch("imp-root");
    CHECK_THROWS_AS(c::find_data_root(root / "missing"), c::ImportError);

    write_file(root / "iso" / "game.iso", "x");
    try {
        (void)c::find_data_root(root / "iso" / "game.iso");
        FAIL("expected an error");
    } catch (const c::ImportError& e) {
        CHECK(e.code() == "source-not-found");  // images go through prepare_source
    }

    write_file(root / "empty" / "readme.txt", "x");
    try {
        (void)c::find_data_root(root / "empty");
        FAIL("expected an error");
    } catch (const c::ImportError& e) {
        CHECK(e.code() == "no-game-data");
        CHECK(std::string(e.what()).find("empty") != std::string::npos);
    }

    for (int i = 0; i < 25; ++i) {
        write_file(root / "outer" / "MPS" / "ORION2" / ("F" + std::to_string(i) + ".lbx"), "x");
    }
    CHECK(c::find_data_root(root / "outer") == root / "outer" / "MPS" / "ORION2");
    CHECK(c::find_data_root(root / "outer" / "MPS" / "ORION2") == root / "outer" / "MPS" / "ORION2");
    // A few files only: the folder with the most.
    write_file(root / "few" / "a" / "A.LBX", "x");
    CHECK(c::find_data_root(root / "few") == root / "few" / "a");
}

TEST_CASE("find_data_root: the search can be stopped before every folder (#2527)", "[content][import]") {
    const fs::path root = scratch("imp-stop-search");
    for (int i = 0; i < 50; ++i) {
        fs::create_directories(root / "disk" / ("folder" + std::to_string(i)));
    }
    int asked = 0;
    const c::FileFn stop = [&asked](std::string_view) {
        if (++asked == 5) {
            throw c::ImportError("cancelled", "stopped");
        }
    };
    const auto code_of = [](const auto& search) {
        try {
            search();
        } catch (const c::ImportError& e) {
            return e.code();
        }
        return std::string{"none"};
    };
    CHECK(code_of([&] { (void)c::find_data_root(root / "disk", stop); }) == "cancelled");
    CHECK(asked == 5);
    // The same out of a check of a folder and out of the search of the drives, which passes over what is no game.
    asked = 0;
    c::PrepareOptions options;
    options.on_file = stop;
    CHECK(code_of([&] { (void)c::prepare_source(root / "disk", options); }) == "cancelled");
    CHECK(asked == 5);
    asked = 0;
    CHECK(code_of([&] { (void)c::drives_among({root / "disk", root / "disk"}, stop); }) == "cancelled");
    CHECK(asked == 5);
}

#if defined(_WIN32)
namespace {
// A file that a virus scanner has open: it can be read and written, but not renamed or removed.
class ScannedFile {
public:
    explicit ScannedFile(const fs::path& file)
        : held_(::CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr)) {
        REQUIRE(held_ != INVALID_HANDLE_VALUE);
    }
    ~ScannedFile() { (void)let_go(); }
    ScannedFile(const ScannedFile&) = delete;
    ScannedFile& operator=(const ScannedFile&) = delete;
    ScannedFile(ScannedFile&&) = delete;
    ScannedFile& operator=(ScannedFile&&) = delete;
    // False = it had let go before.
    bool let_go() {
        const HANDLE held = std::exchange(held_, INVALID_HANDLE_VALUE);
        return held != INVALID_HANDLE_VALUE && ::CloseHandle(held) != 0;
    }

private:
    HANDLE held_;
};
}  // namespace

// A virus scanner opens every new file for a moment; then it cannot be renamed (#2528).
TEST_CASE("import: a new file that another program holds for a moment does not end the first import",
          "[content][import]") {
    const fs::path root = scratch("imp-held");
    make_game(root / "src");
    const fs::path data = root / "data";
    c::ImportOptions opt;
    opt.source = root / "src";
    opt.data_dir = data;
    // The scanner lets go of each file when the program waits for it.
    std::optional<ScannedFile> archive;
    std::optional<ScannedFile> list;
    int waits = 0;
    const openmoo2::InsteadOfWaiting instead([&] {
        ++waits;
        if (archive && archive->let_go()) {
            return true;
        }
        return list && list->let_go();
    });
    opt.on_file = [&](std::string_view name) {
        if (!archive && fs::exists(data / c::kUnfinishedName)) {  // the copying begins
            archive.emplace(data / (std::string(name) + ".part"));
            list.emplace(data / (std::string(c::kManifestName) + ".part"));
        }
    };
    CHECK_NOTHROW(c::import_data(opt, fake_table()));
    CHECK(waits == 2);
    CHECK(c::verify_data(data).passed());
    CHECK_FALSE(fs::exists(data / (std::string(c::kManifestName) + ".part")));
}

// Another copy over an earlier import: the second new file cannot take its place, and the first one, which has, is held
// as well (#2544).
TEST_CASE("import: an exchange that fails puts the earlier files back, or the next start does", "[content][import]") {
    const fs::path root = scratch("imp-way-back");
    c::EditionTable table = fake_table();
    const auto variant = [&](int v) {
        make_game(root / "src", v);
        write_file(root / "src" / "MAINMENU.LBX", dummy("MAINMENU.LBX", v));
    };
    table.files.push_back(
        {"MAINMENU.LBX", dummy("MAINMENU.LBX", 1).size(), openmoo2::sha256_hex(dummy("MAINMENU.LBX", 1)), 2U});
    const fs::path data = root / "data";
    const auto holds = [&](const std::string& name, int v) { return read_file(data / name) == dummy(name, v); };
    variant(0);
    c::ImportOptions opt;
    opt.source = root / "src";
    opt.data_dir = data;
    opt.allow_unknown = true;
    (void)c::import_data(opt, table);
    variant(1);
    const bool lets_go = GENERATE(true, false);
    CAPTURE(lets_go);
    std::optional<ScannedFile> second;
    std::optional<ScannedFile> first;
    opt.progress = [&](std::string_view stage, std::size_t done, std::size_t total) {
        if (stage == "copy" && done == total) {
            second.emplace(data / c::kStagedFolder / "MAINMENU.LBX");
        }
    };
    int waits = 0;
    {
        const openmoo2::InsteadOfWaiting instead([&] {
            if (++waits == 1) {
                first.emplace(data / "FONTS.LBX");  // it has its place already
                return false;                       // the patience with the second one is over
            }
            return lets_go && first->let_go();
        });
        CHECK_THROWS_AS(c::import_data(opt, table), c::ImportError);
        if (!lets_go) {  // a further try begins with the way back, and writes nothing while a file is held
            opt.progress = {};
            CHECK(c::data_state(data) == c::DataState::unfinished);
            CHECK_THROWS_AS(c::import_data(opt, table), c::ImportError);
            CHECK(read_file(data / c::kReplacedFolder / "FONTS.LBX") == dummy("FONTS.LBX", 0));
        }
    }
    CHECK(waits >= 2);  // the way back waits, too
    second.reset();
    first.reset();
    CHECK(fs::exists(data / c::kManifestName));
    if (lets_go) {
        CHECK(holds("FONTS.LBX", 0));
        CHECK(c::data_state(data) != c::DataState::unfinished);
    } else {
        CHECK(holds("FONTS.LBX", 1));  // the mixture
        CHECK(c::data_state(data) == c::DataState::unfinished);
        CHECK_FALSE(c::finish_staged_import(data));  // the next start
        CHECK(holds("FONTS.LBX", 0));
        CHECK(c::data_state(data) != c::DataState::unfinished);
    }
    CHECK(holds("MAINMENU.LBX", 0));
    CHECK(c::verify_data(data).passed());
    CHECK_FALSE(fs::exists(data / c::kUnfinishedName));
    CHECK_FALSE(fs::exists(data / c::kReplacedFolder));
    opt.progress = {};
    (void)c::import_data(opt, table);  // and a new import goes through
    CHECK(holds("FONTS.LBX", 1));
    CHECK(holds("MAINMENU.LBX", 1));
}
#endif

TEST_CASE("detect: exact, close, incomplete, unknown", "[content][import]") {
    const fs::path root = scratch("imp-detect");
    const c::EditionTable table = fake_table();

    make_game(root / "a", 0);
    const c::Detection a = c::detect(root / "a", table);
    CHECK(a.match == c::Match::exact);
    CHECK(a.edition_id == "fake-a");
    CHECK(a.language_hint == "en");
    CHECK(a.languages == std::vector<std::string>{"en", "de"});
    CHECK(a.files.size() == 4);
    CHECK(a.importable());

    make_game(root / "b", 1);
    CHECK(c::detect(root / "b", table).edition_id == "fake-b");

    // One extra file of a mod: close (3 of 4 ... plus one unknown), still the same edition.
    {
        const fs::path d = root / "close";
        for (int i = 0; i < 20; ++i) {
            write_file(d / ("MOD" + std::to_string(i) + ".LBX"), dummy("MOD" + std::to_string(i)));
        }
        // Table with 20 more files so that 1 differing file stays below 10 %.
        c::EditionTable big = table;
        for (int i = 0; i < 20; ++i) {
            const std::string n = "MOD" + std::to_string(i) + ".LBX";
            big.files.push_back({n, dummy("MOD" + std::to_string(i)).size(),
                                 openmoo2::sha256_hex(dummy("MOD" + std::to_string(i))), 3U});
        }
        make_game(d, 0);
        write_file(d / "MOD3.LBX",
                   dummy("MOD3").replace(20, 3, "MOD"));  // same size, different content (a sound archive)
        const c::Detection close = c::detect(d, big);
        CHECK(close.match == c::Match::close);
        CHECK(close.importable());
        CHECK(close.edition_id == "fake-a");
        CHECK(close.scores.front().different == 1);
    }

    // Complete files but most of the edition's files missing: incomplete.
    {
        const fs::path d = root / "incomplete";
        write_file(d / "MAINMENU.LBX", dummy("MAINMENU.LBX"));
        const c::Detection inc = c::detect(d, table);
        CHECK(inc.match == c::Match::incomplete);
        CHECK_FALSE(inc.importable());
        CHECK(inc.scores.front().missing == 3);
    }

    // Unknown: other content (same name and size are hashed, others skipped by size).
    {
        const fs::path d = root / "unknown";
        write_file(d / "FONTS.LBX", std::string(dummy("FONTS.LBX").size(), 'q'));
        write_file(d / "OTHER.LBX", "other");
        const c::Detection u = c::detect(d, table);
        CHECK(u.match == c::Match::unknown);
        CHECK(u.edition_id.empty());
        CHECK_FALSE(u.importable());
        CHECK_FALSE(u.files.front().known);
    }

    // Community patch marker (a file name only) and case-insensitive names.
    {
        const fs::path d = root / "patched";
        make_game(d, 0);
        write_file(d / "ORION150.EXE", "x");
        const c::Detection p = c::detect(d, table);
        CHECK(p.community_patch == "1.50");
        CHECK(p.community_patch_build == "unknown");  // not the known hash
        CHECK_FALSE(p.community_patch_folder);
        CHECK(p.community_patch_lbx == 0);
        write_file(d / "150" / "ENABLE.CFG", "enable 150;");
        write_file(d / "150" / "lbx" / "en" / "HELP.LBX", "h");
        write_file(d / "150" / "lbx" / "NEWGAME.LBX", "n");
        const c::Detection q = c::detect(d, table);
        CHECK(q.community_patch_folder);
        CHECK(q.community_patch_lbx == 2);
        CHECK(q.files.size() == p.files.size());  // the overlay files are not part of the data
        CHECK(c::detect(root / "unknown", table).community_patch_build.empty());
    }
}

TEST_CASE("import: copy, verify, idempotent, dry run", "[content][import]") {
    const fs::path root = scratch("imp-import");
    const c::EditionTable table = fake_table();
    make_game(root / "src", 0);
    const fs::path data = root / "data";

    c::ImportOptions opt;
    opt.source = root / "src";
    opt.data_dir = data;

    SECTION("dry run changes nothing") {
        opt.dry_run = true;
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.copied == 4);
        CHECK_FALSE(fs::exists(data));
    }

    SECTION("copy, verify and re-import") {
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.files == 4);
        CHECK(r.copied == 4);
        CHECK(r.skipped == 0);
        CHECK(r.detection.edition_id == "fake-a");
        CHECK(read_file(data / "FONTS.LBX") == dummy("FONTS.LBX"));
        CHECK_FALSE(fs::exists(data / "ORION2.EXE"));  // executables are never copied
        CHECK_FALSE(fs::exists(data / "README.TXT"));
        CHECK_FALSE(fs::exists(data / "FONTS.LBX.part"));
        // The source is untouched.
        CHECK(read_file(root / "src" / "FONTS.LBX") == dummy("FONTS.LBX"));

        const std::string manifest1 = read_file(data / "import-manifest.json");
        const c::VerifyResult v = c::verify_data(data);
        CHECK(v.passed());
        CHECK(v.ok == 4);
        CHECK(v.manifest.edition_id == "fake-a");
        CHECK(v.manifest.languages == std::vector<std::string>{"en", "de"});

        const c::ImportResult again = c::import_data(opt, table);
        CHECK(again.copied == 0);
        CHECK(again.skipped == 4);
        CHECK(read_file(data / "import-manifest.json") == manifest1);  // idempotent, byte for byte

        // A damaged copy is detected and repaired by the next import.
        write_file(data / "MAINMENU.LBX", "damaged");
        const c::VerifyResult bad = c::verify_data(data);
        CHECK_FALSE(bad.passed());
        REQUIRE(bad.different.size() == 1);
        CHECK(bad.different[0] == "MAINMENU.LBX");
        fs::remove(data / "FONTS.LBX");
        CHECK(c::verify_data(data).missing == std::vector<std::string>{"FONTS.LBX"});
        const c::ImportResult fixed = c::import_data(opt, table);
        CHECK(fixed.copied == 2);
        CHECK(c::verify_data(data).passed());
    }

    SECTION("stale files of an earlier import are removed, foreign files stay") {
        write_file(root / "src" / "EXTRA.LBX", dummy("EXTRA.LBX"));
        opt.allow_unknown = true;  // 4 of 5 files match: too few for "close"
        (void)c::import_data(opt, table);
        write_file(data / "MINE.TXT", "mine");
        fs::remove(root / "src" / "EXTRA.LBX");
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.removed == 1);
        CHECK_FALSE(fs::exists(data / "EXTRA.LBX"));
        CHECK(fs::exists(data / "MINE.TXT"));
    }

    SECTION("lower-case source names become upper case") {
        fs::remove_all(root / "src");
        for (const char* n : kNames) {
            std::string lower = n;
            for (char& ch : lower) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            write_file(root / "src" / lower, dummy(n));
        }
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.detection.match == c::Match::exact);
        CHECK(fs::exists(data / "FONTS.LBX"));
    }
}

TEST_CASE("import: only into a folder of its own, never into an installed game (#319)", "[content][import]") {
    const fs::path root = scratch("imp-target");
    const c::EditionTable table = fake_table();
    make_game(root / "src");
    const fs::path data = root / "data";
    c::ImportOptions opt;
    opt.source = root / "src";
    opt.data_dir = data;
    // Every file of the folder with its content and time.
    const auto look = [&data] {
        std::vector<std::string> out;
        for (const auto& e : fs::recursive_directory_iterator(data)) {
            out.push_back(c::to_utf8(e.path().filename()) + "|" + (e.is_regular_file() ? read_file(e.path()) : "") +
                          "|" + std::to_string(static_cast<long long>(e.last_write_time().time_since_epoch().count())));
        }
        std::ranges::sort(out);
        return out;
    };
    const auto check_refused = [&](const std::string& names) {
        const auto before = look();
        for (const bool dry : {true, false}) {
            opt.dry_run = dry;
            try {
                (void)c::import_data(opt, table);
                FAIL("expected an error");
            } catch (const c::ImportError& e) {
                CHECK(e.code() == "target-not-ours");
                CHECK(std::string(e.what()).find(c::to_utf8(data)) != std::string::npos);
                CHECK(std::string(e.what()).find(names) != std::string::npos);
            }
            CHECK(look() == before);
        }
    };
    const auto check_imported = [&](std::size_t copied) {
        CHECK(c::import_data(opt, table).copied == copied);
        CHECK(c::verify_data(data).passed());
        CHECK_FALSE(fs::exists(data / c::kUnfinishedName));
    };

    SECTION("missing") {
        check_imported(4);
    }
    SECTION("empty, with the file manager's own file") {
        write_file(data / "desktop.ini", "x");
        check_imported(4);
    }
    SECTION("ours, also from another edition and with a file of the player") {
        check_imported(4);
        write_file(data / "MINE.TXT", "mine");
        make_game(root / "src", 1);
        check_imported(1);
        CHECK(read_file(data / "MINE.TXT") == "mine");
    }
    SECTION("ours half finished: stopped, then another edition") {
        int left = 2;
        opt.on_file = [&](std::string_view) {
            if (fs::exists(data) && left-- == 0) {
                throw c::ImportError("cancelled", "stopped");
            }
        };
        CHECK_THROWS_AS(c::import_data(opt, table), c::ImportError);
        CHECK(fs::exists(data / c::kUnfinishedName));
        CHECK_FALSE(fs::exists(data / c::kManifestName));
        opt.on_file = {};
        make_game(root / "src", 1);
        CHECK_NOTHROW(c::import_data(opt, table));
        CHECK(c::verify_data(data).passed());
        CHECK_FALSE(fs::exists(data / c::kUnfinishedName));
    }
    SECTION("a finished import, then another edition stopped in the middle") {
        check_imported(4);
        make_game(root / "src", 1);
        opt.progress = [](std::string_view stage, std::size_t done, std::size_t) {
            if (stage == "copy" && done == 1) {
                throw c::ImportError("cancelled", "stopped");
            }
        };
        CHECK_THROWS_AS(c::import_data(opt, table), c::ImportError);
        // The new files wait in a folder of their own (#584), so the first edition stays whole and can be played
        // (#674).
        CHECK(c::data_state(data) == c::DataState::usable);
        CHECK(c::verify_data(data).passed());
        opt.progress = {};
        CHECK_NOTHROW(c::import_data(opt, table));
        CHECK(c::verify_data(data).passed());
        CHECK(c::data_state(data) == c::DataState::usable);
    }
    SECTION("half finished by an older version: no mark") {
        write_file(data / "FONTS.LBX", dummy("FONTS.LBX"));
        SECTION("files missing") {
            check_imported(3);
        }
        SECTION("a half written file") {
            write_file(data / "MAINMENU.LBX.part", "half");
            check_imported(3);
            CHECK_FALSE(fs::exists(data / "MAINMENU.LBX.part"));
        }
    }
    SECTION("a damaged manifest, all files there") {
        check_imported(4);
        write_file(data / c::kManifestName, "{ cut off");
        check_imported(0);
    }
    SECTION("an installed game, same or another edition") {
        const int variant = GENERATE(0, 1);
        make_game(data, variant);
        write_file(data / "SAVE1.GAM", "a save");
        fs::create_directories(data / "SUB");
        check_refused(".");
    }
    SECTION("only the archives of a game: complete, different, or one that the source does not have") {
        make_game(data);
        fs::remove(data / "ORION2.EXE");
        fs::remove(data / "README.TXT");
        SECTION("complete") {
            check_refused("FONTS.LBX");
        }
        SECTION("different") {
            fs::remove(data / "MAINMENU.LBX");
            write_file(data / "FONTS.LBX", dummy("FONTS.LBX", 1));
            check_refused("FONTS.LBX");
        }
        SECTION("one more") {
            fs::remove(data / "MAINMENU.LBX");
            write_file(data / "OTHER.LBX", dummy("OTHER.LBX"));
            check_refused("OTHER.LBX");
        }
    }
    SECTION("lower-case archives are not ours") {
        write_file(data / "fonts.lbx", dummy("FONTS.LBX"));
        check_refused("fonts.lbx");
    }
}

TEST_CASE("import: errors name the path and values", "[content][import]") {
    const fs::path root = scratch("imp-errors");
    const c::EditionTable table = fake_table();

    c::ImportOptions opt;
    opt.data_dir = root / "data";

    opt.source = root / "nope";
    CHECK_THROWS_AS(c::import_data(opt, table), c::ImportError);

    write_file(root / "unknown" / "OTHER.LBX", dummy("OTHER.LBX"));
    opt.source = root / "unknown";
    try {
        (void)c::import_data(opt, table);
        FAIL("expected an error");
    } catch (const c::ImportError& e) {
        CHECK(e.code() == "unknown-edition");
        CHECK(std::string(e.what()).find("unknown") != std::string::npos);
        CHECK(std::string(e.what()).find("--allow-unknown") != std::string::npos);
    }
    opt.allow_unknown = true;
    CHECK(c::import_data(opt, table).copied == 1);
    CHECK(c::read_manifest(root / "data").match == "unknown");

    // Target inside the source.
    make_game(root / "game");
    opt.allow_unknown = false;
    opt.source = root / "game";
    opt.data_dir = root / "game" / "data";
    try {
        (void)c::import_data(opt, table);
        FAIL("expected an error");
    } catch (const c::ImportError& e) {
        CHECK(e.code() == "target-inside-source");
    }

    // Verify without an import, with a broken manifest.
    try {
        (void)c::verify_data(root / "empty-data");
        FAIL("expected an error");
    } catch (const c::ImportError& e) {
        CHECK(e.code() == "no-manifest");
    }
    write_file(root / "broken" / "import-manifest.json", "{ not ours }\n");
    try {
        (void)c::verify_data(root / "broken");
        FAIL("expected an error");
    } catch (const c::ImportError& e) {
        CHECK(e.code() == "bad-manifest");
    }
    // A size that fits into no number is a damaged list as well (#429); so are letters behind a number.
    for (const std::string size : {"99999999999999999999999", "12x", "-1", ""}) {
        CAPTURE(size);
        write_file(root / "broken" / "import-manifest.json",
                   "{\n  \"format\": 1,\n  \"files\": [\n    {\"name\": \"A.LBX\", \"size\": " + size +
                       ", \"sha256\": \"" + std::string(64, 'a') + "\", \"known\": true}\n  ]\n}\n");
        try {
            (void)c::verify_data(root / "broken");
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "bad-manifest");
        }
    }
}

TEST_CASE("builtin edition table is well formed", "[content][import]") {
    const c::EditionTable& t = c::builtin_edition_table();
    REQUIRE(t.profiles.size() >= 6);
    REQUIRE(t.profiles.size() <= 32);
    CHECK(t.files.size() > 400);
    for (const c::KnownFile& f : t.files) {
        REQUIRE(f.sha256.size() == 64);
        CHECK(f.sha256.find_first_not_of("0123456789abcdef") == std::string::npos);
        CHECK(f.name.ends_with(".LBX"));
        CHECK(f.name == c::to_upper_ascii(f.name));
        CHECK(f.mask != 0);
        CHECK(f.mask < (1ULL << t.profiles.size()));
    }
}

namespace {
// Exit code and output of one call of the tool.
struct Run {
    int code;
    std::string out;
    std::string err;
};
// Runs openmoo2-tool in this process.
Run run_tool(std::initializer_list<std::string> args_in) {
    const std::vector<std::string> store(args_in);
    const std::vector<std::string_view> args(store.begin(), store.end());
    std::ostringstream out;
    std::ostringstream err;
    // Progress goes to std::cerr in plain mode: silence it for the test.
    std::streambuf* old = std::cerr.rdbuf(err.rdbuf());
    const int code = openmoo2::cli::Tool{}.run(args, out, err);
    std::cerr.rdbuf(old);
    return {code, out.str(), err.str()};
}
}  // namespace

TEST_CASE("tool: import detect, run and verify", "[cli][import]") {
    const fs::path root = scratch("imp-cli");
    make_game(root / "src");  // not in the built-in table: unknown edition
    const std::string src = c::to_utf8(root / "src");
    const std::string data = c::to_utf8(root / "data");

    const Run help = run_tool({"import", "run", "--help"});
    CHECK(help.code == 0);
    CHECK(help.out.find("Examples:") != std::string::npos);
    CHECK(help.out.find("--dry-run") != std::string::npos);
    CHECK(run_tool({"import", "detect", "--help"}).out.find("Examples:") != std::string::npos);
    CHECK(run_tool({"import", "verify", "--help"}).out.find("Examples:") != std::string::npos);

    const Run det = run_tool({"--json", "import", "detect", "--source", src});
    CHECK(det.code == 0);
    CHECK(det.out.starts_with("{\"ok\": true"));
    CHECK(det.out.find("\"source.1.edition\": \"unknown\"") != std::string::npos);
    CHECK(det.out.find("\"source.1.importable\": \"no\"") != std::string::npos);

    CHECK(run_tool({"import", "detect", "--source", c::to_utf8(root / "missing")}).code == 1);
    CHECK(run_tool({"import", "detect", "--bogus"}).code == 2);
    CHECK(run_tool({"import", "run", "--source"}).code == 2);

    const Run refused = run_tool({"--json", "import", "run", "--source", src, "--data-dir", data});
    CHECK(refused.code == 1);
    CHECK(refused.out.find("\"code\": \"unknown-edition\"") != std::string::npos);
    CHECK_FALSE(fs::exists(root / "data"));

    const Run dry =
        run_tool({"--json", "import", "run", "--source", src, "--data-dir", data, "--allow-unknown", "--dry-run"});
    CHECK(dry.code == 0);
    CHECK(dry.out.find("\"dry_run\": \"yes\"") != std::string::npos);
    CHECK_FALSE(fs::exists(root / "data"));

    const Run done = run_tool({"--json", "import", "run", "--source", src, "--data-dir", data, "--allow-unknown"});
    CHECK(done.code == 0);
    CHECK(done.out.find("\"copied\": \"4\"") != std::string::npos);

    const Run ver = run_tool({"--json", "import", "verify", "--data-dir", data});
    CHECK(ver.code == 0);
    CHECK(ver.out.find("\"ok\": \"4\"") != std::string::npos);
    write_file(root / "data" / "FONTS.LBX", "damaged");
    const Run bad = run_tool({"--json", "import", "verify", "--data-dir", data});
    CHECK(bad.code == 1);
    CHECK(bad.out.find("verify-failed") != std::string::npos);
    CHECK(bad.out.find("FONTS.LBX") != std::string::npos);
    CHECK(run_tool({"--json", "import", "verify", "--data-dir", c::to_utf8(root / "none")}).code == 3);
}

// ---- Data-gated: real game folders ---------------------------------------------------------------------------------
// MOO2_IMPORT_SOURCES = entries separated by ';', each `folder[|edition-id[|languages]]` (languages comma separated).
// MOO2_IMPORT_WORK = scratch folder for the imports (default: the system temp folder). The sources are only read.
TEST_CASE("import: real game folders (data-gated)", "[content][import][realdata]") {
    const std::string list = c::environment_variable("MOO2_IMPORT_SOURCES");
    if (list.empty()) {
        SKIP("MOO2_IMPORT_SOURCES is not set");
    }
    const std::string work_env = c::environment_variable("MOO2_IMPORT_WORK");
    const fs::path work =
        openmoo2::test::unique_root("moo2-import", work_env.empty() ? fs::path{} : fs::path(work_env));
    fs::remove_all(work);

    std::stringstream entries{list};
    std::string entry;
    int index = 0;
    while (std::getline(entries, entry, ';')) {
        if (entry.empty()) {
            continue;
        }
        std::vector<std::string> parts;
        std::stringstream ps(entry);
        std::string part;
        while (std::getline(ps, part, '|')) {
            parts.push_back(part);
        }
        const fs::path source = c::from_utf8(parts[0]);
        INFO("source " << parts[0]);

        const fs::path data = work / ("data" + std::to_string(index++));
        c::ImportOptions opt;
        opt.source = source;
        opt.data_dir = data;
        const c::ImportResult r = c::import_data(opt, c::builtin_edition_table());
        std::cout << "[import] " << parts[0] << " -> edition " << r.detection.edition_id << " ("
                  << c::to_string(r.detection.match) << "), languages ";
        for (const std::string& l : r.detection.languages) {
            std::cout << l << ' ';
        }
        std::cout << ", " << r.files << " files, " << (r.bytes_total >> 20) << " MB\n";
        CHECK(r.detection.match == c::Match::exact);
        if (parts.size() > 1 && !parts[1].empty()) {
            CHECK(r.detection.edition_id == parts[1]);
        }
        if (parts.size() > 2 && !parts[2].empty()) {
            std::string langs;
            for (const std::string& l : r.detection.languages) {
                langs += (langs.empty() ? "" : ",") + l;
            }
            CHECK(langs == parts[2]);
        }
        CHECK(r.copied == r.files);
        const c::VerifyResult v = c::verify_data(data);
        CHECK(v.passed());
        CHECK(v.ok == r.files);
        // Idempotent.
        CHECK(c::import_data(opt, c::builtin_edition_table()).copied == 0);
    }
    CHECK(index > 0);
    fs::remove_all(work);
}
