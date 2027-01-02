// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tidied scroll bar of the colonies list (colony_bar.hpp).
#include "openmoo2/ui/colony_bar.hpp"

#include <algorithm>
#include <string_view>

#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// The metal, 13 columns from the left rail to the right one: a letter for each grey, a dot where the screen's own
// picture stays.
constexpr std::string_view kGreys = "345D69b78ce";
constexpr std::array<std::uint8_t, 11> kGreyOf{0x3D, 0x45, 0x51, 0x4D, 0x61, 0x59, 0x69, 0x71, 0x79, 0x82, 0x8A};
constexpr std::int32_t kWidth = 13, kRail = 2;
constexpr std::array<std::string_view, 3> kAboveUp{"..........34.", "6bbbbbbbbbb93", "8643333333476"};
constexpr std::string_view kBesideUp = "86.........86", kBesideDown = ".6.........86";
constexpr std::array<std::string_view, 6> kBelowUp{"8b8eeeeeee88b", "8777777777787", "8888888888888",
                                                   "8888888888888", "c888888888888", ".b.........8b"};
constexpr std::string_view kBesideTrack = ".b.........8b";
constexpr std::array<std::string_view, 6> kAboveDown{".b.........8b", ".788888888887", ".788888888887",
                                                     ".788888888887", ".777777777787", ".643333333476"};
constexpr std::array<std::string_view, 3> kBelowDown{".b8eeeeeee88b", ".7777777777b7", "D33333333333."};

// The round ends from the silver inwards: how much grey of it lies over what is below.
constexpr std::uint8_t kSilver = 121;
constexpr std::array<std::array<std::uint8_t, 9>, 4> kRound{{{121, 113, 97, 81, 77, 81, 97, 113, 121},
                                                             {113, 81, 36, 0, 0, 0, 36, 81, 113},
                                                             {81, 28, 0, 0, 0, 0, 0, 28, 81},
                                                             {45, 0, 0, 0, 0, 0, 0, 0, 45}}};

// What lies in the track: black, or the handle in the original's three blues.
enum Below : std::uint8_t { kBlack, kLight, kMiddle, kDark };
constexpr std::array<std::uint8_t, 4> kBelowInk{0, 0xE6, 0xE5, 0xE4};

// A grey or colour part of 8 bits in the 6 bits of a palette, and back.
constexpr std::uint8_t six_bits(int v) {
    return static_cast<std::uint8_t>((v * 63 + 127) / 255);
}
constexpr int eight_bits(int v) {
    return (v * 255 + 31) / 63;
}

// The nine columns of an arrow from its picture; `mend`: its right half stands on the left, too.
std::shared_ptr<render::Sprite> arrow(const render::Sprite& picture, bool mend) {
    constexpr std::int32_t kAbove = 1;  // row of the picture above the arrow
    if (picture.size.w < kColonyBarButton.w || picture.size.h < kColonyBarButton.h + kAbove) {
        return nullptr;
    }
    const PixelImage pixels = to_pixels(picture);
    auto out = std::make_shared<render::Sprite>();
    out->size = kColonyBarButton;
    out->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < kColonyBarButton.h; ++y) {
        for (std::int32_t x = 0; x < kColonyBarButton.w; ++x) {
            const std::int32_t from = mend ? std::max(x, kColonyBarButton.w - 1 - x) : x;
            out->bytes.push_back(
                static_cast<std::uint8_t>(std::max<std::int16_t>(pixels.at(from, y + kAbove), std::int16_t{0})));
        }
    }
    return out;
}

// The same arrow upside down.
std::shared_ptr<const render::Sprite> upside_down(const render::Sprite& picture) {
    auto out = std::make_shared<render::Sprite>(picture);
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        std::copy_n(picture.bytes.begin() + (picture.size.h - 1 - y) * picture.size.w, picture.size.w,
                    out->bytes.begin() + y * picture.size.w);
    }
    return out;
}

}  // namespace

std::shared_ptr<const ColonyBarArt> make_colony_bar(const formats::Vga6Palette& palette, const render::Sprite& up,
                                                    const render::Sprite& up_pressed) {
    const auto free = arrow(up, true), held = arrow(up_pressed, false);
    if (!free || !held) {
        return nullptr;
    }
    auto art = std::make_shared<ColonyBarArt>();
    art->up = free;
    art->down = upside_down(*free);
    art->up_pressed = held;
    art->down_pressed = upside_down(*held);
    const ColourFinder finder(palette);
    for (const std::uint8_t grey : kGreyOf) {
        const std::uint8_t v = six_bits(grey);
        art->greys.at(grey) = finder.closest({v, v, v});
    }
    // silver * cover + below * (1 - cover), cover = its grey / 121, and then the closest colour the screen has.
    for (std::size_t below = 0; below < kBelowInk.size(); ++below) {
        const formats::Vga6 under = below == kBlack ? formats::Vga6{} : palette.at(kBelowInk.at(below));
        const auto mixed = [](int grey, int part) {
            return six_bits((grey * kSilver + eight_bits(part) * (kSilver - grey) + kSilver / 2) / kSilver);
        };
        for (const auto& row : kRound) {
            for (const std::uint8_t grey : row) {
                art->ends.at(below).at(grey) =
                    grey == 0 ? kBelowInk.at(below)
                              : finder.closest({mixed(grey, under.r), mixed(grey, under.g), mixed(grey, under.b)});
            }
        }
    }
    return art;
}

ColonyBarPlace colony_bar_place(const ColoniesListLayout& layout) noexcept {
    return {.left = 620 + layout.extra(), .top = 37, .bottom = 316 + layout.boxes_down()};
}

ColonyBarHandle colony_bar_handle(const ColoniesListLayout& layout, std::size_t count, std::size_t first) noexcept {
    const auto total = static_cast<std::int32_t>(count), rows = static_cast<std::int32_t>(layout.rows());
    const ColonyBarPlace place = colony_bar_place(layout);
    const std::int32_t whole = place.bottom - place.top;
    if (total < rows) {
        return {};
    }
    if (total == rows) {
        return {.first = place.top, .last = place.bottom};
    }
    // As long as the original's, which has a track of eight rows less.
    const std::int32_t length = std::max((rows * layout.bar_height() + total / 2) / total, kColonyBarLeast - 1);
    const std::int32_t at = std::min(static_cast<std::int32_t>(first), total - rows);
    const std::int32_t top = place.top + at * (whole - length) / (total - rows);
    return {.first = top, .last = top + length};
}

void draw_colony_bar(Surface& surface, const ColonyBarArt& art, const ColoniesListLayout& layout, std::size_t count,
                     std::size_t first) {
    const ColonyBarPlace place = colony_bar_place(layout);
    const ColonyBarHandle handle = colony_bar_handle(layout, count, first);
    const std::int32_t left = place.left - kRail;
    const auto metal = [&](std::int32_t y, std::string_view row) {
        for (std::int32_t x = 0; x < kWidth; ++x) {
            if (const char c = row[static_cast<std::size_t>(x)]; c != '.') {
                surface.pixels().put({left + x, y}, art.greys.at(kGreyOf.at(kGreys.find(c))));
            }
        }
    };
    const auto rows = [&](std::int32_t from, const auto& all) {
        for (const std::string_view row : all) {
            metal(from++, row);
        }
    };
    rows(place.up().y - static_cast<std::int32_t>(kAboveUp.size()), kAboveUp);
    for (std::int32_t y = 0; y < kColonyBarButton.h; ++y) {
        metal(place.up().y + y, kBesideUp);
        metal(place.down().y + y, kBesideDown);
    }
    rows(place.up().y + kColonyBarButton.h, kBelowUp);
    rows(place.bottom + 1, kAboveDown);
    rows(place.down().y + kColonyBarButton.h, kBelowDown);
    // The track with what lies in it, below the round ends; the silver row above and below it belongs to them.
    for (std::int32_t y = place.top - 1; y <= place.bottom + 1; ++y) {
        if (y >= place.top && y <= place.bottom) {
            metal(y, kBesideTrack);
            // The picture's outer rail has dark nicks between the lines of the list: they are closed.
            constexpr std::uint8_t kNick = 20;
            const render::Point outer{left, y};
            if (surface.palette()[surface.pixels().at(outer)].r < kNick) {
                surface.pixels().put(outer, art.greys[0x69]);
            }
        }
        const std::int32_t from_end = std::min(y - (place.top - 1), place.bottom + 1 - y);
        for (std::int32_t x = 0; x < kColonyBarButton.w; ++x) {
            Below below = kBlack;
            if (x > 0 && y >= handle.first && y <= handle.last) {
                below = y == handle.last || x == kColonyBarButton.w - 1 ? kDark
                        : y == handle.first || x == 1                   ? kLight
                                                                        : kMiddle;
            }
            const std::uint8_t grey =
                from_end < static_cast<std::int32_t>(kRound.size())
                    ? kRound.at(static_cast<std::size_t>(from_end)).at(static_cast<std::size_t>(x))
                    : std::uint8_t{0};
            surface.pixels().put({place.left + x, y}, grey == 0 ? kBelowInk.at(below) : art.ends.at(below).at(grey));
        }
    }
}

}  // namespace openmoo2::ui
