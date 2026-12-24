// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The star field shown around a screen that is smaller than the stage, and the frame of a painted scene.
#include "openmoo2/ui/backdrop.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kStarArchive = "STARBG.LBX";    // entries 0..2: the layers of the galaxy map's star field
constexpr std::string_view kFrameArchive = "BUFFER0.LBX";  // entry 0: the map's frame, its palette part colours them
constexpr std::int32_t kFullDistance = 24;                 // the shadow of the screen ends here
constexpr std::int32_t kNearPercent = 15;
constexpr std::int32_t kFarPercent = 60;
// The left rail of the map's frame: from the first to the last of these rows without its corners.
constexpr std::int32_t kRailTop = 66, kRailBottom = 405, kRailMiddle = 210;  // the ornament's middle
constexpr std::int32_t kPlainRows = 48;                                      // plain ones at both ends

}  // namespace

// Brightness in percent at a distance from the screen.
std::int32_t backdrop_brightness(std::int32_t distance) noexcept {
    const std::int32_t d = std::clamp(distance, 0, kFullDistance);
    return kNearPercent + (kFarPercent - kNearPercent) * d / kFullDistance;
}

// Which row of the map's frame a row of the rail shows.
std::int32_t rail_row(std::int32_t y, std::int32_t rows) noexcept {
    const std::int32_t row = y - (rows / 2) + kRailMiddle;
    const auto to_and_fro = [](std::int32_t beyond) {
        const std::int32_t n = beyond % (2 * kPlainRows);
        return n <= kPlainRows ? n : (2 * kPlainRows) - n;
    };
    if (row < kRailTop) {
        return kRailTop + to_and_fro(kRailTop - row);
    }
    return row > kRailBottom ? kRailBottom - to_and_fro(row - kRailBottom) : row;
}

// The rail left of the scene, and its mirror image at the right.
void Backdrop::draw_rails(render::Framebuffer8& field, render::Rect hole) const {
    if (frame_ == nullptr) {
        return;
    }
    render::Framebuffer8 map(kScreenSize, 0);
    render::draw_sprite(map, *frame_, {0, 0}, nullptr);
    for (std::int32_t y = std::max(hole.y, 0); y < std::min(hole.y + hole.h, field.height()); ++y) {
        const std::int32_t row = rail_row(y - hole.y, hole.h);
        for (std::int32_t k = 0; k < kRailWidth; ++k) {  // from the scene outwards
            const std::uint8_t colour = map.at({kRailWidth - 1 - k, row});
            for (const std::int32_t x : {hole.x - 1 - k, hole.x + hole.w + k}) {
                if (x >= 0 && x < field.width()) {
                    field.put({x, y}, colour);  // black where the frame is open: no star beside the scene
                }
            }
        }
    }
}

// Loads the palette and the star layers.
void Backdrop::load(Assets& assets) {
    loaded_ = true;
    picture_ = {};
    auto colours = assets.font_palette(0);
    auto frame = assets.picture(kFrameArchive, 0);
    if (!colours || !frame) {
        OPENMOO2_LOG_WARN("ui", "no star field around the screen: {}", !colours ? colours.error() : frame.error());
        return;
    }
    Surface colour_source;
    colour_source.set_palette((*colours)->colours);
    if ((*frame)->palette) {
        colour_source.apply(*(*frame)->palette);
    }
    palette_ = colour_source.rgb_palette();
    if (auto rails = assets.sprite(kFrameArchive, 0); rails) {
        frame_ = *rails;
    } else {
        OPENMOO2_LOG_WARN("ui", "no frame around the painted scenes: {}", rails.error());
    }
    for (std::size_t k = 0; k < layers_.size(); ++k) {
        auto layer = assets.sprite(kStarArchive, k);
        if (!layer) {
            OPENMOO2_LOG_WARN("ui", "star field around the screen incomplete: {}", layer.error());
            continue;
        }
        layers_.at(k) = *layer;
    }
}

// The star field around the screen, darkened near it, with the rails of a painted scene; kept until something changes.
const render::Rgba32Image& Backdrop::picture(render::Size stage, render::Rect hole, bool framed) {
    if (picture_.size == stage && hole_ == hole && framed_ == framed && !picture_.bytes.empty()) {
        return picture_;
    }
    hole_ = hole;
    framed_ = framed;
    render::Framebuffer8 field(stage, 0);
    for (const auto& layer : layers_) {
        for (std::int32_t y = 0; layer && y < stage.h; y += kScreenSize.h) {
            for (std::int32_t x = 0; x < stage.w; x += kScreenSize.w) {
                render::draw_sprite(field, *layer, {x, y}, nullptr);
            }
        }
    }
    if (framed) {
        draw_rails(field, hole);
        // The rails keep their light; the shadow falls beside them.
        hole = {hole.x - kRailWidth, hole.y, hole.w + (2 * kRailWidth), hole.h};
    }
    render::to_rgba32(field, palette_, picture_);
    std::size_t at = 0;
    for (std::int32_t y = 0; y < stage.h; ++y) {
        const std::int32_t dy = std::max({hole.y - y, y - (hole.y + hole.h - 1), 0});
        for (std::int32_t x = 0; x < stage.w; ++x, at += 4) {
            const std::int32_t dx = std::max({hole.x - x, x - (hole.x + hole.w - 1), 0});
            if (std::max(dx, dy) == 0) {
                continue;
            }
            const std::int32_t percent = backdrop_brightness(std::max(dx, dy));
            for (std::size_t c = 0; c < 3; ++c) {
                picture_.bytes[at + c] = static_cast<std::uint8_t>(picture_.bytes[at + c] * percent / 100);
            }
        }
    }
    return picture_;
}

}  // namespace openmoo2::ui
