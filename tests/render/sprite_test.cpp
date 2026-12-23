// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sprites drawn with the original's clipping rules (docs/re/formats/lbx-images.md "Drawing and clipping"). Synthetic
// pictures only.
#include "openmoo2/render/sprite.hpp"

#include <catch2/catch_test_macros.hpp>

#include "../formats/gfx_builder.hpp"
#include "openmoo2/formats/picture.hpp"

using namespace openmoo2;
using test::make_picture;
using test::RleFrame;

namespace {

// A sprite from a made-up picture entry, and a board to draw on.
render::Sprite sprite_of(const formats::Bytes& entry, std::size_t frame = 0) {
    auto pic = formats::parse_picture(entry, "test");
    REQUIRE(pic);
    auto s = render::make_sprite(entry, *pic, frame, "test");
    REQUIRE(s);
    return *s;
}

// 6x2 picture: row 0 = skip 1, {5, 0, 7}; then skip 1 more, {4} (column 5); row 1 = skip 2, {6, 7, 8, 9}.
formats::Bytes test_picture() {
    return make_picture(6, 2, {RleFrame(0).run(1, {5, 0, 7}).run(1, {4}).down(1).run(2, {6, 7, 8, 9}).done()});
}

render::Framebuffer8 board() {
    return render::Framebuffer8({16, 8}, 99);
}

}  // namespace

TEST_CASE("sprite: runs keep the column before their skip", "[render][sprite]") {
    const render::Sprite s = sprite_of(test_picture());
    REQUIRE(s.coding == render::Sprite::Coding::rle);
    REQUIRE(s.runs.size() == 3);
    CHECK(s.runs[0].skip_from == 0);
    CHECK(s.runs[0].column == 1);
    CHECK(s.runs[1].skip_from == 4);
    CHECK(s.runs[1].column == 5);
    CHECK(s.runs[2].row == 1);
    CHECK(s.runs[2].column == 2);
    CHECK(s.bytes == formats::Bytes{5, 0, 7, 4, 6, 7, 8, 9});
}

TEST_CASE("sprite: completely inside, every stored byte is written, 0 included", "[render][sprite]") {
    const render::Sprite s = sprite_of(test_picture());
    for (const bool with_clip : {false, true}) {
        auto fb = board();
        const render::ClipRect clip{0, 0, 15, 7};
        render::draw_sprite(fb, s, {2, 3}, with_clip ? &clip : nullptr);
        CHECK(fb.at({2, 3}) == 99);  // skipped
        CHECK(fb.at({3, 3}) == 5);
        CHECK(fb.at({4, 3}) == 0);  // a stored 0 is opaque
        CHECK(fb.at({5, 3}) == 7);
        CHECK(fb.at({7, 3}) == 4);
        CHECK(fb.at({4, 4}) == 6);
        CHECK(fb.at({7, 4}) == 9);
    }
}

TEST_CASE("sprite: partly clipped, 0 is transparent and the left part is cut", "[render][sprite]") {
    const render::Sprite s = sprite_of(test_picture());
    auto fb = board();
    const render::ClipRect clip{4, 0, 15, 7};  // cuts columns 0..1 of the sprite drawn at x = 2
    render::draw_sprite(fb, s, {2, 3}, &clip);
    CHECK(fb.at({3, 3}) == 99);  // left of the clip
    CHECK(fb.at({4, 3}) == 99);  // the stored 0: transparent in the clipped blitter
    CHECK(fb.at({5, 3}) == 7);
    CHECK(fb.at({7, 3}) == 4);
    CHECK(fb.at({4, 4}) == 6);
}

TEST_CASE("sprite: a run that starts on the right clip column is dropped, one crossing it is cut", "[render][sprite]") {
    const render::Sprite s = sprite_of(test_picture());
    // The left clip makes the draw a clipped one; the right limit is the clip's x2 because the sprite reaches past it.
    auto fb = board();
    const render::ClipRect clip{3, 0, 7, 7};
    render::draw_sprite(fb, s, {2, 3}, &clip);
    CHECK(fb.at({3, 3}) == 5);
    CHECK(fb.at({4, 3}) == 99);  // stored 0: transparent
    CHECK(fb.at({5, 3}) == 7);
    CHECK(fb.at({7, 3}) == 99);  // run {4} starts exactly on the right limit: the original draws nothing
    CHECK(fb.at({4, 4}) == 6);   // run 6 7 8 9 at 4..7 ends on the limit: all four pixels
    CHECK(fb.at({7, 4}) == 9);

    auto fb2 = board();
    const render::ClipRect narrow{3, 0, 6, 7};
    render::draw_sprite(fb2, s, {2, 3}, &narrow);
    CHECK(fb2.at({6, 4}) == 8);  // cut after column 6
    CHECK(fb2.at({7, 4}) == 99);
}

TEST_CASE("sprite: rows above the clip are skipped, rows below it end the draw", "[render][sprite]") {
    const render::Sprite s = sprite_of(test_picture());
    auto top = board();
    const render::ClipRect below_first{0, 4, 15, 7};
    render::draw_sprite(top, s, {2, 3}, &below_first);
    CHECK(top.at({3, 3}) == 99);
    CHECK(top.at({4, 4}) == 6);
    auto bottom = board();
    const render::ClipRect only_first{0, 0, 15, 3};
    render::draw_sprite(bottom, s, {2, 3}, &only_first);
    CHECK(bottom.at({3, 3}) == 5);
    CHECK(bottom.at({4, 4}) == 99);
}

TEST_CASE("sprite: completely outside the clip draws nothing", "[render][sprite]") {
    const render::Sprite s = sprite_of(test_picture());
    auto fb = board();
    const render::ClipRect clip{10, 0, 15, 7};
    render::draw_sprite(fb, s, {2, 3}, &clip);
    for (const std::uint8_t v : fb.pixels()) {
        REQUIRE(v == 99);
    }
}

TEST_CASE("sprite: raw frames skip 0 and clip inclusively", "[render][sprite]") {
    formats::Bytes raw = {1, 0, 2, 3, 4, 0};  // 3x2
    const formats::Bytes entry = make_picture(3, 2, {raw}, 0x01);
    const render::Sprite s = sprite_of(entry);
    REQUIRE(s.coding == render::Sprite::Coding::raw);
    auto fb = board();
    const render::ClipRect clip{0, 0, 3, 7};
    render::draw_sprite(fb, s, {2, 1}, &clip);
    CHECK(fb.at({2, 1}) == 1);
    CHECK(fb.at({3, 1}) == 99);  // 0 transparent
    CHECK(fb.at({4, 1}) == 99);  // right of the clip
    CHECK(fb.at({2, 2}) == 3);
    CHECK(fb.at({3, 2}) == 4);
}

TEST_CASE("sprite: errors name the entry and the frame", "[render][sprite]") {
    const formats::Bytes entry = test_picture();
    auto pic = formats::parse_picture(entry, "X.LBX:1");
    REQUIRE(pic);
    auto bad = render::make_sprite(entry, *pic, 3, "X.LBX:1");
    REQUIRE_FALSE(bad);
    CHECK(bad.error().message.find("X.LBX:1") != std::string::npos);
    CHECK(bad.error().message.find("frame 3") != std::string::npos);
}
