// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Makes a PNG of a mod into a picture entry (own_picture.hpp).
#include "openmoo2/formats/own_picture.hpp"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::formats {
namespace {

using Dot = std::array<std::uint8_t, 4>;  // red, green, blue, how far it covers

constexpr std::uint8_t kSolid = 255;

std::uint32_t key_of(const Dot& d) noexcept {
    return (static_cast<std::uint32_t>(d[0]) << 24U) | (static_cast<std::uint32_t>(d[1]) << 16U) |
           (static_cast<std::uint32_t>(d[2]) << 8U) | d[3];
}

bool is_blend(const PictureSlot& slot, std::size_t number) noexcept {
    return slot.picture.translucent() && number >= kBlendFirst;
}

// How an author sees each number: a colour, or the blend colour with its percentage.
std::array<Dot, 256> dots_of(const PictureSlot& slot) {
    std::array<Dot, 256> out{};
    for (std::size_t n = 0; n < out.size(); ++n) {
        if (is_blend(slot, n)) {
            const BlendColour& b = slot.blends.at(n - kBlendFirst);
            const auto part = [](std::uint8_t v) { return expand_6bit(std::min<std::uint8_t>(v, 63)); };
            out.at(n) = {part(b.r), part(b.g), part(b.b),
                         static_cast<std::uint8_t>(std::min(255, b.percent * 255 / 100))};
        } else {
            const Vga6& c = slot.ways.front().at(n);
            out.at(n) = {expand_6bit(c.r), expand_6bit(c.g), expand_6bit(c.b), kSolid};
        }
    }
    return out;
}

Expected<Frame, std::string> frame_of(const PictureSlot& slot) {
    auto frame = decode_frame(slot.entry, slot.picture, 0);
    if (!frame) {
        return Unexpected<std::string>{frame.error().message};
    }
    return std::move(*frame);
}

// free_numbers() of a picture with these dots.
std::vector<std::uint8_t> numbers_for(const PictureSlot& slot, const Frame& frame) {
    std::array<bool, 256> used{};
    for (std::size_t i = 0; i < frame.pixels.size(); ++i) {
        if (frame.mask[i] != 0) {
            used.at(frame.pixels[i]) = true;
        }
    }
    std::vector<std::uint8_t> out;
    const auto add = [&](std::size_t n) {
        const Vga6& colour = slot.ways.front().at(n);
        const auto same = [&](const Vga6Palette& p) { return p.at(n) == colour; };
        if (!is_blend(slot, n) &&
            (used.at(n) || (!slot.without_colour.at(n) && std::ranges::all_of(slot.ways, same)))) {
            out.push_back(static_cast<std::uint8_t>(n));
        }
    };
    for (const bool own : {true, false}) {
        for (std::size_t n = 1; n < used.size(); ++n) {
            if (used.at(n) == own) {
                add(n);
            }
        }
    }
    // 0 comes last: where the edge of the map cuts a picture it is not drawn, and in a raw picture nowhere.
    if (slot.picture.coding() != FrameCoding::raw) {
        add(0);
    }
    return out;
}

void put16(std::vector<std::uint8_t>& out, std::size_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
}

// A frame of runs (docs/re/formats/lbx-images.md "RLE sprite"). `cuts` = where a run of the data's picture begins: at
// the edge of the map a picture is drawn run by run, so dots that stayed keep their runs.
std::vector<std::uint8_t> runs_of(const Frame& f, std::size_t width, std::size_t height,
                                  const std::vector<bool>& cuts) {
    constexpr std::size_t kEnd = 1000;  // so many rows down ends a frame, as in the files
    std::vector<std::uint8_t> out;
    std::size_t at_row = 0;
    bool begun = false;
    for (std::size_t y = 0; y < height; ++y) {
        std::size_t column = 0;  // behind the last run of this row
        for (std::size_t x = 0; x < width;) {
            const std::size_t first = y * width + x;
            if (f.mask[first] == 0) {
                ++x;
                continue;
            }
            std::size_t count = 1;
            while (x + count < width && f.mask[first + count] != 0 && !cuts[first + count]) {
                ++count;
            }
            if (!begun) {
                put16(out, 1);
                put16(out, y);
                begun = true;
            } else if (y > at_row) {
                put16(out, 0);
                put16(out, y - at_row);
            }
            at_row = y;
            put16(out, count);
            put16(out, x - column);
            out.insert(out.end(), f.pixels.begin() + static_cast<std::ptrdiff_t>(first),
                       f.pixels.begin() + static_cast<std::ptrdiff_t>(first + count));
            if (count % 2 != 0) {
                out.push_back(0);
            }
            x += count;
            column = x;
        }
    }
    if (!begun) {  // nothing is drawn: the first row lies below the picture
        put16(out, 1);
        put16(out, height);
    }
    put16(out, 0);
    put16(out, kEnd);
    return out;
}

// The data's entry with another frame.
std::vector<std::uint8_t> with_frame(const PictureSlot& slot, const Frame& f) {
    std::vector<std::uint8_t> frame;
    if (slot.picture.coding() == FrameCoding::raw) {
        frame = f.pixels;
    } else {
        std::vector<bool> cuts(f.pixels.size(), false);
        static_cast<void>(for_each_rle_run(slot.entry, slot.picture, 0, [&](const RleRun& run) {
            cuts[run.row * slot.picture.width + run.column] = true;
        }));
        frame = runs_of(f, slot.picture.width, slot.picture.height, cuts);
    }
    const std::size_t start = slot.picture.frame_starts.front();
    std::vector<std::uint8_t> out(slot.entry.begin(), slot.entry.begin() + static_cast<std::ptrdiff_t>(start));
    out.insert(out.end(), frame.begin(), frame.end());
    const std::size_t size = out.size();
    for (std::size_t k = 0; k < 4; ++k) {  // where the one frame ends
        out.at(kPictureHeaderSize + 4 + k) = static_cast<std::uint8_t>((size >> (8 * k)) & 0xFFU);
    }
    return out;
}

// What is wrong with the first of `wrong` dots.
PictureProblem dot_problem(const Dot& dot, std::size_t x, std::size_t y, std::size_t wrong) {
    if (dot[3] != kSolid) {
        return {.en = std::format("dot {},{} is half clear, but here a dot is solid or clear ({} dots do not fit)", x,
                                  y, wrong),
                .de = std::format("Punkt {},{} ist halb durchsichtig, hier ist ein Punkt aber voll oder klar ({} "
                                  "Punkte passen nicht)",
                                  x, y, wrong)};
    }
    const std::string colour = std::format("#{:02x}{:02x}{:02x}", dot[0], dot[1], dot[2]);
    return {.en = std::format("dot {},{} has the colour {}, which is none of this picture's palette ({} dots do not "
                              "fit; openmoo2-tool mod picture writes its colours)",
                              x, y, colour, wrong),
            .de = std::format("Punkt {},{} hat die Farbe {}, die nicht in der Palette dieses Bildes steht ({} Punkte "
                              "passen nicht; openmoo2-tool mod picture schreibt seine Farben)",
                              x, y, colour, wrong)};
}

}  // namespace

std::vector<std::uint8_t> free_numbers(const PictureSlot& slot) {
    const auto frame = frame_of(slot);
    return frame ? numbers_for(slot, *frame) : std::vector<std::uint8_t>{};
}

Expected<RgbaImage, std::string> picture_for_author(const PictureSlot& slot) {
    const auto frame = frame_of(slot);
    if (!frame) {
        return Unexpected<std::string>{frame.error()};
    }
    const std::array<Dot, 256> dots = dots_of(slot);
    RgbaImage out{.width = slot.picture.width, .height = slot.picture.height};
    out.rgba.reserve(frame->pixels.size() * 4);
    for (std::size_t i = 0; i < frame->pixels.size(); ++i) {
        const Dot d = frame->mask[i] != 0 ? dots.at(frame->pixels[i]) : Dot{};
        out.rgba.insert(out.rgba.end(), d.begin(), d.end());
    }
    return out;
}

std::optional<PictureProblem> size_problem(const PictureSlot& slot, PngSize size) {
    const Picture& p = slot.picture;
    if (size.width == p.width && size.height == p.height) {
        return std::nullopt;
    }
    return PictureProblem{
        .en = std::format("the picture has {} x {} dots, the one it replaces has {} x {}: it must be just as large",
                          size.width, size.height, p.width, p.height),
        .de = std::format("das Bild hat {} x {} Punkte, das ersetzte hat {} x {}: Es muss genauso groß sein",
                          size.width, size.height, p.width, p.height),
        .other_copy = true};
}

Expected<std::vector<std::uint8_t>, PictureProblem> own_entry(const PictureSlot& slot, const RgbaImage& image) {
    if (auto wrong = size_problem(slot, {image.width, image.height})) {
        return Unexpected{std::move(*wrong)};
    }
    const auto before = frame_of(slot);
    if (!before || image.rgba.size() != before->pixels.size() * 4) {
        const std::string why = before ? std::format("{} bytes", image.rgba.size()) : before.error();
        return Unexpected{PictureProblem{.en = "the picture of your copy of the game cannot be read: " + why,
                                         .de = "das Bild deiner Kopie des Spiels lässt sich nicht lesen: " + why,
                                         .other_copy = true}};
    }
    const std::array<Dot, 256> dots = dots_of(slot);
    std::unordered_map<std::uint32_t, std::uint8_t> number_of;  // the first number with a colour counts
    for (const std::uint8_t n : numbers_for(slot, *before)) {
        number_of.emplace(key_of(dots.at(n)), n);
    }
    for (std::size_t n = kBlendFirst; n < dots.size(); ++n) {
        if (is_blend(slot, n)) {
            number_of.emplace(key_of(dots.at(n)), static_cast<std::uint8_t>(n));
        }
    }
    Frame now{.pixels = std::vector<std::uint8_t>(before->pixels.size(), 0),
              .mask = std::vector<std::uint8_t>(before->mask.size(), 0)};
    const auto dot_at = [&image](std::size_t i) {
        return Dot{image.rgba[4 * i], image.rgba[4 * i + 1], image.rgba[4 * i + 2], image.rgba[4 * i + 3]};
    };
    std::size_t wrong = 0, first = 0;
    for (std::size_t i = 0; i < now.pixels.size(); ++i) {
        const Dot dot = dot_at(i);
        const Dot& old = dots.at(before->pixels[i]);
        if (before->mask[i] != 0 && (dot == old || (dot[3] == 0 && old[3] == 0))) {
            now.pixels[i] = before->pixels[i];
            now.mask[i] = 1;
        } else if (dot[3] == 0) {
            continue;  // clear, whatever colour an editor has left there
        } else if (const auto found = number_of.find(key_of(dot)); found != number_of.end()) {
            now.pixels[i] = found->second;
            now.mask[i] = 1;
        } else {
            first = wrong == 0 ? i : first;
            ++wrong;
        }
    }
    if (wrong > 0) {
        PictureProblem why = dot_problem(dot_at(first), first % slot.picture.width, first / slot.picture.width, wrong);
        // Another copy may have the colour: some are allowed only because its own picture has them.
        why.other_copy = true;
        return Unexpected{std::move(why)};
    }
    return with_frame(slot, now);
}

}  // namespace openmoo2::formats
