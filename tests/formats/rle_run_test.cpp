// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The RLE run walker the original-exact drawing code builds on (formats::for_each_rle_run).
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "gfx_builder.hpp"
#include "openmoo2/formats/picture.hpp"

using namespace openmoo2;

TEST_CASE("rle runs: rows, skips, odd runs and the end record", "[formats][gfx]") {
    using test::RleFrame;
    const formats::Bytes entry = test::make_picture(
        8, 4,
        {RleFrame(1).run(2, {1, 2, 3}).run(0, {4}).down(2).run(5, {9, 9}).done(), RleFrame(0).run(0, {7}).done()});
    auto pic = formats::parse_picture(entry, "t");
    REQUIRE(pic);
    std::vector<formats::RleRun> runs;
    auto used = formats::for_each_rle_run(entry, *pic, 0, [&](const formats::RleRun& r) { runs.push_back(r); }, "t");
    REQUIRE(used);
    REQUIRE(runs.size() == 3);
    CHECK(runs[0].row == 1);
    CHECK(runs[0].skip_from == 0);
    CHECK(runs[0].column == 2);
    CHECK(runs[0].pixels.size() == 3);
    CHECK(runs[1].skip_from == 5);  // directly after the first run (skip 0)
    CHECK(runs[1].column == 5);
    CHECK(runs[2].row == 3);
    CHECK(runs[2].column == 5);
    // The walker and the decoder agree.
    auto frame = formats::decode_frame_alone(entry, *pic, 0, "t");
    REQUIRE(frame);
    CHECK(frame->used == *used);
    CHECK(frame->pixels[1 * 8 + 2] == 1);
    CHECK(frame->pixels[3 * 8 + 6] == 9);
}

TEST_CASE("rle runs: raw pictures and bad frame numbers are errors", "[formats][gfx]") {
    const formats::Bytes raw = test::make_picture(2, 1, {{1, 2}}, 0x01);
    auto pic = formats::parse_picture(raw, "raw");
    REQUIRE(pic);
    auto r = formats::for_each_rle_run(raw, *pic, 0, [](const formats::RleRun&) {}, "raw");
    REQUIRE_FALSE(r);
    CHECK(r.error().code == formats::GfxErrorCode::unsupported_coding);
    const formats::Bytes rle = test::make_picture(2, 1, {test::RleFrame(0).run(0, {1}).done()});
    auto p2 = formats::parse_picture(rle, "rle");
    REQUIRE(p2);
    auto r2 = formats::for_each_rle_run(rle, *p2, 1, [](const formats::RleRun&) {}, "rle");
    REQUIRE_FALSE(r2);
    CHECK(r2.error().code == formats::GfxErrorCode::bad_index);
}
