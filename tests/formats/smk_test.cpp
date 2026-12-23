// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Smacker 2 decoder tests with synthetic files (tests/formats/smk_builder.hpp); no game data.
#include "openmoo2/formats/smk.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "smk_builder.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
namespace sk = openmoo2::tests::smk;

namespace {

using Bytes = std::vector<std::uint8_t>;

// Palette record: colours 0..2 new (black, red, green), the other 253 kept.
Bytes first_palette() {
    return {0, 0, 0, 63, 0, 0, 0, 63, 0, 0xFF, 0xFC};
}

// 8x8 clip, 3 frames: all four block types, then a palette change with void blocks, then solid + void.
sk::FileSpec basic_spec() {
    sk::FileSpec f;
    const std::uint32_t solid2 = sk::descriptor(3, 0, 2);
    const std::uint32_t mono = sk::descriptor(0, 0);
    const std::uint32_t full = sk::descriptor(1, 0);
    const std::uint32_t void4 = sk::descriptor(2, 3);
    const std::uint32_t solid7 = sk::descriptor(3, 0, 7);
    const std::uint32_t void3 = sk::descriptor(2, 2);
    f.trees.type.leaves = {solid2, mono, full, void4, solid7, void3};
    f.trees.mclr.leaves = {0x0102};  // colour 1 (map bit 1) = 1, colour 0 = 2
    f.trees.mmap.leaves = {0x8421};  // pixels 0, 5, 10, 15 set (a diagonal)
    f.trees.full.leaves = {0x0403, 0x0201, 0x0605, 0x0807};

    sk::BitWriter v0;
    f.trees.type.code(v0, solid2);
    f.trees.type.code(v0, mono);
    f.trees.mclr.code(v0, 0x0102);
    f.trees.mmap.code(v0, 0x8421);
    f.trees.type.code(v0, full);
    for (int row = 0; row < 4; ++row) {
        f.trees.full.code(v0, 0x0605);  // pixels 2, 3 = 5, 6
        f.trees.full.code(v0, 0x0403);  // pixels 0, 1 = 3, 4
    }
    f.trees.type.code(v0, solid7);

    sk::BitWriter v1;
    f.trees.type.code(v1, void4);

    sk::BitWriter v2;
    f.trees.type.code(v2, solid7);
    f.trees.type.code(v2, void3);

    f.frames.resize(3);
    f.frames[0] = {.palette = first_palette(), .video = v0.bytes()};
    // entry 0 new (10, 20, 30), entry 1 = old entry 2, entries 2..255 kept
    f.frames[1] = {.palette = {10, 20, 30, 0x40, 2, 0xFF, 0xFD}, .video = v1.bytes()};
    f.frames[2] = {.video = v2.bytes()};
    return f;
}

// Opens a decoder on bytes and shows its error on failure.
Expected<SmkDecoder, SmkError> open_bytes(const Bytes& b) {
    auto d = SmkDecoder::open(b, "test.smk");
    if (!d) {
        UNSCOPED_INFO(d.error().message);
    }
    return d;
}

}  // namespace

TEST_CASE("smk: header, tables and frame rate", "[smk]") {
    const Bytes file = sk::build(basic_spec());
    auto d = open_bytes(file);
    REQUIRE(d.has_value());
    const SmkInfo& info = d->info();
    CHECK(info.width == 8);
    CHECK(info.height == 8);
    CHECK(info.frames == 3);
    CHECK(info.frame_micros == 76920);  // 13 frames per second
    CHECK(info.duration_micros() == 3 * 76920ULL);
    CHECK(info.palette_records == 2);
    CHECK_FALSE(info.tracks[0].present);
    CHECK_FALSE(d->done());
}

TEST_CASE("smk: frame rate field forms", "[smk]") {
    for (const auto& [raw, micros] :
         {std::pair<std::int32_t, std::uint32_t>{100, 100000}, {-10000, 100000}, {0, 100000}, {-7692, 76920}}) {
        auto spec = basic_spec();
        spec.rate = raw;
        const Bytes file = sk::build(spec);
        auto d = open_bytes(file);
        REQUIRE(d.has_value());
        CHECK(d->info().frame_micros == micros);
    }
}

TEST_CASE("smk: block types, palette updates and void blocks", "[smk]") {
    const Bytes file = sk::build(basic_spec());
    auto d = open_bytes(file);
    REQUIRE(d.has_value());

    auto f0 = d->decode_next();
    REQUIRE(f0.has_value());
    CHECK(f0->index == 0);
    CHECK(f0->palette_changed);
    CHECK(f0->palette.colors[1] == Rgb{255, 0, 0});
    CHECK(f0->palette.colors[2] == Rgb{0, 255, 0});
    REQUIRE(f0->pixels.size() == 64);
    const auto px = [&](const SmkFrame& f, int x, int y) { return f.pixels[static_cast<std::size_t>(y * 8 + x)]; };
    // block 0 (top left): solid 2
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            CHECK(px(*f0, x, y) == 2);
        }
    }
    // block 1 (top right): mono, diagonal in colour 1, rest colour 2
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            CHECK(px(*f0, 4 + x, y) == (x == y ? 1 : 2));
        }
    }
    // block 2 (bottom left): full, each row 3 4 5 6
    for (int y = 0; y < 4; ++y) {
        CHECK(px(*f0, 0, 4 + y) == 3);
        CHECK(px(*f0, 1, 4 + y) == 4);
        CHECK(px(*f0, 2, 4 + y) == 5);
        CHECK(px(*f0, 3, 4 + y) == 6);
    }
    CHECK(px(*f0, 7, 7) == 7);  // block 3: solid 7
    const std::vector<std::uint8_t> before(f0->pixels.begin(), f0->pixels.end());

    auto f1 = d->decode_next();
    REQUIRE(f1.has_value());
    CHECK(f1->palette_changed);
    CHECK(f1->palette.colors[0] == Rgb{40, 81, 121});
    CHECK(f1->palette.colors[1] == Rgb{0, 255, 0});                       // copied from the old entry 2
    CHECK(f1->palette.colors[2] == Rgb{0, 255, 0});                       // kept
    CHECK(std::equal(before.begin(), before.end(), f1->pixels.begin()));  // void: unchanged

    auto f2 = d->decode_next();
    REQUIRE(f2.has_value());
    CHECK_FALSE(f2->palette_changed);
    CHECK(f2->palette.colors[0] == f1->palette.colors[0]);
    CHECK(px(*f2, 0, 0) == 7);
    CHECK(px(*f2, 4, 0) == (before[4] == 0 ? 0 : before[4]));  // block 1 kept
    CHECK(d->done());

    auto past = d->decode_next();
    REQUIRE_FALSE(past.has_value());
    CHECK(past.error().code == SmkErrorCode::bad_index);

    d->rewind();
    auto again = d->decode_next();
    REQUIRE(again.has_value());
    CHECK(std::equal(before.begin(), before.end(), again->pixels.begin()));
}

TEST_CASE("smk: recent-value slots of the 16-bit trees, reset every frame", "[smk]") {
    sk::FileSpec f;
    f.width = 4;
    f.height = 4;
    const std::uint32_t full = sk::descriptor(1, 0);
    f.trees.type.leaves = {full};
    f.trees.full.leaves = {0x0101, 0x0202, 0xFFFF, 0xFFFE, 0xFFFD};  // the last three are the escape markers
    sk::BitWriter v0;
    f.trees.type.code(v0, full);
    // (right, left) per row; see the comments of the expected rows
    for (const std::uint32_t s : {0x0101U, 0x0202U, 0xFFFFU, 0xFFFEU, 0xFFFDU, 0xFFFFU, 0xFFFEU, 0xFFFFU}) {
        f.trees.full.code(v0, s);
    }
    sk::BitWriter v1;
    f.trees.type.code(v1, full);
    for (int i = 0; i < 8; ++i) {
        f.trees.full.code(v1, 0xFFFF);  // slot 0 is empty again in a new frame: value 0
    }
    f.frames = {{.video = v0.bytes()}, {.video = v1.bytes()}};
    const Bytes file = sk::build(f);  // the decoder keeps a view of it
    auto d = open_bytes(file);
    REQUIRE(d.has_value());
    auto a = d->decode_next();
    REQUIRE(a.has_value());
    const std::vector<std::uint8_t> expected = {2, 2, 1, 1, 1, 1, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2};
    CHECK(std::vector<std::uint8_t>(a->pixels.begin(), a->pixels.end()) == expected);
    auto b = d->decode_next();
    REQUIRE(b.has_value());
    CHECK(std::vector<std::uint8_t>(b->pixels.begin(), b->pixels.end()) == std::vector<std::uint8_t>(16, 0));
}

TEST_CASE("smk: run lengths clamp at the end of the picture", "[smk]") {
    sk::FileSpec f;
    const std::uint32_t big = sk::descriptor(3, 63, 9);  // 2048 blocks of a 4-block picture
    f.trees.type.leaves = {big};
    sk::BitWriter v;
    f.trees.type.code(v, big);
    f.frames = {{.video = v.bytes()}};
    const Bytes file = sk::build(f);  // the decoder keeps a view of it
    auto d = open_bytes(file);
    REQUIRE(d.has_value());
    auto a = d->decode_next();
    REQUIRE(a.has_value());
    CHECK(std::ranges::all_of(a->pixels, [](std::uint8_t p) { return p == 9; }));
}

TEST_CASE("smk: audio, Huffman DPCM mono, stereo and raw", "[smk][audio]") {
    const std::vector<std::uint8_t> mono = {128, 130, 127, 127, 0, 255, 1, 200, 128};
    const std::vector<std::uint8_t> stereo = {10, 250, 11, 249, 13, 1, 255, 0, 3, 3};
    sk::FileSpec f;
    f.audio_rate[0] = sk::kAudioHeader8Mono;
    f.audio_rate[1] = sk::kAudioHeader8Stereo;
    f.audio_rate[2] = 0x40000000U | 8000U;  // raw
    f.trees.type.leaves = {sk::descriptor(3, 3, 0)};
    sk::BitWriter v2;
    f.trees.type.code(v2, f.trees.type.leaves[0]);
    Bytes raw = {8, 0, 0, 0, 1, 2, 3, 4};
    f.frames = {{.audio = {sk::audio_chunk(false, mono), sk::audio_chunk(true, stereo), raw}, .video = v2.bytes()}};
    const Bytes file = sk::build(f);  // the decoder keeps a view of it
    auto d = open_bytes(file);
    REQUIRE(d.has_value());
    CHECK(d->info().tracks[0].rate == 11025);
    CHECK(d->info().tracks[0].compressed);
    CHECK_FALSE(d->info().tracks[0].stereo);
    CHECK(d->info().tracks[1].stereo);
    CHECK(d->info().tracks[1].rate == 22050);
    CHECK_FALSE(d->info().tracks[2].compressed);
    auto a = d->decode_next();
    if (!a) {
        UNSCOPED_INFO(a.error().message);
    }
    REQUIRE(a.has_value());
    CHECK(a->audio[0] == mono);
    CHECK(a->audio[1] == stereo);
    CHECK(a->audio[2] == Bytes{1, 2, 3, 4});
}

TEST_CASE("smk: rejects what it does not support, with clear errors", "[smk]") {
    const Bytes good = sk::build(basic_spec());
    const auto code_of = [](const Bytes& b) {
        auto d = SmkDecoder::open(b, "t");
        return d ? SmkErrorCode::bad_index : d.error().code;  // bad_index stands for "accepted"
    };
    SECTION("signature") {
        Bytes b = good;
        b[0] = 'X';
        CHECK(code_of(b) == SmkErrorCode::not_smk);
        b = good;
        b[3] = '4';
        CHECK(code_of(b) == SmkErrorCode::unsupported);
        CHECK(code_of(Bytes(50, 0)) == SmkErrorCode::not_smk);
    }
    SECTION("flags and dimensions") {
        auto spec = basic_spec();
        spec.flags = 1;
        CHECK(code_of(sk::build(spec)) == SmkErrorCode::unsupported);
        spec = basic_spec();
        spec.width = 6;
        CHECK(code_of(sk::build(spec)) == SmkErrorCode::bad_header);
        spec.width = 8192;
        CHECK(code_of(sk::build(spec)) == SmkErrorCode::bad_header);
    }
    SECTION("audio features") {
        auto spec = basic_spec();
        spec.audio_rate[0] = 0xE0000000U | 11025U;  // 16 bit
        CHECK(code_of(sk::build(spec)) == SmkErrorCode::unsupported);
        spec.audio_rate[0] = 0xC4000000U | 11025U;  // perceptual
        CHECK(code_of(sk::build(spec)) == SmkErrorCode::unsupported);
        spec.audio_rate[0] = 0xC0000000U;  // rate 0
        CHECK(code_of(sk::build(spec)) == SmkErrorCode::bad_header);
    }
    SECTION("truncation") {
        Bytes b(good.begin(), good.end() - 4);
        CHECK(code_of(b) == SmkErrorCode::truncated);
        Bytes huge = good;
        huge[12] = 0xFF;
        huge[13] = 0xFF;
        huge[14] = 0xFF;  // 16 million frames in a 200-byte file
        CHECK(code_of(huge) == SmkErrorCode::truncated);
    }
    SECTION("tree block") {
        auto spec = basic_spec();
        Bytes b = sk::build(spec);
        // the closing bit of the first tree is the last bit before the next tree; flip a tree byte pattern instead
        Bytes bad = b;
        const std::size_t tree_at = 104 + 5 * 3;
        for (std::size_t i = 0; i < 6; ++i) {
            bad[tree_at + i] = 0xFF;  // endless inner nodes: runs out of tree data
        }
        CHECK(code_of(bad) == SmkErrorCode::bad_tree);
    }
}

TEST_CASE("smk: damaged frames give errors, never crashes", "[smk]") {
    const auto decode_all = [](const Bytes& b) -> SmkErrorCode {
        auto d = SmkDecoder::open(b, "t");
        if (!d) {
            return d.error().code;
        }
        while (!d->done()) {
            auto f = d->decode_next();
            if (!f) {
                return f.error().code;
            }
        }
        return SmkErrorCode::bad_index;
    };
    SECTION("video data ends early") {
        auto spec = basic_spec();
        spec.frames[2] = {};  // empty chunk: no bits for the first block
        CHECK(decode_all(sk::build(spec)) == SmkErrorCode::bad_frame);
    }
    SECTION("palette record") {
        auto spec = basic_spec();
        spec.frames[0].palette = {0xFF, 0xDF, 0xDF};  // 128 + 96 + 96 entries
        CHECK(decode_all(sk::build(spec)) == SmkErrorCode::bad_palette);
        spec.frames[0].palette = {0x41, 0xFF};  // copy of 2 entries from 255 passes the end
        CHECK(decode_all(sk::build(spec)) == SmkErrorCode::bad_palette);
    }
    SECTION("audio chunk longer than the frame") {
        auto spec = basic_spec();
        spec.audio_rate[0] = sk::kAudioHeader8Mono;
        spec.frames[0].audio = {Bytes{0xFF, 0, 0, 0, 1, 2, 3, 4}};
        CHECK(decode_all(sk::build(spec)) == SmkErrorCode::bad_audio);
    }
    SECTION("audio chunk with 16-bit marker or stereo mismatch") {
        auto spec = basic_spec();
        spec.audio_rate[0] = sk::kAudioHeader8Mono;
        spec.frames[0].audio = {sk::audio_chunk(false, {1, 2, 3}, true)};
        CHECK(decode_all(sk::build(spec)) == SmkErrorCode::unsupported);
        spec.frames[0].audio = {sk::audio_chunk(true, {1, 2, 3, 4})};
        CHECK(decode_all(sk::build(spec)) == SmkErrorCode::bad_audio);
    }
    SECTION("every prefix and every single-byte damage is handled") {
        const Bytes good = sk::build(basic_spec());
        for (std::size_t n = 0; n < good.size(); ++n) {
            (void)decode_all(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n)));
        }
        for (std::size_t i = 0; i < good.size(); ++i) {
            Bytes b = good;
            b[i] = static_cast<std::uint8_t>(~b[i]);
            (void)decode_all(b);
        }
    }
}
