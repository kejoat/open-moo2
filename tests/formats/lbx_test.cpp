// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing LBX archives (formats/lbx.hpp) on made-up archives (lbx_builder.hpp). No game data.
#include "openmoo2/formats/lbx.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <random>

#include "../test_tmp.hpp"
#include "lbx_builder.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
using namespace openmoo2::test;

namespace {
// Made-up entries, one of them empty.
std::vector<Bytes> sample_entries() {
    return {bytes_of("hello"), {}, make_image_entry(4, 3, 2), bytes_of("0123456789")};
}
}  // namespace

TEST_CASE("lbx: valid archive is parsed with offsets and sizes", "[formats][lbx]") {
    const Bytes data = make_lbx(sample_entries());
    const auto r = parse_lbx_file(data, "T.LBX");
    REQUIRE(r.has_value());
    CHECK(r->kind == LbxFileKind::archive);
    CHECK(r->size == data.size());
    const LbxArchive& a = r->archive;
    REQUIRE(a.count() == 4);
    CHECK(a.version == 0);
    CHECK(a.data_start() == 2048);
    CHECK(a.entry_offset(0) == 2048);
    CHECK(a.entry_offset(1) == 2053);
    CHECK(a.entry_offset(2) == 2053);  // the empty entry has no size
    CHECK(a.entry_offset(4) == data.size());
    CHECK(a.entries[0] == bytes_of("hello"));
    CHECK(a.entries[1].empty());
    CHECK(a.padding.size() == 2048 - 8 - 4 * 5);
    CHECK(a.padding.front() == 0x5A);
    CHECK(a.tail.empty());
}

TEST_CASE("lbx: serialise gives the same bytes (padding, tail and empty entries are kept)", "[formats][lbx]") {
    for (const std::uint8_t pad : {std::uint8_t{0}, std::uint8_t{0xAB}}) {
        const Bytes data = make_lbx(sample_entries(), pad, 2048, bytes_of("tail"));
        const auto a = parse_lbx_archive(data, "T.LBX");
        REQUIRE(a.has_value());
        CHECK(a->tail == bytes_of("tail"));
        const auto out = a->serialize();
        REQUIRE(out.has_value());
        CHECK(*out == data);
    }
    // No entries, minimal header region.
    const Bytes empty = make_lbx({}, 0, 12);
    const auto a = parse_lbx_archive(empty);
    REQUIRE(a.has_value());
    CHECK(a->count() == 0);
    CHECK(*a->serialize() == empty);
}

TEST_CASE("lbx: serialise recomputes the offsets after an entry changed", "[formats][lbx]") {
    auto a = parse_lbx_archive(make_lbx(sample_entries()));
    REQUIRE(a.has_value());
    a->entries[0] = bytes_of("hello, longer");
    const auto out = a->serialize();
    REQUIRE(out.has_value());
    const auto back = parse_lbx_archive(*out);
    REQUIRE(back.has_value());
    CHECK(back->entries[0] == bytes_of("hello, longer"));
    CHECK(back->entries[3] == bytes_of("0123456789"));
}

TEST_CASE("lbx: serialise refuses what the format cannot hold", "[formats][lbx]") {
    LbxArchive a;
    a.entries.resize(65536);
    const auto r = a.serialize("big.lbx");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == LbxErrorCode::too_large);
    CHECK(r.error().message.find("65536") != std::string::npos);
}

TEST_CASE("lbx: Smacker video is identified, not an error", "[formats][lbx]") {
    for (const char* sig : {"SMK2", "SMK4"}) {
        const Bytes data = make_smacker(sig, 480, 160, 1407);
        const auto r = parse_lbx_file(data, "INTRO.LBX");
        REQUIRE(r.has_value());
        CHECK(r->kind == LbxFileKind::video);
        CHECK(r->video.signature == sig);
        CHECK(r->video.width == 480);
        CHECK(r->video.height == 160);
        CHECK(r->video.frames == 1407);
        const auto as_archive = parse_lbx_archive(data, "INTRO.LBX");
        REQUIRE_FALSE(as_archive.has_value());
        CHECK(as_archive.error().code == LbxErrorCode::video);
    }
    const Bytes cut = bytes_of("SMK2\x01\x00");
    const auto r = parse_lbx_file(cut, "CUT.LBX");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == LbxErrorCode::truncated_video);
}

TEST_CASE("lbx: errors name file, offset and values", "[formats][lbx]") {
    SECTION("too short") {
        const auto r = parse_lbx_file(bytes_of("abc"), "A.LBX");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == LbxErrorCode::too_short);
        CHECK(r.error().message.find("A.LBX") != std::string::npos);
        CHECK(r.error().message.find("3 bytes") != std::string::npos);
    }
    SECTION("bad magic") {
        Bytes data = make_lbx(sample_entries());
        data[2] = 0xEE;
        const auto r = parse_lbx_file(data, "B.LBX");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == LbxErrorCode::bad_magic);
        CHECK(r.error().offset == 2);
        CHECK(r.error().message.find("0x0000FEEE") != std::string::npos);
    }
    SECTION("offset table truncated") {
        Bytes data = make_lbx(sample_entries());
        data.resize(20);
        const auto r = parse_lbx_file(data, "C.LBX");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == LbxErrorCode::table_truncated);
        CHECK(r.error().message.find("ends at 28") != std::string::npos);
        CHECK(r.error().message.find("20 bytes") != std::string::npos);
    }
    SECTION("first offset inside the table") {
        Bytes data = make_lbx(sample_entries());
        data[8] = 0x10;
        data[9] = 0x00;
        const auto r = parse_lbx_file(data, "D.LBX");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == LbxErrorCode::first_offset_in_table);
        CHECK(r.error().message.find("16") != std::string::npos);
    }
    SECTION("offsets out of order") {
        Bytes data = make_lbx(sample_entries());
        data[8 + 4 * 2] = 0x00;  // offsets[2] = 0x0800 - 0x0800 ... lower than offsets[1]
        data[8 + 4 * 2 + 1] = 0x08;
        const auto r = parse_lbx_file(data, "E.LBX");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == LbxErrorCode::offsets_out_of_order);
        CHECK(r.error().offset == 8 + 4 * 2);
        CHECK(r.error().message.find("E.LBX") != std::string::npos);
    }
    SECTION("last offset beyond the file") {
        Bytes data = make_lbx(sample_entries());
        data.pop_back();
        const auto r = parse_lbx_file(data, "F.LBX");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == LbxErrorCode::offset_beyond_file);
        CHECK(r.error().message.find(std::to_string(data.size())) != std::string::npos);
    }
}

TEST_CASE("lbx: every strict prefix of a valid archive is rejected without a crash", "[formats][lbx]") {
    const Bytes data = make_lbx(sample_entries(), 0, 64);
    for (std::size_t n = 0; n < data.size(); ++n) {
        const auto r = parse_lbx_file(std::span(data).first(n), "cut.lbx");
        CHECK_FALSE(r.has_value());
    }
    CHECK(parse_lbx_file(data, "full.lbx").has_value());
}

TEST_CASE("lbx: entry type guesses", "[formats][lbx]") {
    CHECK(guess_entry_type({}) == EntryType::empty);
    CHECK(guess_entry_type(make_image_entry(8, 8, 1)) == EntryType::image);
    CHECK(guess_entry_type(make_image_entry(8, 8, 3)) == EntryType::image_anim);
    CHECK(guess_entry_type(make_text_table(3, 6, 'a')) == EntryType::text_table);
    CHECK(guess_entry_type(make_text_table(3, 6, 0xF0)) == EntryType::record_table);
    Bytes wav = bytes_of(std::string_view("RIFF\0\0\0\0WAVEdata", 16));
    CHECK(guess_entry_type(wav) == EntryType::wav);
    CHECK(guess_entry_type(bytes_of("ELEBLST2 and more")) == EntryType::eleblst2);
    CHECK(guess_entry_type(Bytes(768, 0xFF)) == EntryType::palette_768);
    CHECK(guess_entry_type(Bytes(12544, 0xFF)) == EntryType::palette);
    CHECK(guess_entry_type(bytes_of("just some text without a header, long enough")) == EntryType::text);
    CHECK(guess_entry_type(Bytes(30, 0xFE)) == EntryType::other);
    CHECK(to_string(EntryType::image_anim) == "image-anim");
    CHECK(file_extension(EntryType::wav) == "wav");
    CHECK(file_extension(EntryType::image) == "bin");
}

TEST_CASE("lbx: reading a missing file is an io error", "[formats][lbx]") {
    const auto r = read_lbx_file("definitely/not/here.lbx");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == LbxErrorCode::io);
    CHECK(r.error().message.find("not/here.lbx") != std::string::npos);
}

// The check of a file on disk (#292) says the same as the parser, but reads only the header and the table.
TEST_CASE("lbx: check_lbx_layout finds a cut-off or broken file without reading the entries", "[formats][lbx]") {
    const std::filesystem::path dir = unique_root("lbx-layout");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto write = [&](const std::string& name, const Bytes& data) {
        std::ofstream(dir / name, std::ios::binary)
            .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return dir / name;
    };
    const Bytes good = make_lbx(sample_entries(), 0, 64);
    const auto ok = check_lbx_layout(write("GOOD.LBX", good));
    REQUIRE(ok.has_value());
    CHECK(*ok == LbxFileKind::archive);

    // Cut off: the table is whole, the last offset points behind the end of the file.
    Bytes cut = good;
    cut.resize(good.size() - 5);
    const auto beyond = check_lbx_layout(write("CUT.LBX", cut));
    REQUIRE_FALSE(beyond.has_value());
    CHECK(beyond.error().code == LbxErrorCode::offset_beyond_file);
    CHECK(beyond.error().message.find("CUT.LBX") != std::string::npos);
    // Cut deeper: the table itself is not complete.
    cut.resize(20);
    CHECK(check_lbx_layout(write("CUT2.LBX", cut)).error().code == LbxErrorCode::table_truncated);
    CHECK(check_lbx_layout(write("TINY.LBX", bytes_of("abc"))).error().code == LbxErrorCode::too_short);
    CHECK(check_lbx_layout(write("EMPTY.LBX", {})).error().code == LbxErrorCode::too_short);
    CHECK(check_lbx_layout(write("PAGE.LBX", bytes_of("<html>an error page saved as a file</html>"))).error().code ==
          LbxErrorCode::bad_magic);
    CHECK(check_lbx_layout(dir / "MISSING.LBX").error().code == LbxErrorCode::io);
    // A whole film is fine; one byte less, a cut table of its frames or a cut header is not (#1308).
    Bytes film = make_smacker("SMK2", 480, 160, 10);
    film.resize(std::size_t{104} + 5 * 10, 0);
    film[52] = 7;  // bytes of trees
    for (std::size_t i = 0; i < 10; ++i) {
        film[104 + 4 * i] = 0x15;  // 20 bytes and a mark
    }
    film.resize(film.size() + 7 + std::size_t{10} * 20, 1);
    const auto video = check_lbx_layout(write("VIDEO.LBX", film));
    REQUIRE(video.has_value());
    CHECK(*video == LbxFileKind::video);
    for (const std::size_t left : {film.size() - 1, std::size_t{200}, std::size_t{110}, std::size_t{40}}) {
        INFO(left);
        const Bytes shorter(film.begin(), film.begin() + static_cast<std::ptrdiff_t>(left));
        const auto short_film = check_lbx_layout(write("SHORT.LBX", shorter));
        REQUIRE_FALSE(short_film.has_value());
        CHECK(short_film.error().code == LbxErrorCode::offset_beyond_file);
    }
    CHECK(check_lbx_layout(write("VCUT.LBX", bytes_of("SMK2\x01\x00"))).error().code == LbxErrorCode::truncated_video);
    // A file with more bytes after the last offset is still an archive (the parser keeps the tail).
    Bytes tail = good;
    tail.push_back(0);
    CHECK(check_lbx_layout(write("TAIL.LBX", tail)).has_value());
    // Same answer as the parser for every prefix of a valid file.
    for (std::size_t n = 0; n < good.size(); ++n) {
        const Bytes prefix(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n));
        CHECK_FALSE(check_lbx_layout(write("PREFIX.LBX", prefix)).has_value());
    }
    std::filesystem::remove_all(dir);
}

// Randomised robustness (the libFuzzer target does the deep version): mutated archives and random bytes must be
// rejected or round-trip, never crash; the sanitizer presets turn memory errors into failures.
TEST_CASE("lbx: random mutations never crash and accepted input round-trips", "[formats][lbx][fuzz]") {
    std::mt19937 rng(20261213);
    const Bytes base = make_lbx(sample_entries(), 0x11, 96, bytes_of("xy"));
    std::size_t accepted = 0;
    for (int round = 0; round < 20000; ++round) {
        Bytes data = base;
        const int edits = 1 + static_cast<int>(rng() % 4);
        for (int k = 0; k < edits; ++k) {
            switch (rng() % 4) {
                case 0:
                    data[rng() % data.size()] = static_cast<std::uint8_t>(rng());
                    break;
                case 1:
                    data.resize(rng() % (data.size() + 1));
                    break;
                case 2:
                    data[rng() % std::min<std::size_t>(data.size(), 40)] ^=
                        static_cast<std::uint8_t>(1u << (rng() % 8));
                    break;
                default:
                    data.push_back(static_cast<std::uint8_t>(rng()));
                    break;
            }
            if (data.empty()) {
                data.push_back(0);
            }
        }
        const auto r = parse_lbx_file(data, "mut.lbx");
        if (r.has_value() && r->kind == LbxFileKind::archive) {
            ++accepted;
            const auto out = r->archive.serialize();
            REQUIRE(out.has_value());
            CHECK(*out == data);
        }
    }
    CHECK(accepted > 0);
    for (int round = 0; round < 2000; ++round) {
        Bytes noise(rng() % 300);
        for (auto& b : noise) {
            b = static_cast<std::uint8_t>(rng());
        }
        if (round % 2 == 0 && noise.size() >= 8) {  // valid magic, random rest
            noise[2] = 0xAD;
            noise[3] = 0xFE;
            noise[4] = 0;
            noise[5] = 0;
        }
        (void)parse_lbx_file(noise, "noise.lbx");
    }
}
