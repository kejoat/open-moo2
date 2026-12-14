#include "openmoo2/ui/galaxy_map.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kBuffer0 = "BUFFER0.LBX";
constexpr std::string_view kStarBg = "STARBG.LBX";
constexpr std::size_t kFrameEntry = 0;
constexpr std::size_t kFirstStarEntry = 148;  // 6 sprites (sizes) per spectral class, classes 0..5
constexpr std::size_t kFirstBlackHoleEntry = 184;
constexpr std::size_t kFirstNebulaEntry = 6;  // 4 pictures (sizes) per kind
constexpr std::size_t kStarSpriteSizes = 6;
constexpr std::int32_t kStarPickRadius = 8;
constexpr std::size_t kGalaxyPalette = 0;  // FONTS.LBX palette of the galaxy map

// The original computes in 16-bit words: wrap like it does.
constexpr std::int32_t wrap16(std::int32_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint32_t>(v) & 0xFFFFU));
}

// Top-left corner of a sprite centred on `centre`: the original subtracts half of a per-size width that equals
// (sprite width - 1) for every star and black-hole sprite.
render::Point centred(const render::Sprite& s, render::Point centre) noexcept {
    const std::int32_t half = (s.size.w - 1) / 2;
    return {centre.x - half, centre.y - half};
}

// The four tiles of a 640x480 starfield layer shifted by its parallax offset.
void draw_starfield(Surface& surface, const render::Sprite& layer, render::Point offset) {
    const render::Point tiles[] = {{offset.x, offset.y},
                                   {offset.x - kScreenSize.w, offset.y},
                                   {offset.x - kScreenSize.w, offset.y - kScreenSize.h},
                                   {offset.x, offset.y - kScreenSize.h}};
    for (const render::Point& p : tiles) {
        surface.draw(layer, p);
    }
}

}  // namespace

MapViewport MapViewport::whole_galaxy(std::uint16_t max_scale, std::int16_t zoom_cap) noexcept {
    return {.scale = max_scale, .x = 0, .y = 0, .zoom_cap = zoom_cap};
}

std::size_t MapViewport::sprite_step() const noexcept {
    std::int32_t step = 3;
    if (scale == 10) {
        step = 0;
    } else if (scale == 15) {
        step = 1;
    } else if (scale == 20) {
        step = 2;
    }
    step = std::min<std::int32_t>(step, zoom_cap);
    return static_cast<std::size_t>(std::clamp<std::int32_t>(step, 0, kSpriteSteps - 1));
}

render::Point MapViewport::to_screen(std::int32_t gx, std::int32_t gy) const noexcept {
    const std::int32_t s = scale == 0 ? 1 : scale;  // a zero scale never comes from a valid save; avoid dividing by it
    const std::int32_t sx = wrap16(wrap16(gx - x) * 10 / s + kMapOrigin);
    const std::int32_t sy = wrap16(wrap16(gy - y) * 10 / s + kMapOrigin);
    return {sx, sy};
}

Expected<std::shared_ptr<const GalaxyMapArt>, std::string> load_galaxy_map_art(Assets& assets,
                                                                               const sim::GalaxyView& view) {
    auto art = std::make_shared<GalaxyMapArt>();
    std::string error;
    const auto load = [&](std::string_view archive, std::size_t entry) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry);
        if (!s) {
            if (error.empty()) {
                error = std::format("galaxy map: {}", s.error());
            }
            return nullptr;
        }
        return *s;
    };
    auto palette = assets.font_palette(kGalaxyPalette);
    if (!palette) {
        return Unexpected<std::string>{std::format("galaxy map: {}", palette.error())};
    }
    art->base_palette = (*palette)->colours;
    auto frame_pic = assets.picture(kBuffer0, kFrameEntry);
    if (!frame_pic) {
        return Unexpected<std::string>{std::format("galaxy map: {}", frame_pic.error())};
    }
    art->frame_palette = (*frame_pic)->palette;
    art->frame = load(kBuffer0, kFrameEntry);
    for (std::size_t k = 0; k < kStarfieldLayers; ++k) {
        art->starfield[k] = load(kStarBg, k);
    }
    for (const sim::Nebula& n : view.nebulae) {
        for (std::size_t step = 0; step < kSpriteSteps && n.kind < sim::kNebulaKinds; ++step) {
            if (!art->nebulae[n.kind][step]) {
                art->nebulae[n.kind][step] = load(kStarBg, kFirstNebulaEntry + kSpriteSteps * n.kind + step);
            }
        }
    }
    for (std::size_t c = 0; c < art->stars.size(); ++c) {
        for (std::size_t i = 0; i < kStarSpriteSizes; ++i) {
            art->stars[c][i] = load(kBuffer0, kFirstStarEntry + kStarSpriteSizes * c + i);
        }
    }
    for (std::size_t step = 0; step < kSpriteSteps; ++step) {
        art->black_holes[step] = load(kBuffer0, kFirstBlackHoleEntry + step);
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const GalaxyMapArt>{std::move(art)};
}

void draw_galaxy_map(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view,
                     const MapViewport& viewport, const Parallax& parallax) {
    // An opaque screen: start from black (index 0), whatever the previous screen left.
    surface.clear_clip();
    surface.fill(0);
    surface.set_palette(art.base_palette);
    // Starfield (three layers, each tiled to follow its parallax offset), clipped to the map window.
    surface.set_clip(kMapArea);
    for (std::size_t k = 0; k < kStarfieldLayers; ++k) {
        if (art.starfield[k]) {
            draw_starfield(surface, *art.starfield[k], parallax[k]);
        }
    }
    // The frame with the panels; its palette part sets the screen colours 0..191.
    surface.set_clip(kWholeScreen);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.frame) {
        surface.draw(*art.frame, {0, 0});
    }
    // Nebulae: top-left corner at their galaxy coordinates.
    const std::size_t step = viewport.sprite_step();
    surface.set_clip(kMapArea);
    for (const sim::Nebula& n : view.nebulae) {
        if (n.kind < sim::kNebulaKinds && art.nebulae[n.kind][step]) {
            surface.draw(*art.nebulae[n.kind][step], viewport.to_screen(n.x, n.y));
        }
    }
    // Black holes before the stars, centred on their position, frame 0 (the animation is not reproduced yet).
    for (const sim::StarSight& s : view.stars) {
        if (s.spectral == sim::StarClass::black_hole && art.black_holes[step]) {
            const render::Sprite& sprite = *art.black_holes[step];
            surface.draw(sprite, centred(sprite, viewport.to_screen(s.x, s.y)));
        }
    }
    // Stars whose centre lies strictly inside the map window border (21 < x < 527, 21 < y < 421), sprite by class
    // and size + step, frame 0.
    for (const sim::StarSight& s : view.stars) {
        const auto cls = static_cast<std::size_t>(s.spectral);
        const std::size_t size_step = static_cast<std::size_t>(s.size) + step;
        if (s.spectral == sim::StarClass::black_hole || cls >= art.stars.size() || size_step >= kStarSpriteSizes ||
            !art.stars[cls][size_step]) {
            continue;
        }
        const render::Point c = viewport.to_screen(s.x, s.y);
        if (c.x <= kMapArea.x1 - 1 || c.x >= kMapArea.x2 || c.y <= kMapArea.y1 - 1 || c.y >= kMapArea.y2) {
            continue;
        }
        const render::Sprite& sprite = *art.stars[cls][size_step];
        surface.draw(sprite, centred(sprite, c));
    }
    surface.clear_clip();
}

GalaxyMapScreen::GalaxyMapScreen(sim::GalaxyView view, MapViewport viewport, std::shared_ptr<const GalaxyMapArt> art)
    : view_(std::move(view)), viewport_(viewport), art_(std::move(art)) {}

Transition GalaxyMapScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const render::Point p = event.pos;
        if (p.x >= kMapArea.x1 && p.x <= kMapArea.x2 && p.y >= kMapArea.y1 && p.y <= kMapArea.y2) {
            // Inverse of to_screen (rounded down): a debugging aid, not the original's star picking.
            const std::int32_t gx = viewport_.x + (p.x - kMapOrigin) * viewport_.scale / 10;
            const std::int32_t gy = viewport_.y + (p.y - kMapOrigin) * viewport_.scale / 10;
            OPENMOO2_LOG_INFO("ui", "galaxy map: click at screen {},{} = galaxy {},{}", p.x, p.y, gx, gy);
            // The star under the pointer: the nearest one within kStarPickRadius screen pixels (our own rule; the
            // original's picking box was not examined).
            std::int32_t best = kStarPickRadius * kStarPickRadius + 1;
            std::size_t pick = view_.stars.size();
            for (std::size_t i = 0; i < view_.stars.size(); ++i) {
                const render::Point c = viewport_.to_screen(view_.stars[i].x, view_.stars[i].y);
                const std::int32_t d = (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y);
                if (d < best) {
                    best = d;
                    pick = i;
                }
            }
            if (pick < view_.stars.size() && star_handler_) {
                return star_handler_(pick);
            }
        }
    }
    return Transition::stay();
}

void GalaxyMapScreen::draw(Surface& surface) {
    if (art_) {
        draw_galaxy_map(surface, *art_, view_, viewport_, parallax_);
    }
}

}  // namespace openmoo2::ui
