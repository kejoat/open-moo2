// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the disc image readers (issue #32). All images are built in the test (no game data).
#include "openmoo2/formats/disc.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/core/utf8.hpp"
#include "synthetic_disc.hpp"

namespace fs = std::filesystem;
using namespace openmoo2::formats;
using namespace openmoo2::test;

namespace {

// Made-up files, one of them larger than a sector.
std::vector<DiscFile> sample_files() {
    std::vector<std::uint8_t> big(5000);
    for (std::size_t i = 0; i < big.size(); ++i) {
        big[i] = static_cast<std::uint8_t>(i * 7);
    }
    return {{"README.TXT", bytes_of("hello disc")},
            {"MPS/ORION2/FONTS.LBX", big},
            {"MPS/ORION2/HELP.LBX", bytes_of("help data")},
            {"MPS/SETUP.EXE", bytes_of("not game data")}};
}

// Opens `path`, lists the files and checks the content of the big one; returns the file count.
std::size_t check_sample(const fs::path& path, SectorMode expected_mode) {
    auto image = open_disc_image(path);
    REQUIRE(image.has_value());
    CHECK(image->track().mode == expected_mode);
    auto iso = Iso9660::open(*image);
    REQUIRE(iso.has_value());
    CHECK(iso->volume_id() == "MOO2TEST");
    auto files = iso->list_files();
    REQUIRE(files.has_value());
    const auto it =
        std::find_if(files->begin(), files->end(), [](const IsoFile& f) { return f.path == "MPS/ORION2/FONTS.LBX"; });
    REQUIRE(it != files->end());
    CHECK(it->size == 5000);
    std::vector<std::uint8_t> got(5000);
    REQUIRE_FALSE(iso->read_file(*it, 0, got).has_value());
    CHECK(got == sample_files()[1].data);
    std::vector<std::uint8_t> part(100);
    REQUIRE_FALSE(iso->read_file(*it, 2000, part).has_value());  // crosses a sector boundary
    CHECK(std::equal(part.begin(), part.end(), got.begin() + 2000));
    return files->size();
}

}  // namespace

TEST_CASE("disc: plain ISO", "[formats][disc]") {
    const fs::path dir = unique_root("moo2-disc-iso");
    const auto iso = build_iso(sample_files());
    write_bytes(dir / "game.iso", iso);
    CHECK(check_sample(dir / "game.iso", SectorMode::cooked) == 4);
    write_bytes(dir / "UPPER.ISO", iso);
    CHECK(check_sample(dir / "UPPER.ISO", SectorMode::cooked) == 4);  // extension in any letter case
}

TEST_CASE("disc: raw BIN with and without a cue sheet", "[formats][disc]") {
    const fs::path dir = unique_root("moo2-disc-bin");
    const auto iso = build_iso(sample_files());
    SECTION("MODE1/2352 sniffed") {
        write_bytes(dir / "a.bin", to_raw(iso, 1));
        CHECK(check_sample(dir / "a.bin", SectorMode::mode1_raw) == 4);
    }
    SECTION("MODE1/2352 with a cue sheet") {
        write_bytes(dir / "a.bin", to_raw(iso, 1));
        write_text(dir / "a.cue", "FILE \"a.bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n");
        CHECK(check_sample(dir / "a.cue", SectorMode::mode1_raw) == 4);
        CHECK(check_sample(dir / "a.bin", SectorMode::mode1_raw) == 4);  // finds the sheet next to it
    }
    SECTION("MODE1/2352 with the pregap stored in the image") {
        write_bytes(dir / "a.bin", to_raw(iso, 1, 150));
        write_text(dir / "a.cue",
                   "FILE \"a.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n");
        CHECK(check_sample(dir / "a.cue", SectorMode::mode1_raw) == 4);
    }
    SECTION("MODE2/2352 form 1") {
        write_bytes(dir / "m2.bin", to_raw(iso, 2));
        CHECK(check_sample(dir / "m2.bin", SectorMode::mode2_raw) == 4);
        write_text(dir / "m2.cue", "FILE m2.bin BINARY\nTRACK 1 MODE2/2352\nINDEX 01 00:00:00\n");
        CHECK(check_sample(dir / "m2.cue", SectorMode::mode2_raw) == 4);
    }
    SECTION("2448-byte sectors (subchannel appended)") {
        write_bytes(dir / "s.bin", to_raw(iso, 1, 0, 2448));
        CHECK(check_sample(dir / "s.bin", SectorMode::mode1_raw) == 4);
    }
    SECTION("MODE1/2048 cue sheet over a plain ISO") {
        write_bytes(dir / "c.bin", iso);
        write_text(dir / "c.cue", "FILE \"c.bin\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\n");
        CHECK(check_sample(dir / "c.cue", SectorMode::cooked) == 4);
    }
    SECTION("the sheet names a Windows path and an audio track follows") {
        write_bytes(dir / "w.bin", to_raw(iso, 1));
        write_text(dir / "w.cue",
                   "FILE \"C:\\images\\w.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n"
                   "FILE \"w2.wav\" WAVE\nTRACK 02 AUDIO\nINDEX 01 00:00:00\n");
        CHECK(check_sample(dir / "w.cue", SectorMode::mode1_raw) == 4);
    }
    SECTION("the image was renamed after the sheet was written") {
        write_bytes(dir / "game.bin", to_raw(iso, 1));
        write_text(dir / "game.cue", "FILE \"old name.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
        CHECK(check_sample(dir / "game.cue", SectorMode::mode1_raw) == 4);
        // The name with an umlaut in the old encoding of Windows, in UTF-8, and as bytes that are neither (#1049).
        for (const std::string_view name : {"M\xFCller.bin", "M\xC3\xBCller.bin", "\xED\xA0\x80.bin"}) {
            write_text(dir / "game.cue",
                       "FILE \"" + std::string{name} + "\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
            CHECK(check_sample(dir / "game.cue", SectorMode::mode1_raw) == 4);
        }
    }
}

// #1321, beside #1049: the .bin that finds its sheet, and what else a sheet in the old encoding of Windows shows.
TEST_CASE("disc: sheet and image named in the old encoding of Windows", "[formats][disc]") {
    const fs::path dir = unique_root("moo2-disc-old-name");
    const fs::path name = dir / openmoo2::path_from_text("M\xC3\xBCnchen.bin");
    fs::path sheet = name;
    sheet.replace_extension(".cue");
    write_bytes(name, to_raw(build_iso(sample_files()), 1));
    write_text(sheet, "FILE \"M\xFCnchen.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
    CHECK(check_sample(sheet, SectorMode::mode1_raw) == 4);
    CHECK(check_sample(name, SectorMode::mode1_raw) == 4);
}

TEST_CASE("disc: an error about a cue sheet is text that can be shown (#1334)", "[formats][disc]") {
    for (const std::string& sheet :
         {std::string("FILE \"a.bin\" W\xC4VE\n"), std::string("FILE \"a.bin\" BINARY\nTRACK 01 M\xD6-DE\n"),
          std::string("FILE \"a.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 \xFC\n")}) {
        const auto r = parse_cue(sheet, "a.cue");
        REQUIRE_FALSE(r.has_value());
        INFO(openmoo2::to_valid_utf8(r.error().message));
        CHECK(openmoo2::is_utf8(r.error().message));
    }
}

#if defined(_WIN32)
// "D:x.bin" is x.bin in the current folder of drive D; a sheet only names what is next to it (#1333).
TEST_CASE("disc: a cue sheet with a drive and no folder names the image next to it", "[formats][disc]") {
    const fs::path dir = unique_root("moo2-disc-drive");
    write_bytes(dir / "w.bin", to_raw(build_iso(sample_files()), 1));
    write_text(dir / "other.cue", "FILE \"Q:w.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
    CHECK(check_sample(dir / "other.cue", SectorMode::mode1_raw) == 4);
}
#endif

TEST_CASE("disc: CloneCD IMG and CCD", "[formats][disc]") {
    const fs::path dir = unique_root("moo2-disc-ccd");
    write_bytes(dir / "x.img", to_raw(build_iso(sample_files()), 1));
    write_text(dir / "x.ccd", "[CloneCD]\nVersion=3\n");
    CHECK(check_sample(dir / "x.img", SectorMode::mode1_raw) == 4);
    CHECK(check_sample(dir / "x.ccd", SectorMode::mode1_raw) == 4);
    fs::remove(dir / "x.img");
    const auto err = open_disc_image(dir / "x.ccd");
    REQUIRE_FALSE(err.has_value());
    CHECK(err.error().code == DiscErrorCode::io);
}

TEST_CASE("disc: Alcohol MDS and MDF (issue #63)", "[formats][disc][mds]") {
    const fs::path dir = unique_root("moo2-disc-mds");
    const auto iso = build_iso(sample_files());
    const auto sectors = static_cast<std::uint32_t>(iso.size() / 2048);
    SECTION("MODE1/2352") {
        write_bytes(dir / "a.mdf", to_raw(iso, 1));
        write_bytes(dir / "a.mds", build_mds({{0xAA, 1, 2352, 0, sectors}}));
        CHECK(check_sample(dir / "a.mds", SectorMode::mode1_raw) == 4);
        CHECK(check_sample(dir / "a.mdf", SectorMode::mode1_raw) == 4);  // finds the descriptor next to it
    }
    SECTION("MODE2/2352 and extension in upper case") {
        write_bytes(dir / "b.MDF", to_raw(iso, 2));
        write_bytes(dir / "b.MDS", build_mds({{0xAB, 1, 2352, 0, sectors}}));
        CHECK(check_sample(dir / "b.MDS", SectorMode::mode2_raw) == 4);
    }
    SECTION("2448-byte sectors and a plain 2048 data file") {
        write_bytes(dir / "c.mdf", to_raw(iso, 1, 0, 2448));
        write_bytes(dir / "c.mds", build_mds({{0xAA, 1, 2448, 0, sectors}}));
        CHECK(check_sample(dir / "c.mds", SectorMode::mode1_raw) == 4);
        write_bytes(dir / "d.mdf", iso);
        write_bytes(dir / "d.mds", build_mds({{0xAA, 1, 2048, 0, sectors}}));
        CHECK(check_sample(dir / "d.mds", SectorMode::cooked) == 4);
    }
    SECTION("an audio track first, the data track second with a start offset") {
        auto raw = to_raw(iso, 1);
        std::vector<std::uint8_t> file(2352ULL * 10, 0x11);  // ten audio sectors
        file.insert(file.end(), raw.begin(), raw.end());
        write_bytes(dir / "e.mdf", file);
        write_bytes(dir / "e.mds", build_mds({{0xA9, 1, 2352, 0, 10}, {0xAA, 2, 2352, 2352ULL * 10, sectors}}));
        CHECK(check_sample(dir / "e.mds", SectorMode::mode1_raw) == 4);
    }
    SECTION("a data file without descriptor is sniffed") {
        write_bytes(dir / "f.mdf", to_raw(iso, 1));
        CHECK(check_sample(dir / "f.mdf", SectorMode::mode1_raw) == 4);
    }
    SECTION("a descriptor with a wrong start offset falls back to the layout of the data file") {
        write_bytes(dir / "g.mdf", to_raw(iso, 1));
        write_bytes(dir / "g.mds", build_mds({{0xAA, 1, 2352, 999, sectors}}));
        CHECK(check_sample(dir / "g.mds", SectorMode::mode1_raw) == 4);
    }
    SECTION("parse_mds rejects what it cannot read, with the offset") {
        CHECK_FALSE(parse_mds({}, "t.mds").has_value());
        auto bad_sig = build_mds({{0xAA, 1, 2352, 0, 100}});
        bad_sig[0] = 'X';
        CHECK(parse_mds(bad_sig, "t.mds").error().message.find("signature") != std::string::npos);
        auto two_sessions = build_mds({{0xAA, 1, 2352, 0, 100}});
        two_sessions[0x14] = 2;
        CHECK(parse_mds(two_sessions, "t.mds").error().message.find("2 sessions") != std::string::npos);
        auto v2 = build_mds({{0xAA, 1, 2352, 0, 100}});
        v2[0x10] = 2;
        CHECK(parse_mds(v2, "t.mds").error().message.find("2.") != std::string::npos);
        CHECK(parse_mds(build_mds({{0xA9, 1, 2352, 0, 100}}), "t.mds").error().message.find("no data track") !=
              std::string::npos);
        CHECK(parse_mds(build_mds({{0xAA, 1, 2336, 0, 100}}), "t.mds").error().message.find("2336") !=
              std::string::npos);
        auto cut = build_mds({{0xAA, 1, 2352, 0, 100}});
        cut.resize(cut.size() - 30);
        CHECK_FALSE(parse_mds(cut, "t.mds").has_value());
        const auto ok = parse_mds(build_mds({{0xAA, 1, 2352, 7, 100}}), "t.mds");
        REQUIRE(ok.has_value());
        CHECK(ok->file_offset == 7);
        CHECK(ok->sectors == 100);
        for (std::size_t n = 0; n < cut.size(); ++n) {  // every truncation: an error or a track, never a crash
            (void)parse_mds(std::span<const std::uint8_t>(cut.data(), n), "t.mds");
        }
    }
}

TEST_CASE("disc: cue sheet parser", "[formats][disc]") {
    const auto ok = parse_cue(
        "REM comment\nPERFORMER \"x\"\nFILE \"a b.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 00 00:00:00\nINDEX 01 "
        "01:02:03\n",
        "t.cue");
    REQUIRE(ok.has_value());
    CHECK(ok->file == "a b.bin");
    CHECK(ok->mode == SectorMode::mode1_raw);
    CHECK(ok->index01_frames == (60 + 2) * 75 + 3);

    const auto audio_first = parse_cue(
        "FILE a.bin BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nTRACK 02 MODE1/2352\nINDEX 01 03:00:00\n", "t.cue");
    REQUIRE(audio_first.has_value());
    CHECK(audio_first->index01_frames == 3 * 60 * 75);

    const auto only_audio = parse_cue("FILE a.bin BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n", "t.cue");
    REQUIRE_FALSE(only_audio.has_value());
    CHECK(only_audio.error().code == DiscErrorCode::bad_cue);

    const auto no_index = parse_cue("FILE a.bin BINARY\nTRACK 01 MODE1/2352\n", "t.cue");
    REQUIRE_FALSE(no_index.has_value());
    CHECK(no_index.error().message.find("INDEX 01") != std::string::npos);

    const auto bad_index = parse_cue("FILE a.bin BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:99:00\n", "t.cue");
    REQUIRE_FALSE(bad_index.has_value());
    CHECK(bad_index.error().message.find("line 3") != std::string::npos);

    const auto mode2336 = parse_cue("FILE a.bin BINARY\nTRACK 01 MODE2/2336\nINDEX 01 00:00:00\n", "t.cue");
    REQUIRE_FALSE(mode2336.has_value());
    CHECK(mode2336.error().code == DiscErrorCode::unsupported_format);

    const auto wave = parse_cue("FILE a.wav WAVE\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n", "t.cue");
    REQUIRE_FALSE(wave.has_value());
    CHECK(wave.error().code == DiscErrorCode::unsupported_format);

    CHECK_FALSE(parse_cue("TRACK 01 MODE1/2352\nINDEX 01 00:00:00\n", "t.cue").has_value());  // no FILE
    CHECK_FALSE(parse_cue("FILE \"a.bin BINARY\n", "t.cue").has_value());                     // open quote
    CHECK_FALSE(parse_cue("", "t.cue").has_value());
}

TEST_CASE("disc: errors name the values", "[formats][disc]") {
    const fs::path dir = unique_root("moo2-disc-err");
    const auto iso = build_iso(sample_files());

    SECTION("unsupported image types") {
        write_bytes(dir / "a.nrg", {1, 2, 3});
        const auto r = open_disc_image(dir / "a.nrg");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::unsupported_format);
        CHECK(r.error().message.find(".nrg") != std::string::npos);
    }
    SECTION("a damaged MDS descriptor names the file and the offset") {
        write_bytes(dir / "a.mdf", to_raw(iso, 1));
        write_bytes(dir / "a.mds", {1, 2, 3});
        const auto r = open_disc_image(dir / "a.mds");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::unsupported_format);
        CHECK(r.error().message.find("a.mds") != std::string::npos);
        CHECK(r.error().message.find("3 bytes") != std::string::npos);
    }
    SECTION("an MDS without its data file") {
        write_bytes(dir / "b.mds", build_mds({{0xAA, 1, 2352, 0, 100}}));
        const auto r = open_disc_image(dir / "b.mds");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::io);
        CHECK(r.error().message.find(".mdf") != std::string::npos);
    }
    SECTION("not a disc image") {
        write_bytes(dir / "junk.iso", std::vector<std::uint8_t>(40000, 0x42));
        const auto r = open_disc_image(dir / "junk.iso");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::not_a_volume);
        CHECK(r.error().message.find("junk.iso") != std::string::npos);
        CHECK(r.error().message.find("40000") != std::string::npos);
    }
    SECTION("missing file") {
        const auto r = open_disc_image(dir / "nothing.iso");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::io);
    }
    SECTION("cue sheet without its image") {
        write_text(dir / "g.cue", "FILE \"g.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
        const auto r = open_disc_image(dir / "g.cue");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().message.find("g.bin") != std::string::npos);
    }
    SECTION("cue sheet of an old program, the image beside it under its right name (#1049)") {
        write_bytes(dir / std::filesystem::path{std::u8string{u8"M\u00FCller.bin"}}, to_raw(iso, 1));
        write_text(dir / "other.cue", "FILE \"M\xFCller.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
        CHECK(open_disc_image(dir / "other.cue").has_value());
        write_text(dir / "gone.cue", "FILE \"\xD6sel.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n");
        const auto r = open_disc_image(dir / "gone.cue");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().message.find("\xC3\x96sel.bin") != std::string::npos);  // readable in the message
    }
    SECTION("cue sheet that points past the end of the image") {
        write_bytes(dir / "g.bin", to_raw(iso, 1));
        write_text(dir / "g.cue", "FILE \"g.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 99:00:00\n");
        const auto r = open_disc_image(dir / "g.cue");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::bad_cue);
    }
    SECTION("raw sector without sync pattern") {
        auto raw = to_raw(iso, 1);
        raw[20 * 2352 + 5] = 0;  // damage the sync of sector 20 (the first file sector)
        write_bytes(dir / "b.bin", raw);
        auto image = open_disc_image(dir / "b.bin");
        REQUIRE(image.has_value());
        std::array<std::uint8_t, kUserSectorSize> sector{};
        const auto err = image->read_sector(20, sector);
        REQUIRE(err.has_value());
        CHECK(err->code == DiscErrorCode::bad_sector);
        CHECK(err->message.find("sector 20") != std::string::npos);
    }
    SECTION("wrong layout in the cue sheet") {
        write_bytes(dir / "b.bin", to_raw(iso, 1));
        write_text(dir / "b.cue", "FILE \"b.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\n");
        auto image = open_disc_image(dir / "b.cue");
        REQUIRE(image.has_value());
        const auto iso_fs = Iso9660::open(*image);
        REQUIRE_FALSE(iso_fs.has_value());
        CHECK(iso_fs.error().code == DiscErrorCode::bad_sector);
        CHECK(iso_fs.error().message.find("mode byte is 1") != std::string::npos);
    }
    SECTION("MODE2 form 2 sector") {
        auto raw = to_raw(iso, 2);
        raw[16 * 2352 + 18] = 0x20;
        write_bytes(dir / "f2.bin", raw);
        write_text(dir / "f2.cue", "FILE \"f2.bin\" BINARY\nTRACK 01 MODE2/2352\nINDEX 01 00:00:00\n");
        auto image = open_disc_image(dir / "f2.cue");
        REQUIRE(image.has_value());
        const auto fs_result = Iso9660::open(*image);
        REQUIRE_FALSE(fs_result.has_value());
        CHECK(fs_result.error().code == DiscErrorCode::unsupported_format);
    }
    SECTION("truncated image: the extent of a file lies beyond the end") {
        auto cut = iso;
        cut.resize(cut.size() - 4096);
        write_bytes(dir / "t.iso", cut);
        auto image = open_disc_image(dir / "t.iso");
        REQUIRE(image.has_value());
        auto iso_fs = Iso9660::open(*image);
        REQUIRE(iso_fs.has_value());
        auto files = iso_fs->list_files();
        REQUIRE(files.has_value());
        std::vector<std::uint8_t> buffer(5000);
        bool any_error = false;
        for (const IsoFile& f : *files) {
            if (f.size == 5000 || f.size == 9) {
                buffer.resize(f.size);
                if (const auto err = iso_fs->read_file(f, 0, buffer)) {
                    any_error = true;
                    CHECK(err->code == DiscErrorCode::out_of_range);
                    CHECK(err->message.find(f.path) != std::string::npos);
                }
            }
        }
        CHECK(any_error);
    }
    SECTION("read range outside the file") {
        write_bytes(dir / "r.iso", iso);
        auto iso_fs = Iso9660::open(*open_disc_image(dir / "r.iso"));
        REQUIRE(iso_fs.has_value());
        const auto files = iso_fs->list_files();
        std::vector<std::uint8_t> buffer(11);
        const auto err = iso_fs->read_file(files->front(), 0, buffer);  // README.TXT has 10 bytes
        REQUIRE(err.has_value());
        CHECK(err->code == DiscErrorCode::out_of_range);
    }
}

TEST_CASE("disc: damaged ISO structures are errors, not crashes", "[formats][disc]") {
    const auto good = build_iso(sample_files());
    const auto open_bytes = [](const std::vector<std::uint8_t>& bytes) {
        return sniff_disc_image(std::make_shared<MemorySource>("mem", bytes));
    };
    SECTION("directory that contains itself") {
        auto bad = good;
        // The root directory (sector 18) holds a record for a sub directory: point it at the root again.
        for (std::size_t at = 18 * 2048; at < 19 * 2048;) {
            const std::size_t len = bad[at];
            if (len == 0) {
                break;
            }
            if ((bad[at + 25] & 2U) != 0 && bad[at + 32] > 1) {
                disc_detail::put_both32(bad, at + 2, 18);
            }
            at += len;
        }
        auto fs_result = Iso9660::open(*open_bytes(bad));
        REQUIRE(fs_result.has_value());
        const auto files = fs_result->list_files();
        REQUIRE_FALSE(files.has_value());
        CHECK(files.error().code == DiscErrorCode::bad_filesystem);
        CHECK(files.error().message.find("loop") != std::string::npos);
    }
    SECTION("record shorter than the minimum") {
        auto bad = good;
        bad[18 * 2048 + 34 + 34] = 10;  // length of the third record
        auto fs_result = Iso9660::open(*open_bytes(bad));
        REQUIRE(fs_result.has_value());
        const auto files = fs_result->list_files();
        REQUIRE_FALSE(files.has_value());
        CHECK(files.error().code == DiscErrorCode::bad_filesystem);
    }
    SECTION("both-endian halves disagree") {
        auto bad = good;
        bad[16 * 2048 + 80 + 7] ^= 1;
        const auto fs_result = Iso9660::open(*open_bytes(bad));
        REQUIRE_FALSE(fs_result.has_value());
        CHECK(fs_result.error().message.find("volume space size") != std::string::npos);
    }
    SECTION("logical block size other than 2048") {
        auto bad = good;
        bad[16 * 2048 + 128] = 0;
        bad[16 * 2048 + 129] = 4;
        bad[16 * 2048 + 130] = 4;
        bad[16 * 2048 + 131] = 0;
        const auto fs_result = Iso9660::open(*open_bytes(bad));
        REQUIRE_FALSE(fs_result.has_value());
        CHECK(fs_result.error().message.find("1024") != std::string::npos);
    }
    SECTION("root extent beyond the image") {
        auto bad = good;
        disc_detail::put_both32(bad, 16 * 2048 + 156 + 2, 0x7FFFFFF0U);
        auto fs_result = Iso9660::open(*open_bytes(bad));
        REQUIRE(fs_result.has_value());
        const auto files = fs_result->list_files();
        REQUIRE_FALSE(files.has_value());
        CHECK(files.error().code == DiscErrorCode::out_of_range);
    }
}
