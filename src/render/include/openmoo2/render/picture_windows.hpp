// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The round windows of a painted hall (#904, docs/design/own-pictures.md): finds the dark discs in a true-colour
// picture, and writes and reads the small text file that lies beside the picture. `openmoo2-tool picture windows`
// makes the file, the council screen reads it; no place of a window stands in the code.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

// One window: an ellipse in pixels of the picture.
struct PictureWindow {
    std::int32_t x = 0;  // the centre
    std::int32_t y = 0;
    std::int32_t w = 0;  // how far it reaches from left to right and from top to bottom
    std::int32_t h = 0;
    // How far it leans, in thousandths: 0 = its axes are upright, above 0 = its right end lies lower.
    std::int32_t lean = 0;
    friend bool operator==(const PictureWindow&, const PictureWindow&) = default;
};

// What the text file beside a picture of a hall says.
struct HallPlaces {
    std::vector<PictureWindow> windows{};  // in the order of the seats
    // How many columns of the 640x480 screen the two candidates stand further to their side than in the original's
    // hall.
    std::int32_t apart = 45;
    friend bool operator==(const HallPlaces&, const HallPlaces&) = default;
};
inline constexpr std::int32_t kMostApart = 110;  // then they touch the edges of the 640x480 screen

inline constexpr std::size_t kMostPictureWindows = 32;
// Fewer windows than the original's hall has seats: the game does not use the picture.
inline constexpr std::size_t kFewestHallSeats = 6;
inline constexpr std::int32_t kSmallestPictureWindow = 8;     // pixels
inline constexpr std::int32_t kLargestWindowPart = 3;         // at most a third of the picture's width and height
inline constexpr std::int32_t kLargestWindowLean = 900;       // thousandths; 1000 would be a line
inline constexpr std::size_t kLargestWindowFile = 16 * 1024;  // bytes

// What counts as a window of the picture.
struct WindowSearch {
    int darkest = 14;   // a pixel of a disc is lighter than this ...
    int lightest = 62;  // ... and darker than this in every colour (black shadows and the wall are none) ...
    int grey = 14;      // ... and its colours differ by less than this
};

// The even dark discs of the picture in the order of the seats: from outside to inside, left before right.
[[nodiscard]] std::vector<PictureWindow> find_picture_windows(const formats::RgbImage& picture,
                                                              const WindowSearch& search = {});

// The text file for a picture of this size, with its explanation; and back. An error names the line and the value;
// every number is checked against the picture's size.
[[nodiscard]] std::string write_hall_places(Size picture, const HallPlaces& places);
[[nodiscard]] Expected<HallPlaces, std::string> parse_hall_places(std::string_view text, Size picture);

}  // namespace openmoo2::render
