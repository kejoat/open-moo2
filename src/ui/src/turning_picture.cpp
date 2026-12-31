// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/turning_picture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/sprite.hpp"
#include "picture_fit.hpp"

namespace openmoo2::ui {
namespace {

// Every piece of a row that has colours, with its place.
template <typename Use>
void for_each_run(const render::Sprite& sprite, const Use& use) {
    const std::span<const std::uint8_t> bytes{sprite.bytes};
    if (sprite.coding == render::Sprite::Coding::rle) {
        for (const render::SpriteRun& run : sprite.runs) {
            if (run.count > 0) {
                use(render::Point{static_cast<std::int32_t>(run.column), static_cast<std::int32_t>(run.row)},
                    bytes.subspan(run.offset, run.count));
            }
        }
        return;
    }
    for (std::size_t i = 0; i < bytes.size() && sprite.size.w > 0; ++i) {  // raw: 0 is no colour
        if (bytes[i] != 0) {
            const auto at = static_cast<std::int32_t>(i);
            use(render::Point{at % sprite.size.w, at / sprite.size.w}, bytes.subspan(i, 1));
        }
    }
}

// Whether next to nothing changes from frame to frame, from the first clear one on. Of the original's 211 pictures 39,
// all of buildings, change at most 7 percent of their dots and the others at least 31, so the line between them is
// safe.
bool stands_still(const std::vector<PixelImage>& frames, std::size_t clear) {
    constexpr std::size_t kPercent = 20;
    std::size_t seen = 0;
    std::size_t other = 0;
    for (std::size_t f = clear + 1; f < frames.size(); ++f) {
        for (std::size_t i = 0; i < frames[f].pixels.size(); ++i) {
            seen += frames[f].pixels[i] != PixelImage::kClear ? std::size_t{1} : std::size_t{0};
            other += frames[f].pixels[i] != frames[f - 1].pixels[i] ? std::size_t{1} : std::size_t{0};
        }
    }
    return other * 100 < seen * kPercent;
}

// A picture on a coarse grid round the middle of its thing, as wide as that is large: how bright each place is, kNone
// beside the thing.
constexpr int kGrid = 64;
constexpr double kNone = -1;
std::vector<double> on_grid(const PixelImage& image, const formats::PalettePart& colours) {
    double count = 0;
    double across = 0;
    double down = 0;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (image.at(x, y) != PixelImage::kClear) {
                count += 1;
                across += x + 0.5;
                down += y + 0.5;
            }
        }
    }
    std::vector<double> out(static_cast<std::size_t>(kGrid) * kGrid, kNone);
    if (count == 0) {
        return out;
    }
    const double half = 1.6 * std::sqrt(count);  // room for a long thin thing, too
    const auto place = [half](double middle, int n) {
        return static_cast<std::int32_t>(std::floor(middle + ((n + 0.5) / kGrid * 2 - 1) * half));
    };
    for (int row = 0; row < kGrid; ++row) {
        for (int column = 0; column < kGrid; ++column) {
            const std::int32_t at = image.at(place(across / count, column), place(down / count, row));
            if (at == PixelImage::kClear) {
                continue;
            }
            const std::int32_t own = at - colours.start;
            const bool known = own >= 0 && own < static_cast<std::int32_t>(colours.colours.size());
            const formats::Vga6 c = known ? colours.colours[static_cast<std::size_t>(own)] : formats::Vga6{};
            out[static_cast<std::size_t>(row) * kGrid + static_cast<std::size_t>(column)] =
                0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
        }
    }
    return out;
}

// How alike two such pictures are: the part of their shapes that both cover, and half as much whether bright and dark
// lie in the same places.
double likeness(const std::vector<double>& a, const std::vector<double>& b) {
    double both = 0;
    double one = 0;
    double sum_a = 0;
    double sum_b = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const bool in_a = a[i] != kNone;
        const bool in_b = b[i] != kNone;
        one += in_a || in_b ? 1 : 0;
        if (in_a && in_b) {
            both += 1;
            sum_a += a[i];
            sum_b += b[i];
        }
    }
    if (both == 0) {
        return 0;
    }
    double with = 0;
    double own_a = 0;
    double own_b = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != kNone && b[i] != kNone) {
            const double from_a = a[i] - sum_a / both;
            const double from_b = b[i] - sum_b / both;
            with += from_a * from_b;
            own_a += from_a * from_a;
            own_b += from_b * from_b;
        }
    }
    const double spread = std::sqrt(own_a * own_b);
    return both / one + (spread > 0 ? with / spread / 2 : 0);
}

}  // namespace

Expected<std::shared_ptr<const TurningPicture>, std::string> make_turning_picture(
    std::span<const std::shared_ptr<const render::Sprite>> frames, const formats::PalettePart& palette,
    const formats::PalettePart& scene) {
    const std::size_t room = formats::Palette::kColors - kTurningColours;
    if (frames.empty() || palette.colours.empty() || palette.colours.size() > room) {
        return Unexpected<std::string>{
            std::format("a turning picture needs frames and 1 to {} colours, it has {} and {}", room, frames.size(),
                        palette.colours.size())};
    }
    // The part that shows something in any of them. The frames are as large as the original's screen, so they are read
    // from their runs and never unpacked whole.
    render::Point first{INT32_MAX, INT32_MAX};
    render::Point last{-1, -1};
    for (const auto& frame : frames) {
        for_each_run(*frame, [&](const render::Point& at, std::span<const std::uint8_t> bytes) {
            first = {std::min(first.x, at.x), std::min(first.y, at.y)};
            last = {std::max(last.x, at.x + static_cast<std::int32_t>(bytes.size()) - 1), std::max(last.y, at.y)};
        });
    }
    if (last.x < 0) {
        return Unexpected<std::string>{std::string{"a turning picture shows nothing"}};
    }
    auto out = std::make_shared<TurningPicture>();
    out->palette = {.start = kTurningColours, .colours = palette.colours, .marks = palette.marks};
    const int colours = static_cast<int>(palette.colours.size());
    // The window's own colours differ from the scene's. So a colour of the scene that is met gets a place behind the
    // picture's own ones; without a scene, or without room, the value stays as it is.
    std::array<std::int16_t, formats::Palette::kColors> placed{};
    const auto of_scene = [&](std::uint8_t value) {
        if (placed[value] == 0) {
            const bool known = value >= scene.start && value < scene.start + static_cast<int>(scene.colours.size());
            if (!known || out->palette.colours.size() >= room) {
                return static_cast<std::int16_t>(value);
            }
            placed[value] = static_cast<std::int16_t>(kTurningColours + out->palette.colours.size());
            out->palette.colours.push_back(scene.colours[static_cast<std::size_t>(value - scene.start)]);
        }
        return placed[value];
    };
    for (const auto& frame : frames) {
        PixelImage part({last.x - first.x + 1, last.y - first.y + 1});
        for_each_run(*frame, [&](const render::Point& at, std::span<const std::uint8_t> bytes) {
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                const std::uint8_t value = bytes[i];
                const render::Point to{at.x - first.x + static_cast<std::int32_t>(i), at.y - first.y};
                const bool own = value >= palette.start && value < palette.start + colours;
                part.set(to.x, to.y,
                         own ? static_cast<std::int16_t>(value - palette.start + kTurningColours) : of_scene(value));
            }
        });
        out->frames.push_back(std::move(part));
    }
    out->whole = frames.size() > kDisturbedFrames;
    const std::size_t disturbed = out->whole ? kDisturbedFrames : 0;
    out->turns = !stands_still(out->frames, disturbed);
    if (out->turns) {  // one that stands still is not shown
        PictureFit(out->palette).calm(out->frames, disturbed);
    }
    return std::shared_ptr<const TurningPicture>{std::move(out)};
}

std::size_t nearest_frame(const TurningPicture& turning, const PixelImage& still, const formats::PalettePart& colours) {
    const std::vector<double> wanted = on_grid(still, colours);
    std::size_t out = 0;
    double best = -1;
    for (std::size_t f = 0; f < turning.frames.size(); ++f) {
        if (const double now = likeness(wanted, on_grid(turning.frames[f], turning.palette)); now > best) {
            best = now;
            out = f;
        }
    }
    return out;
}

Expected<std::shared_ptr<const TurningPicture>, std::string> load_turning_picture(Assets& assets, int app) {
    const std::string archive = std::format("TANM_{:03}.LBX", app);
    auto read = assets.frames_once(archive, 0);
    if (!read) {
        return Unexpected<std::string>{read.error()};
    }
    const auto scene = assets.picture("SCIENCE.LBX", 0);  // small; its palette is the scene's
    auto out =
        make_turning_picture(read->sprites, read->palette.value_or(formats::PalettePart{}),
                             scene ? (*scene)->palette.value_or(formats::PalettePart{}) : formats::PalettePart{});
    if (!out) {
        return Unexpected<std::string>{archive + ": " + out.error()};
    }
    OPENMOO2_LOG_TRACE("ui", "turning picture {}: {} frames of {}x{}, {}", archive, (*out)->frames.size(),
                       (*out)->frames.front().size.w, (*out)->frames.front().size.h,
                       (*out)->turns ? "turns" : "stands still");
    return out;
}

}  // namespace openmoo2::ui
