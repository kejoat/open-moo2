// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/star_map.hpp"

#include <algorithm>
#include <format>
#include <limits>

#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::ui {
namespace {

// The star pictures of the galaxy map: six sizes for each class, then the frames of the black hole by step.
constexpr std::string_view kArchive = "BUFFER0.LBX";
constexpr std::size_t kFirstStar = 148, kSizesInArchive = 6, kBlackHole = 184, kBlackHoleSteps = 4;
constexpr std::size_t kFirstSize = 1;  // the largest picture that is used
constexpr std::string_view kSkyArchive = "STARBG.LBX";
constexpr std::size_t kSkyLayers = 3;
constexpr std::int32_t kEdge = 12;        // room for the pictures at the border
constexpr std::int32_t kClickReach = 14;  // pixels round a star
constexpr TextLook kNameLook{.font = 2, .shade = {8, 8, 9}, .outline = 4};

}  // namespace

Expected<StarMapArt, std::string> load_star_map_art(Assets& assets) {
    StarMapArt art;
    auto colours = galaxy_map_palette(assets);
    if (!colours) {
        return Unexpected<std::string>{colours.error()};
    }
    art.colours = *colours;
    for (std::size_t c = 0; c < StarMapArt::kClasses; ++c) {
        for (std::size_t s = 0; s < StarMapArt::kSizes; ++s) {
            const bool hole = c + 1 == StarMapArt::kClasses;
            const std::size_t entry =
                hole ? kBlackHole + std::min(kFirstSize + s, kBlackHoleSteps - 1)
                     : kFirstStar + kSizesInArchive * c + std::min(kFirstSize + s, kSizesInArchive - 1);
            auto sprite = assets.sprite(kArchive, entry);
            if (!sprite) {
                return Unexpected<std::string>{std::format("star map: {}", sprite.error())};
            }
            art.stars[c][s] = to_pixels(**sprite);
        }
    }
    for (std::size_t k = 0; k < kSkyLayers; ++k) {
        auto layer = assets.sprite(kSkyArchive, k);
        if (!layer) {
            return Unexpected<std::string>{std::format("star map: {}", layer.error())};
        }
        art.sky.push_back(to_pixels(**layer));
    }
    return art;
}

render::Point star_map_at(const editor::GalaxyFacts& galaxy, render::Rect area, int star) noexcept {
    if (star < 0 || static_cast<std::size_t>(star) >= galaxy.stars.size()) {
        return {area.x + area.w / 2, area.y + area.h / 2};
    }
    const std::int64_t w = std::max(galaxy.width, 1), h = std::max(galaxy.height, 1);
    const std::int64_t room_w = std::max(area.w - 2 * kEdge, 1), room_h = std::max(area.h - 2 * kEdge, 1);
    // One scale for both directions: the smaller one.
    const bool by_width = room_w * h <= room_h * w;
    const std::int64_t shown_w = by_width ? room_w : room_h * w / h, shown_h = by_width ? room_w * h / w : room_h;
    const editor::StarFact& s = galaxy.stars[static_cast<std::size_t>(star)];
    return {area.x + static_cast<std::int32_t>((area.w - shown_w) / 2 + s.x * shown_w / w),
            area.y + static_cast<std::int32_t>((area.h - shown_h) / 2 + s.y * shown_h / h)};
}

std::optional<int> star_map_under(const editor::GalaxyFacts& galaxy, render::Rect area, render::Point at) noexcept {
    std::optional<int> best;
    std::int32_t least = kClickReach * kClickReach + 1;
    if (!area.contains(at)) {
        return best;
    }
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        const render::Point p = star_map_at(galaxy, area, s);
        const std::int32_t far = (p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y);
        if (far < least) {
            least = far;
            best = s;
        }
    }
    return best;
}

void draw_star_sky(NativePainter& painter, const StarMapArt& art, render::Rect area) {
    painter.surface().pixels().fill_rect(area, painter.colour({0, 0, 0}));
    const render::ClipRect inside{area.x, area.y, area.x + area.w - 1, area.y + area.h - 1};
    for (const PixelImage& layer : art.sky) {
        for (std::int32_t y = area.y; layer.size.h > 0 && y < area.y + area.h; y += layer.size.h) {
            for (std::int32_t x = area.x; layer.size.w > 0 && x < area.x + area.w; x += layer.size.w) {
                painter.image(layer, {x, y}, &inside);
            }
        }
    }
}

void draw_star_map(NativePainter& painter, const StarMapArt& art, const editor::GalaxyFacts& galaxy, render::Rect area,
                   const std::vector<StarMapName>& names, StarMapLook look) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    if (!look.sky) {
        pixels.fill_rect(area, painter.colour({0, 0, 0}));
    }
    constexpr std::size_t kMostLarger = 2;
    const std::size_t largest = kMostLarger - std::min(look.larger, kMostLarger);
    for (int i = 0; i < static_cast<int>(galaxy.stars.size()); ++i) {
        const editor::StarFact& s = galaxy.stars[static_cast<std::size_t>(i)];
        const auto c = std::min(static_cast<std::size_t>(s.spectral), StarMapArt::kClasses - 1);
        const PixelImage& picture = art.stars[c][std::min(largest + s.size, StarMapArt::kSizes - 1)];
        const render::Point p = star_map_at(galaxy, area, i);
        painter.image(picture, {p.x - picture.size.w / 2, p.y - picture.size.h / 2});
    }
    std::vector<render::Rect> written;
    for (const StarMapName& name : names) {
        const render::Point p = star_map_at(galaxy, area, name.star);
        if (name.ring) {
            // Eight short strokes, so the star itself stays free.
            constexpr std::int32_t kFar = 8;
            const std::uint8_t colour = painter.colour(name.colour);
            for (std::int32_t k = -2; k <= 2; ++k) {
                for (const render::Point q : {render::Point{p.x + k, p.y - kFar}, render::Point{p.x + k, p.y + kFar},
                                              render::Point{p.x - kFar, p.y + k}, render::Point{p.x + kFar, p.y + k}}) {
                    if (area.contains(q)) {
                        pixels.put(q, colour);
                    }
                }
            }
        }
        // The name under the star, above it at the lower edge, and never over a border.
        TextLook letters = kNameLook;
        letters.body = name.colour;
        letters.font = largest == 0 ? 3 : letters.font;
        const std::int32_t rows = largest == 0 ? 15 : 12;
        const std::int32_t width = painter.width(letters, name.text);
        const std::int32_t x =
            std::clamp(p.x - width / 2, area.x + 2, std::max(area.x + 2, area.x + area.w - width - 2));
        // Above it when there is no room below, or another name.
        const auto free = [&](std::int32_t top) {
            return std::ranges::none_of(written, [&](const render::Rect& r) {
                return x < r.x + r.w && r.x < x + width && top < r.y + r.h && r.y < top + rows;
            });
        };
        const std::int32_t below = p.y + 11, above = p.y - 8 - rows;
        const bool room = below + rows + 1 <= area.y + area.h;
        const std::int32_t y = room && (free(below) || !free(above) || above < area.y) ? below : above;
        written.push_back({x, y, width, rows});
        painter.text(letters, {x, y}, name.text);
    }
}

}  // namespace openmoo2::ui
