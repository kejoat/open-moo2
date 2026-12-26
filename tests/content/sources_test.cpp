// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of disc image sources (#32), Linux/macOS GOG locations (#33), the English 1.31 text files from a second source
// (#34) and the pre-1.31 report (#39). All fixtures are synthetic: dummy files, images built in the test and a test
// edition table with fake hashes.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iostream>
#include <sstream>

#include "../formats/synthetic_disc.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;
namespace t = openmoo2::test;
namespace olog = openmoo2::log;

namespace {

// A fresh scratch folder and file helpers.
fs::path scratch(const std::string& name) {
    const fs::path p = t::unique_root("moo2-src-" + name);
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p);
    return p;
}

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

// A made-up data file; `variant` gives another content under the same name.
std::string dummy(const std::string& name, int variant) {
    // Starts with a valid empty LBX header: the dummies are sound archives (#292).
    return std::string("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12) + "dummy of " + name + " variant " +
           std::to_string(variant) + std::string(300 + name.size(), 'y');
}

// "cd": a box CD (1.30 English texts); "en": an English 1.31 install; "old": an older data set (pre 1.31).
c::EditionTable text_table() {
    c::EditionTable table;
    table.profiles = {{"cd-1.31", "Fake CD", "fr", "1.30", false},
                      {"installed-1.31-en", "Fake English", "en", "1.31", false},
                      {"old", "Fake old", "en", "1.1", true}};
    std::vector<std::string> names{"FONTS.LBX", "ONLYCD.LBX", "ONLYEN.LBX"};
    for (const std::string_view n : c::english_text_files()) {
        names.emplace_back(n);
    }
    for (const std::string& n : names) {
        const bool text = n != "FONTS.LBX" && n != "ONLYCD.LBX" && n != "ONLYEN.LBX";
        const auto add = [&](int variant, std::uint32_t mask) {
            table.files.push_back({n, dummy(n, variant).size(), openmoo2::sha256_hex(dummy(n, variant)), mask});
        };
        if (n == "ONLYCD.LBX") {
            add(0, 0x1);
        } else if (n == "ONLYEN.LBX") {
            add(0, 0x2);
        } else if (text) {
            add(0, 0x1);  // the CD has the 1.30 text
            add(1, 0x2);  // the English install has 1.31
            add(2, 0x4);  // old data
        } else {
            add(0, 0x7);
        }
    }
    return table;
}

// A path as it stands in a JSON string.
std::string json_escaped(const fs::path& p) {
    std::string out;
    for (const char ch : c::to_utf8(p)) {
        out += ch == '\\' ? std::string("\\\\") : std::string(1, ch);  // Windows paths carry backslashes
    }
    return out;
}

// The files of a made-up disc: two archives and the English text files.
std::vector<std::string> cd_names() {
    std::vector<std::string> v{"FONTS.LBX", "ONLYCD.LBX"};
    for (const std::string_view n : c::english_text_files()) {
        v.emplace_back(n);
    }
    return v;
}

// Content of the six text files in a folder: variant 0 (CD), 1 (English 1.31), 2 (old).
void make_folder(const fs::path& dir, bool english, int text_variant) {
    std::vector<std::string> names = english ? std::vector<std::string>{"FONTS.LBX", "ONLYEN.LBX"} : cd_names();
    if (english) {
        for (const std::string_view n : c::english_text_files()) {
            names.emplace_back(n);
        }
    }
    for (const std::string& n : names) {
        const bool text = std::ranges::find(c::english_text_files(), n) != c::english_text_files().end();
        write_file(dir / n, dummy(n, text ? text_variant : 0));
    }
}

// The files of a folder, placed in the game folder of a disc image.
std::vector<t::DiscFile> disc_files_of(const fs::path& dir) {
    std::vector<t::DiscFile> out;
    for (const auto& e : fs::directory_iterator(dir)) {
        out.push_back({"MPS/ORION2/" + c::to_utf8(e.path().filename()), t::bytes_of(read_file(e.path()))});
    }
    out.push_back({"SETUP.EXE", t::bytes_of("not game data")});
    return out;
}

}  // namespace

TEST_CASE("prepare_source: ISO and BIN/CUE are extracted and cleaned up", "[content][disc]") {
    const fs::path root = scratch("prep");
    make_folder(root / "files", false, 0);
    const auto iso = t::build_iso(disc_files_of(root / "files"));
    t::write_bytes(root / "game.iso", iso);
    t::write_bytes(root / "game.bin", t::to_raw(iso, 1));
    t::write_text(root / "game.cue", "FILE \"game.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");

    for (const char* image : {"game.iso", "game.cue", "game.bin"}) {
        INFO(image);
        c::PrepareOptions po;
        po.scratch_dir = root / "scratch";
        fs::path staged;
        {
            const c::PreparedSource p = c::prepare_source(root / image, po);
            CHECK(p.from_disc_image);
            CHECK(p.label.find("MOO2TEST") != std::string::npos);
            staged = p.root;
            CHECK(fs::exists(staged / "FONTS.LBX"));
            CHECK(read_file(staged / "FONTS.LBX") == dummy("FONTS.LBX", 0));
            CHECK_FALSE(fs::exists(staged / "SETUP.EXE"));  // only LBX files are extracted
        }
        CHECK_FALSE(fs::exists(staged));  // removed again
    }

    SECTION("a name filter limits the extraction") {
        c::PrepareOptions po;
        po.scratch_dir = root / "scratch";
        po.keep = [](std::string_view n) { return n == "HELP.LBX"; };
        const c::PreparedSource p = c::prepare_source(root / "game.iso", po);
        CHECK(fs::exists(p.root / "HELP.LBX"));
        CHECK_FALSE(fs::exists(p.root / "FONTS.LBX"));
    }
    SECTION("errors") {
        write_file(root / "a.mds", "x");  // no .mdf data file next to it
        write_file(root / "b.mdf", "x");
        write_file(root / "b.mds", std::string(8, 'x'));
        try {
            (void)c::prepare_source(root / "a.mds", {});
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "io-error");
        }
        try {
            (void)c::prepare_source(root / "b.mds", {});
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "disc-image-unsupported");
        }
        t::write_bytes(root / "junk.iso", std::vector<std::uint8_t>(50000, 1));
        try {
            (void)c::prepare_source(root / "junk.iso", {});
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "disc-image-invalid");
            CHECK(std::string(e.what()).find("junk.iso") != std::string::npos);
        }
        t::write_bytes(root / "nolbx.iso", t::build_iso({{"README.TXT", t::bytes_of("x")}}));
        try {
            (void)c::prepare_source(root / "nolbx.iso", {});
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "no-game-data");
        }
    }
}

TEST_CASE("import: a disc image and the English 1.31 texts from a second source", "[content][disc][texts]") {
    const fs::path root = scratch("texts");
    const c::EditionTable table = text_table();
    make_folder(root / "cd", false, 0);
    make_folder(root / "en", true, 1);
    t::write_bytes(root / "cd.iso", t::build_iso(disc_files_of(root / "cd")));

    c::ImportOptions opt;
    opt.source = root / "cd.iso";
    opt.data_dir = root / "data";
    opt.scratch_dir = root / "scratch";

    SECTION("without a second source: the 1.30 texts, said clearly") {
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.detection.edition_id == "cd-1.31");
        CHECK(r.english_texts == "1.30");
        CHECK(r.english_texts_note.find("1.30") != std::string::npos);
        CHECK(r.english_texts_note.find("--source") != std::string::npos);
        CHECK(r.text_files_replaced.empty());
        CHECK(r.source_label.find("disc image") != std::string::npos);
        CHECK(read_file(root / "data" / "HESTRNGS.LBX") == dummy("HESTRNGS.LBX", 0));
        CHECK(c::verify_data(root / "data").passed());
        const c::Manifest m = c::read_manifest(root / "data");
        CHECK(m.english_texts == "1.30");
        CHECK(m.source.find("cd.iso") != std::string::npos);
    }
    SECTION("with an English install: its six text files replace the CD's") {
        opt.text_sources = {root / "en"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.31");
        CHECK(r.text_files_replaced.size() == 6);
        CHECK(r.text_source == c::to_utf8(root / "en"));
        for (const std::string_view n : c::english_text_files()) {
            CHECK(read_file(root / "data" / std::string(n)) == dummy(std::string(n), 1));
        }
        CHECK(read_file(root / "data" / "ONLYCD.LBX") == dummy("ONLYCD.LBX", 0));  // the rest stays the CD's
        CHECK_FALSE(fs::exists(root / "data" / "ONLYEN.LBX"));                     // and nothing else is added
        const c::VerifyResult v = c::verify_data(root / "data");
        CHECK(v.passed());
        const c::Manifest m = c::read_manifest(root / "data");
        CHECK(m.english_texts == "1.31");
        CHECK(m.text_source == c::to_utf8(root / "en"));
        // Importing again changes nothing.
        CHECK(c::import_data(opt, table).copied == 0);
    }
    SECTION("the second source may be a disc image too, the scratch folder is empty afterwards") {
        t::write_bytes(root / "en.iso", t::build_iso(disc_files_of(root / "en")));
        opt.text_sources = {root / "en.iso"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.31");
        CHECK(r.text_source.find("en.iso") != std::string::npos);
        CHECK(fs::is_empty(root / "scratch"));
    }
    SECTION("a text file that is not the official 1.31 one is not taken") {
        write_file(root / "en" / "HESTRNGS.LBX", "modified");
        opt.text_sources = {root / "en"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.30");
        CHECK(r.text_files_replaced.size() == 5);
        CHECK(read_file(root / "data" / "HESTRNGS.LBX") == dummy("HESTRNGS.LBX", 0));
        CHECK(r.english_texts_note.find("HESTRNGS.LBX") != std::string::npos);
    }
    SECTION("an unusable second source is a note, not a failure") {
        opt.text_sources = {root / "nothing-here"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.30");
        REQUIRE(r.notes.size() == 1);
        CHECK(r.notes[0].find("nothing-here") != std::string::npos);
    }
    SECTION("so is a cue sheet that names a missing image in the old encoding of Windows (#1049)") {
        t::write_text(root / "bad.cue", "FILE \"M\xFCnchen.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
        opt.text_sources = {root / "bad.cue", root / "en"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.31");  // the good source after it still counts
        REQUIRE(r.notes.size() == 1);
        CHECK(r.notes[0].find("bad.cue") != std::string::npos);
    }
    SECTION("an English 1.31 main source needs no second one") {
        opt.source = root / "en";
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.31");
        CHECK(r.text_files_replaced.empty());
    }
}

TEST_CASE("detect: data older than 1.31 is reported", "[content][import]") {
    const fs::path root = scratch("old");
    const c::EditionTable table = text_table();
    write_file(root / "old" / "FONTS.LBX", dummy("FONTS.LBX", 0));
    for (const std::string_view n : c::english_text_files()) {
        write_file(root / "old" / std::string(n), dummy(std::string(n), 2));
    }
    const c::Detection d = c::detect(root / "old", table);
    CHECK(d.edition_id == "old");
    CHECK(d.match == c::Match::exact);
    CHECK(d.pre_131);
    CHECK(d.english_texts == "1.1");
    CHECK(d.differs_from_131.size() == 6);  // the six text files differ from the reference edition
    CHECK(std::ranges::find(d.differs_from_131, "HESTRNGS.LBX") != d.differs_from_131.end());
    REQUIRE(d.missing_for_131.size() == 1);  // the English 1.31 game has ONLYEN.LBX
    CHECK(d.missing_for_131[0] == "ONLYEN.LBX");

    c::ImportOptions opt;
    opt.source = root / "old";
    opt.data_dir = root / "data";
    const c::ImportResult r = c::import_data(opt, table);  // still imported: it is the player's data
    REQUIRE_FALSE(r.notes.empty());
    CHECK(r.notes[0].find("older than the official 1.31") != std::string::npos);
    CHECK(r.notes[0].find("1 files of an English 1.31 game are missing") != std::string::npos);

    // 1.31 data has no such report.
    make_folder(root / "cd", false, 0);
    const c::Detection cd = c::detect(root / "cd", table);
    CHECK_FALSE(cd.pre_131);
    CHECK(cd.differs_from_131.empty());
}

TEST_CASE("the built-in table knows the 1.2 profile and the English text levels", "[content][import]") {
    const c::EditionTable& table = c::builtin_edition_table();
    const auto it =
        std::ranges::find_if(table.profiles, [](const c::EditionProfile& p) { return p.id == "installed-1.2-en"; });
    REQUIRE(it != table.profiles.end());
    CHECK(it->pre_131);
    CHECK(it->english_texts == "1.2");
    for (const c::EditionProfile& p : table.profiles) {
        CHECK((p.pre_131 == (p.id == "cd-1.1" || p.id == "cd-1.30" || p.id == "installed-1.2-en")));
    }
    // The reference and English profiles the importer relies on exist.
    for (const std::string_view id : {c::kReferenceProfile, c::kEnglishInstallProfile}) {
        CHECK(std::ranges::any_of(table.profiles, [&](const c::EditionProfile& p) { return p.id == id; }));
    }
    // Every English text file has an official 1.31 hash in the table.
    for (const std::string_view n : c::english_text_files()) {
        CHECK(std::ranges::any_of(table.files, [&](const c::KnownFile& f) {
            return f.name == n && c::is_english_131_text(table, f.name, f.sha256);
        }));
    }
}

// ---- Linux and macOS locations (#33)
// ---------------------------------------------------------------------------------

TEST_CASE("unix_locations: the places of Linux and macOS", "[content][source]") {
    const fs::path home = "/home/u";
    const auto has = [](const std::vector<fs::path>& v, const fs::path& p) {
        return std::ranges::find(v, p) != v.end();
    };

    const c::Locations linux = c::unix_locations(home, {}, false);
    CHECK(has(linux.steam_roots, home / ".steam" / "steam"));
    CHECK(has(linux.steam_roots, home / ".local" / "share" / "Steam"));
    CHECK(has(linux.heroic_installed_files, home / ".config" / "heroic" / "gog_store" / "installed.json"));
    CHECK(has(linux.heroic_installed_files, home / ".var" / "app" / "com.heroicgameslauncher.hgl" / "config" /
                                                "heroic" / "gog_store" / "installed.json"));
    CHECK(has(linux.lutris_game_dirs, home / ".config" / "lutris" / "games"));
    CHECK(has(linux.lutris_game_dirs, home / ".var" / "app" / "net.lutris.Lutris" / "config" / "lutris" / "games"));
    CHECK(has(linux.wine_prefixes, home / ".wine"));
    CHECK(has(linux.wine_prefix_parents, home / "Games"));
    CHECK(has(linux.game_parents, home / "GOG Games"));
    CHECK_FALSE(has(linux.steam_roots, home / "Library" / "Application Support" / "Steam"));

    c::UnixEnvironment env;
    env.xdg_config_home = "/cfg";
    env.xdg_data_home = "/data";
    env.wineprefix = "/pfx";
    const c::Locations custom = c::unix_locations(home, env, false);
    CHECK(has(custom.heroic_installed_files, fs::path("/cfg") / "heroic" / "gog_store" / "installed.json"));
    CHECK(has(custom.steam_roots, fs::path("/data") / "Steam"));
    CHECK(has(custom.wine_prefixes, fs::path("/pfx")));

    const c::Locations mac = c::unix_locations(home, {}, true);
    CHECK(has(mac.steam_roots, home / "Library" / "Application Support" / "Steam"));
    CHECK(has(mac.heroic_installed_files,
              home / "Library" / "Application Support" / "heroic" / "gog_store" / "installed.json"));
    CHECK(has(mac.wine_prefix_parents, home / "Library" / "Application Support" / "CrossOver" / "Bottles"));
}

TEST_CASE("heroic installed.json and lutris game configs", "[content][source]") {
    const std::string heroic = R"({"installed":[
      {"appName":"1207661633","install_path":"/home/u/Games/Heroic/Master of Orion 2","platform":"windows","version":"1.40b"},
      {"install_path":"/home/u/Games/Heroic/Other","appName":"1111","platform":"windows"},
      {"install_path":"C:\\Games\\Moo\\","appName":"1207661633"}]})";
    const auto paths = c::parse_heroic_installed(heroic, c::kGogProductId);
    REQUIRE(paths.size() == 2);
    CHECK(c::to_utf8(paths[0]) == "/home/u/Games/Heroic/Master of Orion 2");
    CHECK(c::to_utf8(paths[1]) == "C:\\Games\\Moo\\");
    CHECK(c::parse_heroic_installed("not json", c::kGogProductId).empty());
    CHECK(c::parse_heroic_installed(R"({"installed":[]})", c::kGogProductId).empty());

    const std::string yml =
        "name: Master of Orion 2\nslug: master-of-orion-2\nservice: gog\nservice_id: '1207661633'\n"
        "game:\n  exe: /home/u/Games/gog/moo2/drive_c/GOG Games/Master of Orion 2/DOSBOX/DOSBox.exe\n"
        "  prefix: \"/home/u/Games/gog/moo2\"\n";
    const c::LutrisGame g = c::parse_lutris_game(yml);
    CHECK(g.is_moo2);
    REQUIRE(g.paths.size() == 2);
    CHECK(c::to_utf8(g.paths[1]) == "/home/u/Games/gog/moo2");
    CHECK_FALSE(
        c::parse_lutris_game("name: Master of Orion\nslug: master-of-orion\ngame:\n  exe: /x/moo.exe\n").is_moo2);
    CHECK(c::looks_like_moo2("Master of Orion 2"));
    CHECK(c::looks_like_moo2("master-of-orion-ii"));
    CHECK(c::looks_like_moo2("MOO2"));
    CHECK_FALSE(c::looks_like_moo2("Master of Orion"));
    CHECK_FALSE(c::looks_like_moo2("Master of Orion 3"));
}

TEST_CASE("discover: Heroic, Lutris, Wine prefix and unpack folders", "[content][source]") {
    const fs::path root = scratch("unix");
    const auto game = [&](const fs::path& dir) { write_file(dir / "FONTS.LBX", "x"); };
    const auto locations = [&] {
        c::Locations w = c::unix_locations(root / "home", {}, false);
        w.steam_roots.clear();
        return w;
    };

    SECTION("Heroic") {
        game(root / "elsewhere" / "Orion");  // the name does not matter: the app id does
        write_file(root / "home" / ".config" / "heroic" / "gog_store" / "installed.json",
                   "{\"installed\":[{\"appName\":\"1207661633\",\"install_path\":\"" +
                       json_escaped(root / "elsewhere" / "Orion") + "\"}]}");
        REQUIRE(olog::init({.levels = "debug", .read_env = false}));
        const auto found = c::discover_sources(locations());
        REQUIRE(found.size() == 1);
        CHECK(found[0].kind == c::SourceKind::gog);
        CHECK(found[0].note.find("Heroic") != std::string::npos);
        // From then on the log leaves its folder out (#1400).
        OPENMOO2_LOG_INFO("test", "checked '{}'", olog::path_str(found[0].root));
        CHECK(olog::recent_lines().back().ends_with("checked 'Orion'"));
        olog::shutdown();
    }
    SECTION("Lutris: the folder above the DOSBox executable") {
        const fs::path g = root / "home" / "Games" / "gog" / "moo2" / "drive_c" / "GOG Games" / "Master of Orion 2";
        game(g);
        write_file(root / "home" / ".config" / "lutris" / "games" / "moo2-1.yml",
                   "name: Master of Orion 2\nslug: master-of-orion-2\ngame:\n  exe: " +
                       c::to_utf8(g / "DOSBOX" / "DOSBox.exe") + "\n");
        write_file(root / "home" / ".config" / "lutris" / "games" / "other.yml",
                   "name: Something\nslug: something\ngame:\n  exe: " + c::to_utf8(g / "x.exe") + "\n");
        const auto found = c::discover_sources(locations());
        REQUIRE_FALSE(found.empty());
        CHECK(found[0].root == g);
        CHECK(found[0].note.find("Lutris") != std::string::npos);
        CHECK(found.size() == 1);  // the Wine prefix below ~/Games holds the same folder: listed once
    }
    SECTION("a plain Wine prefix and ~/.wine") {
        game(root / "home" / ".wine" / "drive_c" / "GOG Games" / "Master of Orion II");
        game(root / "home" / ".wine" / "drive_c" / "GOG Games" / "Master of Orion");  // the first game: not ours
        const auto found = c::discover_sources(locations());
        REQUIRE(found.size() == 1);
        CHECK(found[0].root == root / "home" / ".wine" / "drive_c" / "GOG Games" / "Master of Orion II");
        CHECK(found[0].note.find("Wine") != std::string::npos);
    }
    SECTION("a prefix two levels below ~/Games and a GOG info file") {
        game(root / "home" / "Games" / "gog" / "x" / "drive_c" / "GOG Games" / "Orion");
        write_file(
            root / "home" / "Games" / "gog" / "x" / "drive_c" / "GOG Games" / "Orion" / "goggame-1207661633.info",
            "{}");
        const auto found = c::discover_sources(locations());
        REQUIRE(found.size() == 1);
    }
    SECTION("an unpack folder") {
        game(root / "home" / "GOG Games" / "Master of Orion 2");
        const auto found = c::discover_sources(locations());
        REQUIRE(found.size() == 1);
        CHECK(found[0].kind == c::SourceKind::gog);
    }
    SECTION("nothing there") {
        CHECK(c::discover_sources(locations()).empty());
    }
}

TEST_CASE("tool: import detect and run with a disc image", "[cli][import][disc]") {
    const fs::path root = scratch("cli");
    make_folder(root / "cd", false, 0);
    t::write_bytes(root / "cd.iso", t::build_iso(disc_files_of(root / "cd")));
    const std::string iso = c::to_utf8(root / "cd.iso");
    const std::string data = c::to_utf8(root / "data");
    const std::string tmp = c::to_utf8(root / "scratch");
    const auto run_tool = [](const std::vector<std::string>& args) {
        std::ostringstream out;
        std::ostringstream err;
        std::streambuf* old = std::cerr.rdbuf(err.rdbuf());
        const std::vector<std::string_view> views(args.begin(), args.end());
        const int code = openmoo2::cli::Tool{}.run(views, out, err);
        std::cerr.rdbuf(old);
        return std::pair<int, std::string>{code, out.str()};
    };
    const auto det = run_tool({"--json", "import", "detect", "--source", iso, "--scratch-dir", tmp});
    CHECK(det.first == 0);
    CHECK(det.second.find("\"source.1.kind\": \"disc-image\"") != std::string::npos);
    CHECK(det.second.find("disc image") != std::string::npos);
    const auto run = run_tool(
        {"--json", "import", "run", "--source", iso, "--data-dir", data, "--scratch-dir", tmp, "--allow-unknown"});
    CHECK(run.first == 0);
    CHECK(run.second.find("\"english_texts\": \"unknown\"") != std::string::npos);
    CHECK(run.second.find("\"source_kind\": \"disc-image\"") != std::string::npos);
    CHECK(fs::exists(root / "data" / "FONTS.LBX"));
    CHECK(fs::is_empty(root / "scratch"));
    const auto bad = run_tool({"--json", "import", "detect", "--source", c::to_utf8(root / "x.nrg")});
    CHECK(bad.first != 0);
}
