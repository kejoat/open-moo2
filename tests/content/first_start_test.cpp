// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of what the first start needs from the content layer (#292): portable mode, the state of a data folder, discs
// in drives and the read-only check of a source. All fixtures are synthetic.
#include "openmoo2/content/first_start.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>

#include "../app/first_start_fixture.hpp"
#include "../variable.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;

TEST_CASE("portable mode: portable.txt next to the program means userdata beside it", "[content][first-start]") {
    const fs::path root = fx::scratch("portable");
    CHECK(c::portable_root(root).empty());
    fx::write_file(root / "portable.txt", "portable");
    CHECK(c::portable_root(root) == root / "userdata");
    CHECK(c::portable_root(fs::path{}).empty());
    // A folder named portable.txt does not count.
    fs::remove(root / "portable.txt");
    fs::create_directories(root / "portable.txt");
    CHECK(c::portable_root(root).empty());
}

// The variables as the start program of an AppImage sets them; every program started from it inherits them.
TEST_CASE("portable mode: out of an AppImage the place of the package counts (#1580)", "[content][first-start]") {
    const fs::path root = fx::scratch("portable-package");
    const fs::path mount = root / "mount";
    const fs::path stick = root / "stick";
    const fs::path inside = mount / "usr" / "bin";
    fs::create_directories(inside);
    fx::write_file(stick / "portable.txt", "portable");
    const std::string package = c::to_utf8(stick / "OpenMOO2.AppImage");
    const std::string appdir = c::to_utf8(mount);
    CHECK(c::runs_in_appimage(inside, appdir));
    CHECK(c::placed_dir(inside, package, appdir) == stick);
    CHECK(c::portable_root(c::placed_dir(inside, package, appdir)) == stick / "userdata");
    // Another program, started from an editor or a terminal that is an AppImage.
    const fs::path own = root / "own";
    fs::create_directories(own);
    CHECK_FALSE(c::runs_in_appimage(own, appdir));
    CHECK(c::placed_dir(own, package, appdir) == own);
    // No AppImage at all, and one that somebody has unpacked.
    CHECK_FALSE(c::runs_in_appimage(inside, ""));
    CHECK(c::placed_dir(inside, "", "") == inside);
    CHECK(c::placed_dir(inside, "", appdir) == inside);
    CHECK(c::placed_dir({}, package, appdir).empty());
}

#if !defined(_WIN32)
TEST_CASE("data folder: a relative XDG folder is ignored (#1583)", "[content][first-start]") {
    const openmoo2::test::Variable none("OPENMOO2_DATA_DIR", "");
    const openmoo2::test::Variable home("HOME", "/made/up");
    std::string usual;
    {
        const openmoo2::test::Variable unset("XDG_DATA_HOME", "");
        usual = c::to_utf8(c::default_data_dir());
        CHECK(usual.starts_with("/made/up/"));
    }
    {
        const openmoo2::test::Variable relative("XDG_DATA_HOME", "data/of/mine");
        CHECK(c::to_utf8(c::default_data_dir()) == usual);
    }
    const openmoo2::test::Variable full("XDG_DATA_HOME", "/data/of/mine");
    CHECK(c::to_utf8(c::default_data_dir()) == "/data/of/mine/OpenMOO2/data");
}
#endif

TEST_CASE("data state: empty, unfinished and usable", "[content][first-start]") {
    const fs::path root = fx::scratch("state");
    CHECK(c::data_state(root / "nothing") == c::DataState::no_data);
    CHECK(c::data_state(root) == c::DataState::no_data);
    fx::make_game(root / "data");
    CHECK(c::data_state(root / "data") == c::DataState::unfinished);
    CHECK(c::data_state(root / "data", false) == c::DataState::usable);
    const c::EditionTable table = fx::fake_table();
    c::ImportOptions io;
    io.source = root / "data";
    io.data_dir = root / "imported";
    (void)c::import_data(io, table);
    CHECK(c::data_state(root / "imported") == c::DataState::usable);
    // The mark of a stopped import counts in a folder of the settings file, too (#1304).
    fx::write_file(root / "data" / c::kUnfinishedName, "stopped");
    CHECK(c::data_state(root / "data", false) == c::DataState::unfinished);
}

TEST_CASE("mounts: a user's own folder below the folder for media is no disc (#1310)", "[content][first-start]") {
    const fs::path root = fx::scratch("mounts");
    fx::make_game(root / "media" / "user" / "DISC");
    fs::create_directories(root / "media" / "OTHER");
    fx::write_file(root / "media" / "note.txt", "x");
    const auto mounts = c::mounts_below({root / "media", root / "media" / "user", root / "nothing"});
    CHECK(mounts.size() == 2);  // OTHER and user/DISC
    const auto found = c::drives_among(mounts);
    REQUIRE(found.size() == 1);
    CHECK(found[0].root == root / "media" / "user" / "DISC");
}

TEST_CASE("drives: only mounts that hold game files are listed", "[content][first-start]") {
    const fs::path root = fx::scratch("drives");
    fx::make_game(root / "disc");
    fs::create_directories(root / "empty");
    fx::write_file(root / "music" / "song.mp3", "x");
    const auto found = c::drives_among({root / "disc", root / "empty", root / "music", root / "missing"});
    REQUIRE(found.size() == 1);
    CHECK(found[0].root == root / "disc");
    CHECK(c::drives_among({}).empty());
}

TEST_CASE("disc image: a stop does not wait for the end of a large file (#2536)", "[content][first-start]") {
    const fs::path root = fx::scratch("large-file");
    const std::string head = fx::dummy("FONTS.LBX");
    std::vector<openmoo2::test::DiscFile> files;
    files.push_back({"FONTS.LBX", openmoo2::test::bytes_of(head + std::string(std::size_t{5} << 20U, 'x'))});
    openmoo2::test::write_bytes(root / "game.iso", openmoo2::test::build_iso(files));
    c::PrepareOptions options;
    options.scratch_dir = root / "scratch";
    fs::create_directories(options.scratch_dir);
    int asked = 0;
    options.on_file = [&asked](std::string_view) {
        if (++asked == 3) {
            throw c::ImportError("cancelled", "stopped");
        }
    };
    std::string code = "none";
    try {
        (void)c::prepare_source(root / "game.iso", options);
    } catch (const c::ImportError& e) {
        code = e.code();
    }
    CHECK(code == "cancelled");
    CHECK(asked == 3);
    CHECK(fs::is_empty(root / "scratch"));  // nothing of it stays
}

TEST_CASE("check source: ready, incomplete, unknown and unreadable copies", "[content][first-start]") {
    const fs::path root = fx::scratch("check");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "good");
    fx::make_game(root / "partial", "HGSTRNGS");
    fx::write_file(root / "junk" / "FONTS.LBX", "this is not the game");
    fx::write_file(root / "junk" / "OTHER.LBX", "neither is this");

    const c::SourceCheck good = c::check_source({c::SourceKind::folder, root / "good", "test"}, table);
    REQUIRE(good.readable);
    CHECK(good.importable());
    CHECK(good.detection.match == c::Match::exact);
    CHECK(good.detection.edition_id == "fake-a");
    CHECK(good.missing.empty());

    const c::SourceCheck partial = c::check_source({c::SourceKind::folder, root / "partial", "test"}, table);
    REQUIRE(partial.readable);
    CHECK_FALSE(partial.importable());
    CHECK(partial.detection.match == c::Match::incomplete);
    REQUIRE(partial.missing.size() == 1);
    CHECK(partial.missing[0] == "HGSTRNGS.LBX");

    const c::SourceCheck junk = c::check_source({c::SourceKind::folder, root / "junk", "test"}, table);
    REQUIRE(junk.readable);
    CHECK_FALSE(junk.importable());
    CHECK(junk.detection.match == c::Match::unknown);

    const c::SourceCheck gone = c::check_source({c::SourceKind::folder, root / "gone", "test"}, table);
    CHECK_FALSE(gone.readable);
    CHECK(gone.error_code == "source-not-found");
    CHECK(gone.error.find("gone") != std::string::npos);

    // The player's copy is only read: nothing changed.
    CHECK(c::hash_file(root / "good" / "FONTS.LBX") == openmoo2::sha256_hex(fx::dummy("FONTS.LBX")));
}

TEST_CASE("check source: a disc image is read through a scratch folder that is removed again",
          "[content][first-start]") {
    const fs::path root = fx::scratch("check-iso");
    const c::EditionTable table = fx::fake_table();
    fx::make_disc_image(root / "game.iso");
    c::PrepareOptions po;
    po.scratch_dir = root / "scratch";
    fs::create_directories(po.scratch_dir);
    {
        const c::SourceCheck r = c::check_source({c::SourceKind::disc_image, root / "game.iso", "test"}, table, po);
        REQUIRE(r.readable);
        CHECK(r.importable());
        CHECK(r.label.find("game.iso") != std::string::npos);
        CHECK_FALSE(fs::is_empty(po.scratch_dir));  // kept for the import: the image is read once
    }
    CHECK(fs::is_empty(po.scratch_dir));  // and gone with the result
    const c::SourceCheck broken = c::check_source({c::SourceKind::disc_image, root / "nothing.iso", "test"}, table, po);
    CHECK_FALSE(broken.readable);
    CHECK_FALSE(broken.error.empty());
}

TEST_CASE("first start: what a killed import has unpacked goes before the next image is unpacked (#1531)",
          "[content][first-start]") {
    const auto root = openmoo2::test::unique_root("moo2-first-start-scratch");
    fs::remove_all(root);
    fs::create_directories(root);
    const auto table = fx::fake_table();
    fx::make_disc_image(root / "game.iso");
    c::PrepareOptions po;
    po.scratch_dir = root / "scratch";
    const auto leave = [&](const std::string& name, int hours) {
        fs::create_directories(po.scratch_dir / name / "SUB");
        std::ofstream(po.scratch_dir / name / "SUB" / "A.LBX") << "x";
        fs::last_write_time(po.scratch_dir / name, fs::file_time_type::clock::now() - std::chrono::hours(hours));
    };
    leave("openmoo2-disc-1", 48);
    leave("openmoo2-patch-1", 48);
    leave("openmoo2-disc-2", 2);  // may belong to a program that runs now
    leave("somebody-else", 48);
    const c::SourceCheck r = c::check_source({c::SourceKind::disc_image, root / "game.iso", "test"}, table, po);
    REQUIRE(r.readable);
    CHECK_FALSE(fs::exists(po.scratch_dir / "openmoo2-disc-1"));
    CHECK_FALSE(fs::exists(po.scratch_dir / "openmoo2-patch-1"));
    CHECK(fs::exists(po.scratch_dir / "openmoo2-disc-2" / "SUB" / "A.LBX"));
    CHECK(fs::exists(po.scratch_dir / "somebody-else" / "SUB" / "A.LBX"));
}
