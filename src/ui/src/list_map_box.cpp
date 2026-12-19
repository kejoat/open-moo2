// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/list_map_box.hpp"

#include <algorithm>
#include <cstdlib>

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "GSTAR.LBX";
constexpr std::size_t kFirstPicture = 23;  // by owner colour 0..7, 31 without an owner, 32 a black hole
constexpr std::size_t kPictureEntries = 10;

constexpr std::int32_t kFullWidth = 506000, kFullHeight = 400000;  // the map at scale 10, in thousandths
constexpr std::int32_t kStepX = kFullWidth / kListMapBox.w;
constexpr std::int32_t kStepY = kFullHeight / kListMapBox.h;

render::Point scaled(const sim::ColoniesListView& view, std::size_t star, std::int32_t extra) {
    const sim::ListMapStar& s = view.stars[star];
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    return {kListMapBox.x + s.x * 1000 / scale * 10 / (kStepX + extra),
            kListMapBox.y + s.y * 1000 / scale * 10 / (kStepY + extra)};
}

}  // namespace

Expected<ListMapArt, std::string> load_list_map_art(Assets& assets) {
    ListMapArt art;
    for (std::size_t i = 0; i < kListMapPictures; ++i) {
        // Number 9 is never drawn here; a black hole (10) takes the last picture.
        const std::size_t entry = kFirstPicture + std::min(i, kPictureEntries - 1);
        for (std::size_t f = 0; f < kListMapFrames; ++f) {
            auto s = assets.sprite(kArchive, entry, f);
            if (!s) {
                return Unexpected<std::string>{s.error()};
            }
            art.stars[i][f] = *s;
        }
    }
    return art;
}

render::Point list_map_star_at(const sim::ColoniesListView& view, std::size_t star) {
    return scaled(view, star, 0);
}

render::Rect list_map_star_field(const sim::ColoniesListView& view, std::size_t star) {
    const render::Point p = scaled(view, star, 1);
    return {p.x - 2, p.y - 2, 5, 5};
}

std::optional<std::size_t> list_map_star_under(const sim::ColoniesListView& view, render::Point at) {
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        if (list_map_star_field(view, i).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

void draw_list_map(Surface& surface, const ListMapArt& art, const sim::ColoniesListView& view, std::int32_t scanned,
                   std::uint32_t pass, std::int32_t right) {
    surface.set_clip(
        {kListMapBox.x + right, kListMapBox.y, kListMapBox.x + right + kListMapBox.w, kListMapBox.y + kListMapBox.h});
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const std::size_t picture = std::min<std::size_t>(view.stars[i].picture, kListMapPictures - 1);
        std::size_t frame = 0;
        if (static_cast<std::int32_t>(i) == scanned) {
            // The frame counter belongs to the picture, and every other star drawn with the same picture sets it back:
            // the scanned star then stays in frame 1.
            const auto shared = std::ranges::count(view.stars, view.stars[i].picture, &sim::ListMapStar::picture);
            frame = shared > 1 ? 1 : pass % kListMapFrames;
        }
        if (const auto& sprite = art.stars[picture][frame]) {
            const render::Point p = list_map_star_at(view, i);
            surface.draw(*sprite, {p.x + right - 1, p.y - 1});
        }
    }
    surface.clear_clip();
}

void draw_list_map_line(Surface& surface, const sim::ColoniesListView& view, std::size_t from, std::size_t to,
                        std::uint32_t pass, std::int32_t right) {
    // The last two values are whatever the original has on its stack there; it walks six colours.
    constexpr std::array<std::uint8_t, 8> kColours{0xE8, 0xE9, 0xEA, 0xEB, 0xEA, 0xE9, 0xE8, 0xE9};
    if (from >= view.stars.size() || to >= view.stars.size()) {
        return;
    }
    const render::Rect fa = list_map_star_field(view, from);
    const render::Rect fb = list_map_star_field(view, to);
    const render::Point a{fa.x + right + 2, fa.y + 2};
    const render::Point b{fb.x + right + 2, fb.y + 2};
    const std::int32_t dx = std::abs(b.x - a.x);
    const std::int32_t dy = -std::abs(b.y - a.y);
    const std::int32_t sx = a.x < b.x ? 1 : -1;
    const std::int32_t sy = a.y < b.y ? 1 : -1;
    std::int32_t err = dx + dy;
    render::Point p = a;
    // The colours move from the first star to the second one.
    std::uint32_t at = 7 - pass % 6;
    for (;;) {
        surface.pixels().put(p, kColours[at++ % kColours.size()]);
        if (p.x == b.x && p.y == b.y) {
            break;
        }
        const std::int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            p.x += sx;
        }
        if (e2 <= dx) {
            err += dx;
            p.y += sy;
        }
    }
}

}  // namespace openmoo2::ui
