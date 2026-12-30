// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/info_codex.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// All columns and rows are those of the 640x480 picture.
constexpr std::int32_t kFrameTop = 418;                   // the pipe above RETURN
constexpr std::int32_t kFrameLeft = 516, kFrameTo = 614;  // the left end of the frame, up to behind the plate
constexpr std::int32_t kPlateRim = 538;                   // a column beside the plate
// The pipes above and below the plates run from one end of the frame to the other: where RETURN's old left joint and
// the right one of CODEX would meet, the plain columns between RETURN's two joints are repeated.
constexpr std::int32_t kPlatesTop = 435, kPlatesEnd = 461;    // the rows between the pipes
constexpr std::int32_t kJointsFrom = 521, kJointsTo = 564;    // the columns of the two joints
constexpr std::int32_t kPlainFrom = 564, kPlainColumns = 31;  // the plain columns
constexpr std::int32_t kWordRow = 444, kWordRows = 9;     // RETURN's letters; the rows above and below are free of them
constexpr std::int32_t kPlateFrom = 547, kPlateTo = 611;  // the shining part of the plate
constexpr formats::Vga6 kInk{2, 2, 2};                    // of the painted letters
constexpr formats::Vga6 kHeldInk{63, 34, 0};              // of the letters of a held button, as on the leaders screen
constexpr std::int32_t kPulsing = 191;                    // the colour of the chosen entry changes all the time

// The word, drawn after the measures of RETURN's letters: 9 rows, a letter every 9 columns, uprights of two and a half
// columns, level strokes of little more than a row. A digit is the strength of the ink in ninths.
constexpr std::array<std::string_view, kWordRows> kWord{"0037777400377777300677777730067777770775000577",  //
                                                        "0299533602994349920699334992069933340299404992",  //
                                                        "5991000405991019950599001995059900000049949940",  //
                                                        "5990000005990009950599000995059910000005999500",  //
                                                        "5990000005990009950599000995059999930000797000",  //
                                                        "5990000005990009950599000995059910000005999500",  //
                                                        "5991000305991019950599001995059900000049949940",  //
                                                        "0299425902994249920599124992059910020299404992",  //
                                                        "0039999700399999300799999930079999980995000599"};

// The metal and the letters of the painted plate: every colour in it.
std::vector<std::uint8_t> colours_of_plate(const render::Framebuffer8& picture, render::Point moved) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = kInfoReturn.y; y < kInfoReturn.y + kInfoReturn.h; ++y) {
        for (std::int32_t x = kPlateFrom; x < kPlateTo; ++x) {
            out.push_back(picture.at({x + moved.x, y + moved.y}));
        }
    }
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

// Paints the second plate into the picture.
void add_plate(render::Framebuffer8& picture, const formats::PalettePart& colours) {
    const render::Framebuffer8 old = picture;
    const render::Point moved{picture.width() - kScreenSize.w, picture.height() - kScreenSize.h};
    const auto was = [&](std::int32_t x, std::int32_t y) { return old.at({x + moved.x, y + moved.y}); };
    const auto put = [&](std::int32_t x, std::int32_t y, std::uint8_t colour) {
        picture.pixels()[static_cast<std::size_t>(y + moved.y) * static_cast<std::size_t>(picture.width()) +
                         static_cast<std::size_t>(x + moved.x)] = colour;
    };
    // The left end of the frame moves with a plate in it; between the two plates the frame goes on plainly, and so do
    // the pipes above and below them, without a joint (#2480).
    for (std::int32_t y = kFrameTop; y < kScreenSize.h; ++y) {
        for (std::int32_t x = kFrameLeft; x < kFrameTo; ++x) {
            put(x - kCodexColumns, y, was(x, y));
        }
        if (y >= kPlatesTop && y < kPlatesEnd) {
            for (std::int32_t x = kFrameTo - kCodexColumns; x < kPlateFrom - 1; ++x) {
                put(x, y, was(kPlateRim, y));
            }
            continue;
        }
        for (std::int32_t x = kJointsFrom; x < kJointsTo; ++x) {
            put(x, y, was(kPlainFrom + (x - kJointsFrom) % kPlainColumns, y));
        }
    }
    // The word: the metal goes evenly from the free row above RETURN's letters to the one below them, ink on it.
    const std::vector<std::uint8_t> known = colours_of_plate(old, moved);
    const auto rgb = [&colours](std::uint8_t index) {
        const std::size_t at = static_cast<std::size_t>(index) - colours.start;
        return index >= colours.start && at < colours.colours.size() ? colours.colours[at] : formats::Vga6{};
    };
    const auto nearest = [&](const std::array<std::int32_t, 3>& wanted) {
        std::int32_t least = std::numeric_limits<std::int32_t>::max();
        std::uint8_t out = known.front();
        for (const std::uint8_t index : known) {
            const formats::Vga6 c = rgb(index);
            const std::int32_t r = c.r - wanted[0], g = c.g - wanted[1], b = c.b - wanted[2];
            if (const std::int32_t far = r * r + g * g + b * b; far < least) {
                least = far;
                out = index;
            }
        }
        return out;
    };
    constexpr auto kWordColumns = static_cast<std::int32_t>(kWord.front().size());
    constexpr std::int32_t kWordFrom = (kPlateFrom + kPlateTo - kWordColumns) / 2;
    for (std::int32_t row = 0; row < kWordRows; ++row) {
        for (std::int32_t x = kPlateFrom; x < kPlateTo; ++x) {
            const formats::Vga6 above = rgb(was(x, kWordRow - 1));
            const formats::Vga6 below = rgb(was(x, kWordRow + kWordRows));
            const std::int32_t column = x - kWordFrom;
            const std::int32_t strong =
                column >= 0 && column < kWordColumns
                    ? kWord.at(static_cast<std::size_t>(row))[static_cast<std::size_t>(column)] - '0'
                    : 0;
            const auto mixed = [&](std::int32_t a, std::int32_t b, std::int32_t letter) {
                const std::int32_t metal = (a * (kWordRows - row) + b * (row + 1)) / (kWordRows + 1);
                return metal + (letter - metal) * strong / 9;
            };
            put(x - kCodexColumns, kWordRow + row,
                nearest({mixed(above.r, below.r, kInk.r), mixed(above.g, below.g, kInk.g),
                         mixed(above.b, below.b, kInk.b)}));
        }
    }
}

}  // namespace

render::Rect codex_field(const InfoPlaces& places) noexcept {
    const std::int32_t x = kInfoReturn.x - kCodexColumns;
    return {x + places.extra(), kInfoReturn.y + places.down(), kFrameTo - kCodexColumns - x, kInfoReturn.h};
}

render::Rect return_field(const InfoPlaces& places) noexcept {
    const std::int32_t from = places.codex ? kFrameTo - kCodexColumns : kInfoReturn.x;
    return {from + places.extra(), kInfoReturn.y + places.down(), kInfoReturn.x + kInfoReturn.w - from, kInfoReturn.h};
}

render::Sprite return_beside_codex(const render::Sprite& pressed) {
    const PixelImage whole = to_pixels(pressed);
    PixelImage part = cropped(whole, {kOldFrameEnd, 0, whole.size.w - kOldFrameEnd, whole.size.h});
    // Its first and last rows hold the edge of the old joint: nothing is drawn there, the pipes stay as they are.
    const std::int32_t joint = std::min(kJointsTo - kInfoReturn.x - kOldFrameEnd, part.size.w);
    for (std::int32_t y = 0; y < part.size.h; ++y) {
        if (const std::int32_t row = kInfoReturn.y + y; row >= kPlatesTop && row < kPlatesEnd) {
            continue;
        }
        for (std::int32_t x = 0; x < joint; ++x) {
            part.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(part.size.w) +
                        static_cast<std::size_t>(x)] = PixelImage::kClear;
        }
    }
    const auto over = [&part](std::uint8_t ground) {
        render::Framebuffer8 out(part.size, ground);
        for (std::size_t i = 0; i < part.pixels.size(); ++i) {
            if (part.pixels[i] != PixelImage::kClear) {
                out.pixels()[i] = static_cast<std::uint8_t>(part.pixels[i]);
            }
        }
        return out;
    };
    return make_holed_sprite(over(0), over(1));
}

bool shows_press(const render::Sprite& background, const render::Sprite& pressed, render::Point at) {
    const PixelImage under = to_pixels(background);
    const PixelImage over = to_pixels(pressed);
    for (std::int32_t y = 0; y < pressed.size.h; ++y) {
        for (std::int32_t x = 0; x < pressed.size.w; ++x) {
            const std::int16_t dot = over.at(x, y);
            if (dot != PixelImage::kClear && dot != under.at(x + at.x, y + at.y)) {
                return true;
            }
        }
    }
    return false;
}

render::Sprite pressed_plate(const render::Sprite& frame, render::Point at, const formats::PalettePart& colours) {
    render::Framebuffer8 picture(frame.size, 0);
    render::draw_sprite(picture, frame, {0, 0}, nullptr);
    const auto rgb = [&colours](std::int32_t index) {
        const std::int32_t place = index - static_cast<std::int32_t>(colours.start);
        return place >= 0 && place < static_cast<std::int32_t>(colours.colours.size())
                   ? colours.colours[static_cast<std::size_t>(place)]
                   : formats::Vga6{};
    };
    // Colours that change while the screen is open are not used.
    const auto changes = [](std::int32_t index) {
        return index == kPulsing ||
               std::ranges::any_of(kInfoEmpires.spare, [index](const auto& s) { return s.entry == index; });
    };
    const auto nearest = [&](const std::array<std::int32_t, 3>& wanted) {
        std::int32_t least = std::numeric_limits<std::int32_t>::max();
        std::uint8_t out = 0;
        for (std::int32_t index = 1; index < 256; ++index) {
            const formats::Vga6 c = rgb(index);
            const std::int32_t r = c.r - wanted[0], g = c.g - wanted[1], b = c.b - wanted[2];
            if (const std::int32_t far = r * r + g * g + b * b; far < least && !changes(index)) {
                least = far;
                out = static_cast<std::uint8_t>(index);
            }
        }
        return out;
    };
    const auto light = [](const formats::Vga6& c) { return c.r + c.g + c.b; };
    // A dot of the plate; where there is ink, the word is lit. The metal under it lies evenly between the free rows
    // above and below the letters.
    constexpr std::int32_t kFirst = kWordRow - kInfoPlate.y;
    constexpr std::int32_t kFaint = 15;  // percent: less ink is grain of the metal
    const auto lit = [&](std::int32_t x, std::int32_t y) {
        const std::uint8_t dot = picture.at({at.x + x, at.y + y});
        const std::int32_t row = y - kFirst;
        if (row < 0 || row >= kWordRows) {
            return dot;
        }
        const formats::Vga6 above = rgb(picture.at({at.x + x, at.y + kFirst - 1}));
        const formats::Vga6 below = rgb(picture.at({at.x + x, at.y + kFirst + kWordRows}));
        const auto metal = [&](std::int32_t a, std::int32_t b) {
            return (a * (kWordRows - row) + b * (row + 1)) / (kWordRows + 1);
        };
        const std::array<std::int32_t, 3> ground{metal(above.r, below.r), metal(above.g, below.g),
                                                 metal(above.b, below.b)};
        const std::int32_t bright = ground[0] + ground[1] + ground[2];
        const std::int32_t range = std::max(bright - light(kInk), 1);
        const std::int32_t ink = std::clamp((bright - light(rgb(dot))) * 100 / range, 0, 100);
        if (ink < kFaint) {
            return dot;
        }
        const auto mixed = [ink](std::int32_t from, std::int32_t to) { return from + (to - from) * ink / 100; };
        return nearest({mixed(ground[0], kHeldInk.r), mixed(ground[1], kHeldInk.g), mixed(ground[2], kHeldInk.b)});
    };
    // The face goes one dot to the right and down; above it lies the dark line from below the plate, left of it the
    // rim.
    render::Framebuffer8 out({kInfoPlate.w, kInfoPlate.h}, 0);
    for (std::int32_t y = 0; y < kInfoPlate.h; ++y) {
        for (std::int32_t x = 0; x < kInfoPlate.w; ++x) {
            out.put({x, y}, y == 0   ? picture.at({at.x + x, at.y + kInfoPlate.h})
                            : x == 0 ? picture.at({at.x - 1, at.y + y})
                                     : lit(x - 1, y - 1));
        }
    }
    return make_holed_sprite(out, out);
}

render::Point graph_button_at(const InfoPlaces& places, std::size_t graph) noexcept {
    constexpr std::array<std::int32_t, 4> kColumns{233, 323, 404, 457};
    constexpr std::int32_t kRow = 427;
    constexpr std::int32_t kUpper = 415, kLower = 436;  // the graph's plate ends at row 413, the field at 455
    constexpr std::int32_t kEnough = 60;  // the row ends at column 498, and the frame begins at 442 of 640
    if (places.codex && places.extra() < kEnough) {
        return {kColumns.at(graph % 2), (graph < 2 ? kUpper : kLower) + places.down()};
    }
    return {kColumns.at(graph), kRow + places.down()};
}

render::Point more_button_at(const InfoPlaces& places) noexcept {
    constexpr std::int32_t kLast = 382;  // its 58 columns end two before the frame
    const std::int32_t x = 385 + places.middle();
    return {places.codex ? std::min(x, kLast + places.extra()) : x, 427 + places.down()};
}

render::Sprite with_codex(const render::Sprite& frame, const InfoPlaces& places, const formats::PalettePart& colours) {
    if (frame.size != render::Size{places.width, places.height}) {
        return frame;
    }
    const render::ClipRect whole{0, 0, frame.size.w - 1, frame.size.h - 1};
    const auto over = [&](std::uint8_t ground) {
        render::Framebuffer8 picture(frame.size, ground);
        render::draw_sprite(picture, frame, {0, 0}, &whole);
        add_plate(picture, colours);
        return picture;
    };
    return make_holed_sprite(over(0), over(1));
}

}  // namespace openmoo2::ui
