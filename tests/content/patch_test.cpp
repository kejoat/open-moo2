// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the official 1.31 patch archives as import sources, the German 1.31 texts and the one-time Classic
// warning (issue #63). All fixtures are synthetic: dummy files, zip archives built in the test and a test edition
// table with fake hashes.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>

#include "../formats/synthetic_disc.hpp"
#include "../formats/synthetic_zip.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/sha256.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;
namespace t = openmoo2::test;

namespace {

// A fresh scratch folder and file helpers.
fs::path scratch(const std::string& name) {
    const fs::path p = t::unique_root("moo2-patch-" + name);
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
           std::to_string(variant) + std::string(300 + name.size(), 'z');
}

// Profiles: 0 CD (1.30 texts), 1 English install (1.31), 2 English patch, 3 German patch. Text variants: 0 = CD
// (1.30), 1 = official 1.31 English, 2 = official 1.31 German.
c::EditionTable patch_table() {
    c::EditionTable table;
    table.profiles = {{"cd-1.31", "Fake CD", "fr", "1.30", false},
                      {"installed-1.31-en", "Fake English", "en", "1.31", false},
                      {"patch-1.31-en", "Fake English patch", "en", "1.31", false},
                      {"patch-1.31-de", "Fake German patch", "de", "", false}};
    std::vector<std::string> names{"FONTS.LBX", "ONLYCD.LBX", "HGSTRNGS.LBX", "GER_HELP.LBX"};
    for (const std::string_view n : c::english_text_files()) {
        names.emplace_back(n);
    }
    const auto add = [&](const std::string& n, int variant, std::uint32_t mask) {
        table.files.push_back({n, dummy(n, variant).size(), openmoo2::sha256_hex(dummy(n, variant)), mask});
    };
    for (const std::string& n : names) {
        if (std::ranges::find(c::english_text_files(), n) != c::english_text_files().end()) {
            add(n, 0, 0x1);
            add(n, 1, 0x2 | (n == "HESTRNGS.LBX" || n == "HELP.LBX" ? 0x4U : 0U));
        } else if (std::ranges::find(c::german_text_files(), n) != c::german_text_files().end()) {
            add(n, 0, 0x1);
            add(n, 2, 0x8);
        } else if (n == "ONLYCD.LBX") {
            add(n, 0, 0x1);
        } else {
            add(n, 0, 0xF);
        }
    }
    return table;
}

// A box CD folder: 1.30 texts (English and German).
void make_cd(const fs::path& dir) {
    for (const std::string n : {"FONTS.LBX", "ONLYCD.LBX", "HGSTRNGS.LBX", "GER_HELP.LBX"}) {
        write_file(dir / n, dummy(n, 0));
    }
    for (const std::string_view n : c::english_text_files()) {
        write_file(dir / std::string(n), dummy(std::string(n), 0));
    }
}

// The entries of a made-up English patch archive.
std::vector<t::ZipItem> english_patch_items() {
    return {{"HESTRNGS.LBX", t::bytes_of(dummy("HESTRNGS.LBX", 1)), {}},
            {"HELP.LBX", t::bytes_of(dummy("HELP.LBX", 1)), {}},
            {"FONTS.LBX", t::bytes_of(dummy("FONTS.LBX", 0)), {}},
            {"ORION2.EXE", t::bytes_of("an executable that is never extracted"), {}},
            {"README.TXT", t::bytes_of("readme"), {}}};
}

}  // namespace

TEST_CASE("prepare_source: a patch archive is extracted (LBX only) and cleaned up", "[content][patch]") {
    const fs::path root = scratch("prep");
    t::write_bytes(root / "patch.zip", t::build_zip(english_patch_items()));
    c::PrepareOptions po;
    po.scratch_dir = root / "scratch";
    fs::path staged;
    {
        const c::PreparedSource p = c::prepare_source(root / "patch.zip", po);
        staged = p.root;
        CHECK(p.from_archive);
        CHECK(p.label.find("patch archive") != std::string::npos);
        CHECK(read_file(p.root / "HESTRNGS.LBX") == dummy("HESTRNGS.LBX", 1));
        CHECK_FALSE(fs::exists(p.root / "ORION2.EXE"));  // executables are never extracted
        CHECK_FALSE(fs::exists(p.root / "README.TXT"));
    }
    CHECK_FALSE(fs::exists(staged));
    CHECK(c::is_patch_archive_path("X/Patch.ZIP"));

    SECTION("a zip in a sub folder of the archive, case of names") {
        t::write_bytes(root / "sub.zip", t::build_zip({{"patch/hestrngs.lbx", t::bytes_of("x"), {}}}));
        const c::PreparedSource p = c::prepare_source(root / "sub.zip", po);
        CHECK(fs::exists(p.root / "HESTRNGS.LBX"));
    }
    SECTION("more than a copy of the game has is refused before anything is written (#1050)") {
        c::PrepareOptions little = po;
        little.most_bytes = 10;  // the three archives of the patch have more
        std::string text;
        try {
            (void)c::prepare_source(root / "patch.zip", little);
        } catch (const c::ImportError& e) {
            text = e.what();
            CHECK(e.code() == "archive-invalid");
        }
        CHECK(text.find("3 files") != std::string::npos);
        std::vector<t::ZipItem> many;
        for (std::size_t k = 0; k <= c::kMostUnpackedFiles; ++k) {
            many.push_back({"F" + std::to_string(k) + ".LBX", t::bytes_of("x"), {}});
        }
        t::write_bytes(root / "many.zip", t::build_zip(many));
        CHECK_THROWS_AS(c::prepare_source(root / "many.zip", po), c::ImportError);
        CHECK((!fs::exists(root / "scratch") || fs::is_empty(root / "scratch")));
        many.pop_back();
        t::write_bytes(root / "many.zip", t::build_zip(many));
        CHECK_NOTHROW(c::prepare_source(root / "many.zip", po));
    }
    SECTION("errors name the archive") {
        t::write_bytes(root / "empty.zip", t::build_zip({{"README.TXT", t::bytes_of("x"), {}}}));
        try {
            (void)c::prepare_source(root / "empty.zip", po);
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "no-game-data");
        }
        t::write_bytes(root / "junk.zip", std::vector<std::uint8_t>(300, 7));
        try {
            (void)c::prepare_source(root / "junk.zip", po);
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "archive-invalid");
            CHECK(std::string(e.what()).find("junk.zip") != std::string::npos);
        }
        t::write_bytes(root / "crc.zip", t::build_zip({{"A.LBX", t::bytes_of("data"), {}}}, 1));
        try {
            (void)c::prepare_source(root / "crc.zip", po);
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "archive-invalid");
        }
        CHECK(fs::is_empty(root / "scratch"));
    }
}

TEST_CASE("import: the English 1.31 texts from a patch archive or its folder", "[content][patch]") {
    const fs::path root = scratch("en");
    const c::EditionTable table = patch_table();
    make_cd(root / "cd");
    t::write_bytes(root / "patch.zip", t::build_zip(english_patch_items()));
    fs::create_directories(root / "patch-folder");
    write_file(root / "patch-folder" / "HESTRNGS.LBX", dummy("HESTRNGS.LBX", 1));
    write_file(root / "patch-folder" / "HELP.LBX", dummy("HELP.LBX", 1));

    c::ImportOptions opt;
    opt.source = root / "cd";
    opt.data_dir = root / "data";
    opt.scratch_dir = root / "scratch";

    SECTION("the patch alone does not make the texts 1.31 here: the fake patch lacks four files") {
        opt.text_sources = {root / "patch.zip"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.text_files_replaced == std::vector<std::string>{"HELP.LBX", "HESTRNGS.LBX"});
        CHECK(r.english_texts == "1.30");  // IFONTS, WARNING, INSTALL, FILEDATA of the fake CD are not 1.31 ones
        CHECK(r.classic_texts_warning);
        CHECK(r.text_source.find("patch archive") != std::string::npos);
        CHECK(read_file(root / "data" / "HESTRNGS.LBX") == dummy("HESTRNGS.LBX", 1));
        CHECK(read_file(root / "data" / "IFONTS.LBX") == dummy("IFONTS.LBX", 0));
        CHECK_FALSE(fs::exists(root / "data" / "ORION2.EXE"));
        CHECK(fs::is_empty(root / "scratch"));
    }
    SECTION("an English install and the patch together give the exact 1.31 texts and say where each came from") {
        make_cd(root / "en");  // reuse as folder, then give it the 1.31 variants of the four other files
        for (const char* n : {"IFONTS.LBX", "WARNING.LBX", "INSTALL.LBX", "FILEDATA.LBX"}) {
            write_file(root / "en" / n, dummy(n, 1));
        }
        write_file(root / "en" / "HESTRNGS.LBX", "not the official one");
        write_file(root / "en" / "HELP.LBX", "not the official one");
        opt.text_sources = {root / "patch-folder", root / "en"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.english_texts == "1.31");
        CHECK_FALSE(r.classic_texts_warning);
        CHECK(r.text_files_replaced.size() == 6);
        CHECK(r.english_texts_source.find("patch-folder") != std::string::npos);
        CHECK(r.english_texts_source.find((root / "en").filename().string()) != std::string::npos);
    }
    SECTION("a patch is no game: as the main source it is refused") {
        opt.source = root / "patch.zip";
        opt.text_sources.clear();
        try {
            (void)c::import_data(opt, table);
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.code() == "patch-only-source");
            CHECK(std::string(e.what()).find("patch.zip") != std::string::npos);
        }
        CHECK_FALSE(fs::exists(root / "data" / "import-manifest.json"));
    }
}

TEST_CASE("import: a patch with nothing still needed is a note, not a failure (#83)", "[content][patch]") {
    const fs::path root = scratch("nothing");
    c::EditionTable table = patch_table();
    for (const char* n : {"HESTRNGS.LBX", "HELP.LBX"}) {  // the box CD carries the official variant of these two
        table.files.push_back({n, dummy(n, 1).size(), openmoo2::sha256_hex(dummy(n, 1)), 0x1});
    }
    make_cd(root / "cd");
    // A main source whose two string/help files are already the official ones (like a German 1.30 box CD).
    write_file(root / "cd" / "HESTRNGS.LBX", dummy("HESTRNGS.LBX", 1));
    write_file(root / "cd" / "HELP.LBX", dummy("HELP.LBX", 1));
    t::write_bytes(root / "patch.zip", t::build_zip(english_patch_items()));
    c::ImportOptions opt;
    opt.source = root / "cd";
    opt.data_dir = root / "data";
    opt.scratch_dir = root / "scratch";
    opt.text_sources = {root / "patch.zip"};
    const c::ImportResult r = c::import_data(opt, table);
    CHECK(r.text_files_replaced.empty());
    CHECK(r.english_texts == "1.30");  // the four other files still are 1.30
    bool noted = false;
    for (const std::string& n : r.notes) {
        CHECK(n.find("could not use") == std::string::npos);
        noted = noted || n.find("none of the text files still missing") != std::string::npos;
    }
    CHECK(noted);
    // #95: the patch was given, so the note must not suggest it again; it names the files still missing.
    CHECK(r.english_texts_note.find("patch") == std::string::npos);
    CHECK(r.english_texts_note.find("none of the given sources") != std::string::npos);
}

TEST_CASE("import: the German 1.31 texts from the German patch", "[content][patch]") {
    const fs::path root = scratch("de");
    const c::EditionTable table = patch_table();
    make_cd(root / "cd");
    t::write_bytes(root / "de.zip", t::build_zip({{"HGSTRNGS.LBX", t::bytes_of(dummy("HGSTRNGS.LBX", 2)), {}},
                                                  {"GER_HELP.LBX", t::bytes_of(dummy("GER_HELP.LBX", 2)), {}},
                                                  {"ORION2.EXE", t::bytes_of("exe"), {}}}));
    c::ImportOptions opt;
    opt.source = root / "cd";
    opt.data_dir = root / "data";
    opt.scratch_dir = root / "scratch";

    SECTION("without it: 1.30 German texts and a note") {
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.german_texts == "1.30");
        REQUIRE_FALSE(r.notes.empty());
        CHECK(r.notes.back().find("HGSTRNGS.LBX") != std::string::npos);
    }
    SECTION("with it: both German files replaced, the English ones untouched") {
        opt.text_sources = {root / "de.zip"};
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.german_texts == "1.31");
        CHECK(r.german_texts_source.find("de.zip") != std::string::npos);
        CHECK(read_file(root / "data" / "GER_HELP.LBX") == dummy("GER_HELP.LBX", 2));
        CHECK(read_file(root / "data" / "HELP.LBX") == dummy("HELP.LBX", 0));
        CHECK(r.english_texts == "1.30");
    }
    SECTION("an English game without German files gets none and no German note") {
        fs::remove(root / "cd" / "HGSTRNGS.LBX");
        fs::remove(root / "cd" / "GER_HELP.LBX");
        opt.text_sources = {root / "de.zip"};
        opt.allow_unknown = true;
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.german_texts.empty());
        CHECK_FALSE(fs::exists(root / "data" / "HGSTRNGS.LBX"));
    }
}

TEST_CASE("the one-time Classic warning about 1.30 English texts", "[content][patch][warning]") {
    const fs::path root = scratch("warn");
    const c::EditionTable table = patch_table();
    make_cd(root / "cd");
    c::ImportOptions opt;
    opt.source = root / "cd";
    opt.data_dir = root / "data";
    opt.scratch_dir = root / "scratch";

    const c::ImportResult r = c::import_data(opt, table);
    REQUIRE(r.classic_texts_warning);
    CHECK(c::classic_texts_warning_pending(root / "data"));
    const auto en = c::take_classic_texts_warning(root / "data", c::UiLanguage::en);
    REQUIRE(en.has_value());
    CHECK(en->find("1.30") != std::string::npos);
    CHECK(en->find("1.31 patch") != std::string::npos);
    CHECK(en->find("http") == std::string::npos);  // no URL in the message
    CHECK_FALSE(c::classic_texts_warning_pending(root / "data"));
    CHECK_FALSE(c::take_classic_texts_warning(root / "data", c::UiLanguage::en).has_value());  // once only

    const std::string de = c::classic_texts_warning_text(c::UiLanguage::de, "1.30");
    CHECK(de.find("Patch 1.31") != std::string::npos);
    CHECK(de.find("französische") != std::string::npos);  // real umlauts (#511)
    CHECK(de.find("Für die") != std::string::npos);
    CHECK(de != *en);

    // A version that is not known is not put into the sentence (#521).
    for (const auto language : {c::UiLanguage::en, c::UiLanguage::de}) {
        const std::string unknown = c::classic_texts_warning_text(language, "unknown");
        CHECK(unknown.find("unknown") == std::string::npos);
        CHECK(unknown.find("1.31") != std::string::npos);
        CHECK(unknown == c::classic_texts_warning_text(language, ""));
    }
    CHECK(c::classic_texts_warning_text(c::UiLanguage::en, "unknown").find("not known") != std::string::npos);
    CHECK(c::classic_texts_warning_text(c::UiLanguage::de, "unknown").find("nicht bekannt") != std::string::npos);

    // 1.31 texts: no warning, and the "shown" mark is forgotten so a later downgrade warns again.
    for (const std::string_view n : c::english_text_files()) {
        write_file(root / "en" / std::string(n), dummy(std::string(n), 1));
    }
    write_file(root / "en" / "FONTS.LBX", dummy("FONTS.LBX", 0));
    opt.text_sources = {root / "en"};
    const c::ImportResult good = c::import_data(opt, table);
    CHECK(good.english_texts == "1.31");
    CHECK_FALSE(good.classic_texts_warning);
    CHECK_FALSE(c::take_classic_texts_warning(root / "data", c::UiLanguage::en).has_value());
    opt.text_sources.clear();
    (void)c::import_data(opt, table);
    CHECK(c::classic_texts_warning_pending(root / "data"));

    CHECK_FALSE(c::take_classic_texts_warning(root / "nothing", c::UiLanguage::en).has_value());  // no manifest
}
