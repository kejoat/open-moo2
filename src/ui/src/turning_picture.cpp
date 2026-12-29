// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/turning_picture.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/sprite.hpp"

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

}  // namespace

Expected<std::shared_ptr<const TurningPicture>, std::string> make_turning_picture(
    const std::vector<std::shared_ptr<const render::Sprite>>& frames, const formats::PalettePart& palette) {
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
    for (const auto& frame : frames) {
        PixelImage part({last.x - first.x + 1, last.y - first.y + 1});
        for_each_run(*frame, [&](const render::Point& at, std::span<const std::uint8_t> bytes) {
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                const int value = bytes[i];
                const bool own = value >= palette.start && value < palette.start + colours;
                part.set(at.x - first.x + static_cast<std::int32_t>(i), at.y - first.y,
                         static_cast<std::int16_t>(own ? value - palette.start + kTurningColours : value));
            }
        });
        out->frames.push_back(std::move(part));
    }
    return std::shared_ptr<const TurningPicture>{std::move(out)};
}

Expected<std::shared_ptr<const TurningPicture>, std::string> load_turning_picture(Assets& assets, int app) {
    const std::string archive = std::format("TANM_{:03}.LBX", app);
    auto picture = assets.picture(archive, 0);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    std::vector<std::shared_ptr<const render::Sprite>> frames;
    for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
        auto frame = assets.sprite(archive, 0, f);
        if (!frame) {
            return Unexpected<std::string>{frame.error()};
        }
        frames.push_back(std::move(*frame));
    }
    auto out = make_turning_picture(frames, (*picture)->palette.value_or(formats::PalettePart{}));
    if (!out) {
        return Unexpected<std::string>{archive + ": " + out.error()};
    }
    OPENMOO2_LOG_TRACE("ui", "turning picture {}: {} frames of {}x{}", archive, (*out)->frames.size(),
                       (*out)->frames.front().size.w, (*out)->frames.front().size.h);
    return out;
}

}  // namespace openmoo2::ui
