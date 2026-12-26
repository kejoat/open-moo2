// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own pictures in every format (#1177): the right colours, and that cut, damaged, huge and rare files are
// refused. The pictures are made up (tests/fuzz/make_picture_seeds.py): 48x32, red and green above, blue and grey
// below.
#include "openmoo2/formats/picture_file.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../picture_seeds.hpp"

using namespace openmoo2;
using formats::PictureFault;
using formats::PictureKind;
using Bytes = std::vector<std::uint8_t>;
using Colour = std::array<int, 3>;

namespace {

constexpr std::uint32_t kWide = 48;
constexpr std::uint32_t kHigh = 32;
constexpr std::array<Colour, 4> kFlag{{{200, 40, 40}, {40, 170, 60}, {40, 60, 190}, {128, 128, 128}}};

// The colour in the middle of one of the four squares.
Colour middle(const formats::RgbImage& picture, std::size_t square) {
    const std::size_t x = (kWide / 4) + (square % 2 * (kWide / 2));
    const std::size_t y = (kHigh / 4) + (square / 2 * (kHigh / 2));
    const std::uint8_t* at = &picture.rgb[((y * picture.width) + x) * 3];
    return {at[0], at[1], at[2]};
}

// Whether two colours are the same but for what a lossy format changes.
bool near(const Colour& a, const Colour& b, int most) {
    return std::abs(a[0] - b[0]) <= most && std::abs(a[1] - b[1]) <= most && std::abs(a[2] - b[2]) <= most;
}

struct Good {
    std::string name;
    PictureKind kind;
    int most = 0;  // difference of a colour
};
const std::vector<Good>& good_files() {
    static const std::vector<Good> files = {
        {"jpeg", PictureKind::jpeg, 4},
        {"jpeg-progressive", PictureKind::jpeg, 4},
        {"jpeg-restart", PictureKind::jpeg, 4},
        {"jpeg-usual", PictureKind::jpeg, 8},
        {"webp", PictureKind::webp, 16},
        {"webp-lossless", PictureKind::webp, 0},
        {"gif", PictureKind::gif, 0},
        {"gif-interlaced", PictureKind::gif, 0},
        {"gif-two-pictures", PictureKind::gif, 0},
        {"bmp", PictureKind::bmp, 0},
        {"bmp-top-first", PictureKind::bmp, 0},
        {"bmp-packed", PictureKind::bmp, 0},
        {"tga", PictureKind::tga, 0},
        {"tga-packed", PictureKind::tga, 0},
    };
    return files;
}

}  // namespace

TEST_CASE("picture files: every format gives the size and the colours of the picture (#1177)", "[formats][picture]") {
    for (const Good& file : good_files()) {
        INFO(file.name);
        const Bytes bytes = test::picture_seed(file.name);
        REQUIRE_FALSE(bytes.empty());
        CHECK(formats::picture_kind(bytes) == file.kind);
        const auto size = formats::picture_size(bytes);
        REQUIRE(size);
        CHECK(size->width == kWide);
        CHECK(size->height == kHigh);
        const auto picture = formats::decode_picture(bytes);
        INFO((picture ? std::string{} : picture.error().detail));
        REQUIRE(picture);
        REQUIRE(picture->rgb.size() == std::size_t{kWide} * kHigh * 3);
        for (std::size_t square = 0; square < kFlag.size(); ++square) {
            const Colour seen = middle(*picture, square);
            INFO("square " << square << ": " << seen[0] << " " << seen[1] << " " << seen[2]);
            CHECK(near(seen, kFlag[square], file.most));
        }
    }
}

TEST_CASE("picture files: a grey JPEG, and a GIF whose picture fills only a part (#1177)", "[formats][picture]") {
    const auto grey = formats::decode_picture(test::picture_seed("jpeg-grey"));
    REQUIRE(grey);
    CHECK(near(middle(*grey, 0), {88, 88, 88}, 3));
    CHECK(near(middle(*grey, 3), {128, 128, 128}, 3));
    const auto part = formats::decode_picture(test::picture_seed("gif-small-frame"));
    REQUIRE(part);
    CHECK(part->width == kWide);
    CHECK(middle(*part, 0) == kFlag[0]);
    CHECK(middle(*part, 3) == Colour{0, 0, 0});
}

TEST_CASE("picture files: a PNG is read as our own reader reads it (#1177)", "[formats][picture]") {
    Bytes rgb(std::size_t{5} * 4 * 3);
    for (std::size_t i = 0; i < rgb.size(); ++i) {
        rgb[i] = static_cast<std::uint8_t>(i * 37);
    }
    const Bytes png = formats::encode_png_rgb(5, 4, rgb);
    CHECK(formats::picture_kind(png) == PictureKind::png);
    const auto picture = formats::decode_picture(png);
    REQUIRE(picture);
    CHECK(picture->rgb == rgb);
    // The limit of the caller counts, and a cut file is refused.
    CHECK(formats::decode_picture(png, 19).error().fault == PictureFault::too_large);
    CHECK(formats::picture_size(png, 20));
    CHECK_FALSE(formats::decode_picture(std::span(png).first(png.size() / 2)));
}

TEST_CASE("picture files: too large, rare and unknown files are refused with their reason (#1177)",
          "[formats][picture]") {
    struct Bad {
        std::string name;
        PictureFault fault;
    };
    for (const Bad& file : std::vector<Bad>{{"jpeg-huge", PictureFault::too_large},
                                            {"webp-huge", PictureFault::too_large},
                                            {"gif-huge", PictureFault::too_large},
                                            {"tga-huge", PictureFault::too_large},
                                            {"jpeg-cmyk", PictureFault::unsupported},
                                            {"jpeg-12-bit", PictureFault::unsupported},
                                            {"jpeg-arithmetic", PictureFault::unsupported},
                                            {"jpeg-no-height", PictureFault::unsupported},
                                            {"webp-animated", PictureFault::unsupported},
                                            {"bmp-jpeg-inside", PictureFault::unsupported}}) {
        INFO(file.name);
        const Bytes bytes = test::picture_seed(file.name);
        REQUIRE_FALSE(bytes.empty());
        const auto size = formats::picture_size(bytes);
        REQUIRE_FALSE(size);
        INFO(size.error().detail);
        CHECK(size.error().fault == file.fault);
        const auto picture = formats::decode_picture(bytes);
        REQUIRE_FALSE(picture);
        CHECK(picture.error().fault == file.fault);
        CHECK_FALSE(picture.error().detail.empty());
    }
    // Whole from its first mark to its last, but with nothing between them that is a picture.
    const auto empty = formats::decode_picture(test::picture_seed("jpeg-no-picture"));
    REQUIRE_FALSE(empty);
    CHECK(empty.error().fault == PictureFault::damaged);
    CHECK(empty.error().detail == "JPEG without picture data");
    // The library has a limit of its own for the largest numbers of a BMP.
    CHECK_FALSE(formats::picture_size(test::picture_seed("bmp-huge")));
    for (const std::string text : {"", "x", "BM", "GIF89a", "\xFF\xD8\xFF", "a text that is no picture at all"}) {
        const Bytes bytes(text.begin(), text.end());
        CHECK_FALSE(formats::picture_size(bytes));
        CHECK_FALSE(formats::decode_picture(bytes));
    }
    const std::string text = "a text that is no picture at all";
    CHECK(formats::decode_picture(Bytes(text.begin(), text.end())).error().fault == PictureFault::unknown_kind);
    // The pixels the caller allows.
    CHECK(formats::picture_size(test::picture_seed("jpeg"), std::uint64_t{kWide} * kHigh));
    CHECK(formats::decode_picture(test::picture_seed("jpeg"), (std::uint64_t{kWide} * kHigh) - 1).error().fault ==
          PictureFault::too_large);
}

TEST_CASE("picture files: a file that ends too early is never half a picture (#1177)", "[formats][picture]") {
    for (const Good& file : good_files()) {
        const Bytes whole = test::picture_seed(file.name);
        const auto right = formats::decode_picture(whole);
        REQUIRE(right);
        std::size_t shortest = whole.size();
        for (std::size_t end = 0; end < whole.size(); end += end < 700 ? 1 : 13) {
            const auto picture = formats::decode_picture(std::span(whole).first(end));
            if (picture) {  // only bytes behind the picture are missing
                shortest = std::min(shortest, end);
                if (picture->rgb != right->rgb) {
                    FAIL(file.name << " cut after " << end << " bytes gives another picture");
                }
            }
        }
        INFO(file.name << ": " << whole.size() << " bytes, whole from " << shortest);
        CHECK(shortest > whole.size() / 3);
    }
}

TEST_CASE("picture files: what lies in memory behind the end of a file is never read (#1177)", "[formats][picture]") {
    // The same cut file with its true rest behind it and with other bytes there: one byte read too far makes a
    // difference. An optimising compiler has already lost such a check of the library (wuffs_library.cpp).
    for (const Good& file : good_files()) {
        const Bytes whole = test::picture_seed(file.name);
        REQUIRE_FALSE(whole.empty());
        for (std::size_t end = 0; end < whole.size(); end += end < 700 ? 1 : 13) {
            const auto right = formats::decode_picture(std::span(whole).first(end));
            for (const std::uint8_t other : {std::uint8_t{0x00}, std::uint8_t{0x01}, std::uint8_t{0xFF}}) {
                Bytes changed = whole;
                std::fill(changed.begin() + static_cast<std::ptrdiff_t>(end), changed.end(), other);
                const auto read = formats::decode_picture(std::span(std::as_const(changed)).first(end));
                const bool same = read.has_value() == right.has_value() &&
                                  (read ? read->rgb == right->rgb : read.error().detail == right.error().detail);
                if (!same) {
                    FAIL(file.name << " cut after " << end << " bytes: the bytes behind it (" << int{other}
                                   << ") count");
                }
            }
        }
    }
}

TEST_CASE("picture files: changed bytes give an error or a picture of the size in the header (#1177)",
          "[formats][picture]") {
    constexpr std::uint64_t kMost = 256 * 1024;
    std::uint32_t seed = 1177;
    const auto next = [&seed](std::size_t below) {
        seed = (seed * 1664525U) + 1013904223U;
        return static_cast<std::size_t>(seed >> 8) % below;
    };
    for (const Good& file : good_files()) {
        const Bytes whole = test::picture_seed(file.name);
        REQUIRE_FALSE(whole.empty());
        for (int n = 0; n < 400; ++n) {
            Bytes bad = whole;
            for (std::size_t k = next(4); k < 4; ++k) {
                bad[next(n % 2 == 0 ? std::min<std::size_t>(bad.size(), 200) : bad.size())] =
                    static_cast<std::uint8_t>(next(256));
            }
            const auto picture = formats::decode_picture(bad, kMost);
            if (!picture) {
                continue;
            }
            const auto size = formats::picture_size(bad, kMost);
            const std::uint64_t pixels = std::uint64_t{picture->width} * picture->height;
            if (!size || size->width != picture->width || size->height != picture->height || pixels > kMost ||
                picture->rgb.size() != pixels * 3) {
                FAIL(file.name << ", change " << n << ": not the size of the header");
            }
        }
    }
}
