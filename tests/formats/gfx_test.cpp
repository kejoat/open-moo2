// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Synthetic tests of the picture, palette and font readers (no game data).
#include <catch2/catch_test_macros.hpp>
#include <random>

#include "gfx_builder.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
using namespace openmoo2::test;

namespace {
// 4 x 3 picture: frame 0 draws a 3-pixel run (odd, padded) at x=1 in row 0 and one pixel at x=0 in row 2.
Bytes sample_frame0() {
    return RleFrame(0).run(1, {5, 6, 7}).down(2).run(0, {9}).done();
}
}  // namespace

TEST_CASE("picture: header, offsets and RLE frame are decoded", "[formats][gfx][picture]") {
    const Bytes e = make_picture(4, 3, {sample_frame0()}, 0, 0, 0);
    const auto pic = parse_picture(e, "T:0");
    REQUIRE(pic.has_value());
    CHECK(pic->width == 4);
    CHECK(pic->height == 3);
    CHECK(pic->frame_count == 1);
    CHECK(pic->coding() == FrameCoding::rle);
    CHECK_FALSE(pic->palette.has_value());
    CHECK(pic->frame_starts.back() == e.size());

    const auto f = decode_frame(e, *pic, 0, "T:0");
    REQUIRE(f.has_value());
    const Bytes px{0, 5, 6, 7, 0, 0, 0, 0, 9, 0, 0, 0};
    const Bytes mask{0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0};
    CHECK(f->pixels == px);
    CHECK(f->mask == mask);
    CHECK(f->size == e.size() - pic->frame_starts[0]);
    CHECK(f->used <= f->size);
}

TEST_CASE("picture: a zero pixel inside a run is drawn, only skips are transparent", "[formats][gfx][picture]") {
    const Bytes e = make_picture(3, 1, {RleFrame(0).run(0, {0, 4}).done()});
    const auto pic = parse_picture(e);
    REQUIRE(pic.has_value());
    const auto f = decode_frame(e, *pic, 0);
    REQUIRE(f.has_value());
    CHECK(f->pixels == Bytes{0, 4, 0});
    CHECK(f->mask == Bytes{1, 1, 0});
}

TEST_CASE("picture: a frame whose first row is below the picture is empty", "[formats][gfx][picture]") {
    const Bytes e = make_picture(2, 2, {RleFrame(5).done()});
    const auto pic = parse_picture(e);
    REQUIRE(pic.has_value());
    const auto f = decode_frame(e, *pic, 0);
    REQUIRE(f.has_value());
    CHECK(f->mask == Bytes(4, 0));
}

TEST_CASE("picture: delta frames are composed from the key frame", "[formats][gfx][picture]") {
    // 3 x 1: frame 0 = pixel at x0, frame 1 adds x1, frame 2 adds x2; key interval 2 starts over at frame 2.
    const std::vector<Bytes> frames{RleFrame(0).run(0, {1}).done(), RleFrame(0).run(1, {2}).done(),
                                    RleFrame(0).run(2, {3}).done()};
    const Bytes e = make_picture(3, 1, frames, 0, 0, 2);
    const auto pic = parse_picture(e);
    REQUIRE(pic.has_value());
    CHECK(decode_frame(e, *pic, 1)->pixels == Bytes{1, 2, 0});
    CHECK(decode_frame(e, *pic, 2)->pixels == Bytes{0, 0, 3});  // key frame: starts on a blank picture
    CHECK(decode_frame_alone(e, *pic, 1)->pixels == Bytes{0, 2, 0});

    const Bytes no_key = make_picture(3, 1, frames, 0, 0, 0);
    const auto pic0 = parse_picture(no_key);
    REQUIRE(pic0.has_value());
    CHECK(decode_frame(no_key, *pic0, 2)->pixels == Bytes{1, 2, 3});

    // for_each_frame and decode_frames give the same frames as decode_frame.
    std::vector<Bytes> seen;
    const auto n = for_each_frame(e, *pic, [&](std::size_t, const Frame& f) { seen.push_back(f.pixels); });
    REQUIRE(n.has_value());
    CHECK(*n == 3);
    REQUIRE(seen.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(seen[i] == decode_frame(e, *pic, i)->pixels);
    }
    const auto all = decode_frames(e, *pic);
    REQUIRE(all.has_value());
    CHECK(all->size() == 3);
}

TEST_CASE("picture: complete frames stand alone", "[formats][gfx][picture]") {
    const std::vector<Bytes> frames{RleFrame(0).run(0, {1, 1}).done(), RleFrame(0).run(1, {2}).done()};
    const Bytes e = make_picture(2, 1, frames, 0x04);
    const auto pic = parse_picture(e);
    REQUIRE(pic.has_value());
    CHECK(pic->complete_frames());
    CHECK(decode_frame(e, *pic, 1)->pixels == Bytes{0, 2});
    CHECK(decode_frame(e, *pic, 1)->mask == Bytes{0, 1});
}

TEST_CASE("picture: raw bitmaps treat 0 as transparent", "[formats][gfx][picture]") {
    const Bytes e = make_picture(2, 2, {Bytes{0, 3, 4, 0}}, 0x01);
    const auto pic = parse_picture(e);
    REQUIRE(pic.has_value());
    CHECK(pic->coding() == FrameCoding::raw);
    const auto f = decode_frame(e, *pic, 0);
    REQUIRE(f.has_value());
    CHECK(f->pixels == Bytes{0, 3, 4, 0});
    CHECK(f->mask == Bytes{0, 1, 1, 0});
    const Bytes short_frame = make_picture(2, 2, {Bytes{1, 2, 3}}, 0x01);
    const auto pic2 = parse_picture(short_frame);
    REQUIRE(pic2.has_value());
    const auto bad = decode_frame(short_frame, *pic2, 0, "T:1");
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().code == GfxErrorCode::frame_too_short);
    CHECK(bad.error().message.find("T:1") != std::string::npos);
}

TEST_CASE("picture: palette part is read and frame 0 starts after it", "[formats][gfx][picture]") {
    const PartSpec part{200, {{1, 2, 3}, {63, 0, 9}}};
    const Bytes e = make_picture(1, 1, {RleFrame(0).run(0, {200}).done()}, 0x08, 0, 0, part);
    const auto pic = parse_picture(e);
    REQUIRE(pic.has_value());
    CHECK(pic->translucent());
    REQUIRE(pic->palette.has_value());
    CHECK(pic->palette->start == 200);
    REQUIRE(pic->palette->colours.size() == 2);
    CHECK(pic->palette->colours[1] == Vga6{63, 0, 9});
    CHECK(pic->frame_starts[0] == 12 + 8 + 4 + 8);
    CHECK(decode_frame(e, *pic, 0)->pixels == Bytes{200});

    Vga6Palette base{};
    base.fill({5, 5, 5});
    const std::array<const PalettePart*, 2> parts{&*pic->palette, nullptr};
    const Vga6Palette composed = compose_palette(base, parts);
    CHECK(composed[199] == Vga6{5, 5, 5});
    CHECK(composed[200] == Vga6{1, 2, 3});
    CHECK(composed[201] == Vga6{63, 0, 9});
    CHECK(composed[202] == Vga6{5, 5, 5});
    CHECK(to_palette(composed).colors[201] == Rgb{255, 0, 36});  // round(9 * 255 / 63) = 36
}

TEST_CASE("picture: malformed entries give errors with values", "[formats][gfx][picture]") {
    CHECK(parse_picture(Bytes(10, 0)).error().code == GfxErrorCode::too_short);
    CHECK(parse_picture(make_picture(0, 3, {RleFrame().done()})).error().code == GfxErrorCode::not_a_picture);
    CHECK(parse_picture(make_picture(2000, 2000, {RleFrame().done()})).error().code == GfxErrorCode::too_large);

    Bytes bad_table = make_picture(2, 2, {RleFrame().done()});
    bad_table[6] = 200;  // frame count 200: the table does not fit
    CHECK(parse_picture(bad_table).error().code == GfxErrorCode::offset_table);

    Bytes bad_end = make_picture(2, 2, {RleFrame().done()});
    bad_end.push_back(0);  // the last offset no longer equals the entry size
    const auto r = parse_picture(bad_end, "X:3");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == GfxErrorCode::frame_offsets);
    CHECK(r.error().message.starts_with("X:3: offset 12"));

    const Bytes too_many =
        make_picture(1, 1, {RleFrame().done()}, 0, 0, 0, PartSpec{250, std::vector<std::array<std::uint8_t, 3>>(10)});
    CHECK(parse_picture(too_many).error().code == GfxErrorCode::palette_part);

    Bytes screen = make_picture(1, 1, {RleFrame().done()}, 0x02);
    const auto pic = parse_picture(screen);
    REQUIRE(pic.has_value());
    CHECK(decode_frame(screen, *pic, 0).error().code == GfxErrorCode::unsupported_coding);

    // RLE run past the width, truncated data, frame index out of range.
    const Bytes wide = make_picture(2, 1, {RleFrame(0).run(0, {1, 2, 3}).done()});
    const auto pw = parse_picture(wide);
    REQUIRE(pw.has_value());
    CHECK(decode_frame(wide, *pw, 0).error().code == GfxErrorCode::run_past_width);
    Bytes cut = RleFrame(0).run(0, {1, 2}).done();
    cut.resize(cut.size() - 4);  // the end record is missing
    const Bytes trunc = make_picture(2, 2, {cut});
    const auto pt = parse_picture(trunc);
    REQUIRE(pt.has_value());
    CHECK(decode_frame(trunc, *pt, 0).error().code == GfxErrorCode::frame_truncated);
    CHECK(decode_frame(trunc, *pt, 7).error().code == GfxErrorCode::bad_index);
}

TEST_CASE("picture: random mutations never crash or read out of bounds", "[formats][gfx][picture]") {
    const Bytes base = make_picture(
        6, 4, {RleFrame(0).run(1, {1, 2, 3}).down(1).run(0, {4}).done(), RleFrame(1).run(2, {9, 9}).done()}, 0, 0, 0,
        PartSpec{10, {{1, 2, 3}}});
    std::mt19937 rng(12345);
    for (int round = 0; round < 3000; ++round) {
        Bytes e = base;
        const int edits = 1 + static_cast<int>(rng() % 4);
        for (int i = 0; i < edits; ++i) {
            e[rng() % e.size()] = static_cast<std::uint8_t>(rng());
        }
        if (rng() % 4 == 0) {
            e.resize(rng() % (e.size() + 1));
        }
        const auto pic = parse_picture(e);
        if (!pic) {
            continue;
        }
        for (std::size_t i = 0; i < pic->frame_count; ++i) {
            (void)decode_frame(e, *pic, i);
        }
    }
}

TEST_CASE("palette entry: colours, cursors and 8-bit expansion", "[formats][gfx][palette]") {
    const Bytes e = make_palette_entry();
    REQUIRE(e.size() == kPaletteEntrySize);
    const auto pe = parse_palette_entry(e, "F:1");
    REQUIRE(pe.has_value());
    CHECK(pe->marks[7] == 1);
    CHECK(pe->colours[10] == Vga6{10, 20, 30});
    CHECK(pe->cursors[3][0] == 4);
    CHECK(pe->cursors[3][1] == 0);
    CHECK(to_palette(pe->colours).colors[63] == Rgb{255, 251, 247});
}

TEST_CASE("palette entry: wrong size and colours above 63 are errors", "[formats][gfx][palette]") {
    Bytes e = make_palette_entry();
    e.pop_back();
    CHECK(parse_palette_entry(e).error().code == GfxErrorCode::bad_palette_entry);
    e = make_palette_entry();
    e[4 * 9 + 2] = 64;
    const auto r = parse_palette_entry(e, "F:2");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().message.find("colour 9") != std::string::npos);
}

TEST_CASE("font: tables, glyph rows and unclipped pixels", "[formats][gfx][font]") {
    const Bytes e = make_font_entry();
    const auto ff = parse_font_file(e, "FONTS.LBX:0");
    REQUIRE(ff.has_value());
    CHECK(ff->blends[3].percent == 30);
    CHECK(ff->blends[3].g == 6);
    const Font& f0 = ff->fonts[0];
    CHECK(f0.height == 2);
    CHECK(f0.hspace == 1);
    CHECK(f0.vspace == 1);
    CHECK(f0.widths['A'] == 3);

    const auto a = decode_glyph(*ff, 0, 'A');
    REQUIRE(a.has_value());
    CHECK(a->advance == 3);
    REQUIRE(a->rows.size() == 2);
    CHECK(a->rows[0] == Bytes{1, 0, 2});
    CHECK(a->rows[1] == Bytes{0, 0, 1});

    const auto b = decode_glyph(*ff, 0, 'B');
    REQUIRE(b.has_value());
    CHECK(b->rows[0] == Bytes{3, 0});
    CHECK(b->rows[1] == Bytes{0, 0, 0, 1});  // drawn beyond the advance width

    const auto none = decode_glyph(*ff, 0, 'C');
    REQUIRE(none.has_value());
    CHECK(none->advance == 0);
    CHECK(decode_glyph(*ff, 6, 'A').error().code == GfxErrorCode::bad_index);
    CHECK(decode_glyph(*ff, 0, 256).error().code == GfxErrorCode::bad_index);
}

TEST_CASE("font: truncated glyph data is an error", "[formats][gfx][font]") {
    Bytes e = make_font_entry();
    e.resize(e.size() - 3);
    const auto ff = parse_font_file(e);
    REQUIRE(ff.has_value());
    const auto b = decode_glyph(*ff, 0, 'B');
    REQUIRE_FALSE(b.has_value());
    CHECK(b.error().code == GfxErrorCode::glyph_truncated);
    CHECK(parse_font_file(Bytes(100, 0)).error().code == GfxErrorCode::bad_font);
    Bytes tall = make_font_entry();
    tall[64 + 1324 + 1] = 0x7F;  // height 32,000
    CHECK(parse_font_file(tall).error().code == GfxErrorCode::bad_font);
}

TEST_CASE("font: text layout and outline styles", "[formats][gfx][font]") {
    const auto ff = parse_font_file(make_font_entry());
    REQUIRE(ff.has_value());
    const std::array<std::uint8_t, kFontColourSlots> colours{10, 11, 12, 13, 14, 15, 16, 17};
    const Bytes text{'A', 'B'};
    const auto r = render_text(*ff, 0, text, colours);
    REQUIRE(r.has_value());
    CHECK(r->advance == (3 + 1) + (2 + 1));
    CHECK(r->height == 2);
    // 'A': (0,0)=slot 0, (2,0)=slot 1, (2,1)=slot 0; 'B' at x=4: (4,0)=slot 2, (7,1)=slot 0.
    const std::vector<TextPixel> expected{{0, 0, 10}, {2, 0, 11}, {2, 1, 10}, {4, 0, 12}, {7, 1, 10}};
    REQUIRE(r->pixels.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CHECK(r->pixels[i].x == expected[i].x);
        CHECK(r->pixels[i].y == expected[i].y);
        CHECK(r->pixels[i].colour == expected[i].colour);
    }

    CHECK(style_passes(0).empty());
    CHECK(style_passes(1).size() == 3);
    CHECK(style_passes(3).size() == 6);
    CHECK(style_passes(4).size() == 8);
    CHECK(style_passes(5).size() == 13);
    CHECK(style_passes(9).empty());

    const Bytes one{'A'};
    const auto s = render_styled(*ff, 0, one, colours, 1, 99);
    REQUIRE(s.has_value());
    // 3 outline passes of the 3 pixels, then the 3 pixels of the text itself.
    REQUIRE(s->pixels.size() == 9 + 3);
    CHECK(s->pixels[0].x == 1);  // first pass (+1,+1) of the pixel at (0,0)
    CHECK(s->pixels[0].y == 1);
    CHECK(s->pixels[0].colour == 99);
    CHECK(s->pixels[9].colour == 10);
}
