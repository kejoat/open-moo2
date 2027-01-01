// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Small PNG files (#2819): whatever the picture, the reader gives back every pixel.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <random>
#include <vector>

#include "openmoo2/formats/png.hpp"

using namespace openmoo2;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Writes and reads a picture; the size of its file.
std::size_t there_and_back(std::uint32_t width, std::uint32_t height, const Bytes& rgb) {
    INFO(width << "x" << height);
    const Bytes file = formats::encode_png_rgb(width, height, rgb, formats::PngPacking::small);
    const auto read = formats::decode_png(file);
    REQUIRE(read);
    CHECK(read->width == width);
    CHECK(read->height == height);
    CHECK((read->rgb == rgb));
    return file.size();
}

}  // namespace

TEST_CASE("PNG: a small file holds every pixel (#2819)", "[formats][png]") {
    std::mt19937 dice(2819);  // the same numbers every time
    const auto noise = [&dice](std::size_t count, std::uint32_t kinds) {
        Bytes out(count);
        for (std::uint8_t& b : out) {
            b = static_cast<std::uint8_t>(dice() % kinds * (255 / (kinds - 1)));
        }
        return out;
    };
    // Noise has nothing to save, and is hardly larger than it was. All 256 values, so every code comes.
    CHECK(there_and_back(97, 61, noise(97 * 61 * 3, 256)) < 97 * 61 * 3 * 9 / 8);
    for (const auto& [w, h] : {std::pair{1U, 1U}, {1U, 300U}, {2U, 1U}, {701U, 3U}}) {
        there_and_back(w, h, noise(std::size_t{w} * h * 3, 2));
        there_and_back(w, h, noise(std::size_t{w} * h * 3, 5));
    }
    // What is packed is the difference to the row above, so what the packer shall see is added to it here.
    const auto on_the_row_above = [](Bytes& steps, std::size_t stride) {
        for (std::size_t i = stride; i < steps.size(); ++i) {
            steps[i] = static_cast<std::uint8_t>(steps[i] + steps[i - stride]);
        }
    };
    // Runs of every length, for each length code.
    Bytes runs;
    for (std::size_t length = 1; length <= 300; ++length) {
        runs.insert(runs.end(), length, static_cast<std::uint8_t>(length * 37));
        runs.push_back(static_cast<std::uint8_t>(length));
    }
    runs.resize(runs.size() / 30 * 30);
    on_the_row_above(runs, runs.size() / 10);
    there_and_back(static_cast<std::uint32_t>(runs.size() / 30), 10, runs);
    // The same piece again and again at every distance, also from further back than the format can say.
    // One byte stands before each row: 151 rows of 217 are 32767 back,
    // 32 of 1024 the 32768 that are the most, 99 of 331 one more.
    for (const auto& [width, rows] : {std::pair{1U, 1U}, {72U, 151U}, {341U, 32U}, {110U, 99U}, {110U, 120U}}) {
        INFO(width << " wide, " << rows << " rows back");
        const std::size_t stride = std::size_t{width} * 3;
        Bytes steps = noise(stride * rows, 256);
        const Bytes piece(steps.begin(), steps.begin() + static_cast<std::ptrdiff_t>(stride));
        steps.insert(steps.end(), piece.begin(), piece.end());
        on_the_row_above(steps, stride);
        there_and_back(width, rows + 1, steps);
    }
    // A picture of the game as a window shows it, each dot 4 by 4: a small part of the size.
    const Bytes dots = noise(160 * 120 * 3, 6);
    Bytes large;
    for (std::size_t y = 0; y < 480; ++y) {
        for (std::size_t x = 0; x < 640; ++x) {
            const std::size_t at = (y / 4 * 160 + x / 4) * 3;
            large.insert(large.end(), {dots[at], dots[at + 1], dots[at + 2]});
        }
    }
    CHECK(there_and_back(640, 480, large) < large.size() / 5);
    CHECK(formats::encode_png_rgb(2, 2, Bytes(11), formats::PngPacking::small).empty());
}
