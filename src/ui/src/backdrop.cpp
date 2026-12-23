// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The star field shown around a screen that is smaller than the stage.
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

}  // namespace

// Brightness in percent at a distance from the screen.
std::int32_t backdrop_brightness(std::int32_t distance) noexcept {
    const std::int32_t d = std::clamp(distance, 0, kFullDistance);
    return kNearPercent + (kFarPercent - kNearPercent) * d / kFullDistance;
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
    for (std::size_t k = 0; k < layers_.size(); ++k) {
        auto layer = assets.sprite(kStarArchive, k);
        if (!layer) {
            OPENMOO2_LOG_WARN("ui", "star field around the screen incomplete: {}", layer.error());
            continue;
        }
        layers_.at(k) = *layer;
    }
}

// The star field around the screen, darkened near it; kept until the size changes.
const render::Rgba32Image& Backdrop::picture(render::Size stage, render::Rect hole) {
    if (picture_.size == stage && hole_ == hole && !picture_.bytes.empty()) {
        return picture_;
    }
    hole_ = hole;
    render::Framebuffer8 field(stage, 0);
    for (const auto& layer : layers_) {
        for (std::int32_t y = 0; layer && y < stage.h; y += kScreenSize.h) {
            for (std::int32_t x = 0; x < stage.w; x += kScreenSize.w) {
                render::draw_sprite(field, *layer, {x, y}, nullptr);
            }
        }
    }
    render::to_rgba32(field, palette_, picture_);
    std::size_t at = 0;
    for (std::int32_t y = 0; y < stage.h; ++y) {
        const std::int32_t dy = std::max({hole.y - y, y - (hole.y + hole.h - 1), 0});
        for (std::int32_t x = 0; x < stage.w; ++x, at += 4) {
            const std::int32_t dx = std::max({hole.x - x, x - (hole.x + hole.w - 1), 0});
            const std::int32_t percent = backdrop_brightness(std::max(dx, dy));
            for (std::size_t c = 0; c < 3; ++c) {
                picture_.bytes[at + c] = static_cast<std::uint8_t>(picture_.bytes[at + c] * percent / 100);
            }
        }
    }
    return picture_;
}

}  // namespace openmoo2::ui
