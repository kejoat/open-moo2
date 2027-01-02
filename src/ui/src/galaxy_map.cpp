// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy map (the main screen): loading its art, drawing the map with its lines, fleets and overlays, and what
// its clicks and keys do.
#include "openmoo2/ui/galaxy_map.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <tuple>

#include "map_figures.hpp"
#include "map_star_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/button_words.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/map_areas.hpp"
#include "openmoo2/ui/map_distance_screen.hpp"
#include "openmoo2/ui/map_growth.hpp"
#include "openmoo2/ui/map_lines.hpp"
#include "openmoo2/ui/map_zoom_screen.hpp"
#include "openmoo2/ui/more_overlays.hpp"

namespace openmoo2::ui {
namespace {

// Archives, entry numbers and places of the map's pictures, and the H strings it shows.
constexpr std::string_view kBuffer0 = "BUFFER0.LBX";
constexpr std::string_view kStarBg = "STARBG.LBX";
constexpr std::size_t kFrameEntry = 0;
constexpr std::size_t kTurnPictureEntry = 2;
constexpr render::Point kTurnPictureAt{544, 441};  // it differs from the frame in three pixels
constexpr std::size_t kFirstStarEntry = 148;       // 6 sprites (sizes) per spectral class, classes 0..5
constexpr std::size_t kFirstBlackHoleEntry = 184;
constexpr std::size_t kFirstNebulaEntry = 6;  // 4 pictures (sizes) per kind
constexpr std::size_t kStarSpriteSizes = 6;
constexpr std::size_t kFirstFleetAnchorEntry = 205;
constexpr std::size_t kGateMarkEntries[2] = {21, 33};  // the second and the first kind of gate, each with a small one
constexpr std::size_t kFluxText = 224;                 // H string shown during a hyperspace flux
constexpr std::size_t kEtaText = 307;                  // H string with the "eta" text of a fleet in transit
constexpr std::size_t kGalaxyPalette = 0;              // FONTS.LBX palette of the galaxy map
constexpr std::int32_t kFadeTicks = 6;  // pictures of another size fade in during a tenth of a second (#600)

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

// A square picture around an exact place.
render::ExactRect square_at(FinePoint middle, double side) noexcept {
    return {middle.x - side / 2.0, middle.y - side / 2.0, side, side};
}

// The tiles of a 640x480 starfield layer shifted by its parallax offset: four, more on a larger canvas.
void draw_starfield(Surface& surface, const render::Sprite& layer, render::Point offset) {
    for (std::int32_t x = offset.x - kScreenSize.w; x < surface.width(); x += kScreenSize.w) {
        for (std::int32_t y = offset.y - kScreenSize.h; y < surface.height(); y += kScreenSize.h) {
            surface.draw(layer, {x, y});
        }
    }
}

// The far stars with the seamless zoom (#905): the layer spreads a little from the middle of the map when it comes
// closer, the nearest one most. The dots stay single pixels. `offset` has parts of a pixel, so that they do not all
// move in the same moment, and a dot goes to the nearest pixel: next to the whole galaxy that is its place there.
void draw_far_stars(Surface& surface, const std::vector<render::SmoothPainter::Dot>& dots, FinePoint offset,
                    double spread, double wide, const render::ClipRect& area) {
    const double mid_x = (area.x1 + area.x2) / 2.0;
    const double mid_y = (area.y1 + area.y2) / 2.0;
    const double across = kScreenSize.w * spread;
    const double down = kScreenSize.h * spread;
    render::Framebuffer8& out = surface.pixels();
    // The first place at or after the window's edge (a dot is at most a few tiles away), then one per tile.
    const auto first_from = [](double at, double edge, double tile) {
        while (at < edge) {
            at += tile;
        }
        while (at - tile >= edge) {
            at -= tile;
        }
        return at;
    };
    for (const render::SmoothPainter::Dot& dot : dots) {
        constexpr double kNearest = 0.5;
        const double x = first_from(mid_x + (dot.x + offset.x - mid_x) * spread + kNearest, area.x1, across);
        const double y = first_from(mid_y + (dot.y + offset.y - mid_y) * spread + kNearest, area.y1, down);
        // Which dots are wide is fixed: closer they only become more, one by one.
        constexpr std::int32_t kKinds = 97;
        const bool is_wide = (dot.x * 31 + dot.y * 57) % kKinds < static_cast<std::int32_t>(wide * kKinds);
        for (double v = y; v < area.y2 + 1; v += down) {
            for (double u = x; u < area.x2 + 1; u += across) {
                const render::Point at{static_cast<std::int32_t>(u), static_cast<std::int32_t>(v)};
                out.put(at, dot.colour);
                if (is_wide) {
                    out.fill_rect({at.x, at.y, 2, 2}, dot.colour);
                }
            }
        }
    }
}

// The depth of the map (#1005), in the closest view; on the way there it grows with everything else.
struct DepthLook {
    std::array<double, kStarfieldLayers> spread{};  // how much wider each layer of far stars is
    std::array<double, kStarfieldLayers> follow{};  // how far it moves per pixel of the map, from the deepest one on
    double wide = 0.0;                              // the part of the nearest layer's dots that are two pixels wide
    double veil = 0.0;                              // how strong the veils before and behind a nebula are
    double veil_size = 1.0;                         // their size against the cloud; they fade out before their edge
    double veil_ahead =
        0.0;  // how far the front one moves ahead and the other one stays behind, per pixel from the middle
};
DepthLook depth_look(bool deep) noexcept {
    return deep ? DepthLook{{1.05, 1.25, 1.7}, {0.06, 0.18, 0.4}, 0.2, 0.3, 1.3, 0.1}
                : DepthLook{{1.1, 1.2, 1.35}, {0.1, 0.2, 0.3}};
}

// How far the three starfield layers move per 100 map pixels the view moves: the deeper, the slower (our choice).
constexpr std::array<std::int32_t, kStarfieldLayers> kParallaxPercent = {10, 20, 30};

// The offsets of the starfield layers for the view's corner.
Parallax parallax_at(const MapViewport& view) noexcept {
    const auto offset = [&](std::int32_t corner, std::int32_t percent, std::int32_t size) {
        const std::int32_t pixels = std::max(corner, 0) * 10 / std::max<std::int32_t>(view.scale, 1);
        const std::int32_t moved = pixels * percent / 100 % size;
        return moved == 0 ? 0 : size - moved;
    };
    Parallax out{};
    for (std::size_t k = 0; k < kStarfieldLayers; ++k) {
        out[k] = {offset(view.x, kParallaxPercent[k], kScreenSize.w),
                  offset(view.y, kParallaxPercent[k], kScreenSize.h)};
    }
    return out;
}

// The same for the seamless zoom (#600): they follow the middle of the view, not its corner, so that a zoom hardly
// moves the far stars and an axis has no edge where they stop. `growth`: MapViewport's, 0 for the whole galaxy.
std::array<FinePoint, kStarfieldLayers> far_offsets(const FineView& view, const FineView& whole, double growth,
                                                    bool deep) noexcept {
    const DepthLook look = depth_look(deep);
    std::array<FinePoint, kStarfieldLayers> out{};
    for (std::size_t k = 0; k < kStarfieldLayers; ++k) {
        const double part = grown(kParallaxPercent[k] / 100.0, look.follow[k], growth);
        const auto offset = [&](double way, double size) { return -std::fmod(way * 10.0 / whole.scale * part, size); };
        out[k] = {offset(view.x - whole.x, kScreenSize.w), offset(view.y - whole.y, kScreenSize.h)};
    }
    return out;
}

constexpr double kHalf = 0.5;  // the original places a picture from the left edge of its middle pixel
constexpr std::array<std::uint16_t, kSpriteSteps> kNebulaScales{10, 15, 20, 30};
using NebulaPictures = std::array<std::shared_ptr<const render::Sprite>, kSpriteSteps>;

// The nebula picture for a scale: the original's own one, between them the next larger one, made smaller.
std::size_t nebula_picture(std::uint16_t scale) noexcept {
    std::size_t best = kSpriteSteps - 1;
    while (best > 0 && kNebulaScales[best] > scale) {
        --best;
    }
    return best;
}

// A nebula's picture. There is one for each of the original's four scales; at a scale between them (a larger or a wide
// Remake galaxy) the next larger picture is made smaller, so that the cloud covers the stars it slows down.
void draw_nebula(Surface& surface, const NebulaPictures& pictures, std::size_t step, const MapViewport& viewport,
                 render::Point at) {
    const std::uint16_t scale = std::max<std::uint16_t>(viewport.scale, 1);
    if (std::ranges::find(kNebulaScales, scale) != kNebulaScales.end()) {
        if (pictures[step]) {
            surface.draw(*pictures[step], at);
        }
        return;
    }
    const std::size_t best = nebula_picture(scale);
    if (pictures[best]) {
        surface.draw(render::make_resized_sprite(*pictures[best], kNebulaScales[best], scale), at);
    }
}

// A nebula while the seamless zoom looks: it grows with the distances between its stars. The original's four pictures
// are not made in the ratio of their scales, up to an eighth apart; from the size the whole galaxy shows, the cloud
// goes evenly to that of the largest picture (#905).
void draw_growing_nebula(Surface& surface, render::SmoothPainter& painter, const NebulaPictures& pictures,
                         const sim::Nebula& nebula, const MapViewport& viewport) {
    const std::uint16_t whole = std::max<std::uint16_t>(viewport.whole_scale, 1);
    const bool original = std::ranges::find(kNebulaScales, whole) != kNebulaScales.end();
    const std::size_t shown = original ? whole_step(viewport) : nebula_picture(whole);
    if (!pictures[shown] || !pictures[0]) {
        return;
    }
    const render::Sprite& small = *pictures[shown];
    const render::Sprite& large = *pictures[0];
    const double growth = map_growth(viewport);
    const auto side = [&](std::int32_t small_side, std::int32_t large_side) {
        const double at_closest = large_side * kNebulaScales[0];  // times the pixels per galaxy unit
        const double at_whole = small_side * (original ? whole : kNebulaScales[shown]);
        return grown(at_whole, at_closest, growth) / viewport.fine->scale;
    };
    const FinePoint at = growing_place(viewport, nebula.x, nebula.y);
    const render::ExactRect cloud{at.x - kHalf, at.y - kHalf, side(small.size.w, large.size.w),
                                  side(small.size.h, large.size.h)};
    // The veils (#1005): the same cloud, larger and faint, one behind it that stays behind and one before it that runs
    // ahead when the map comes closer. The cloud itself stays where it slows the ships down.
    const DepthLook look = depth_look(viewport.fine->depth);
    const render::ClipRect& area = *surface.clip();
    const auto veil = [&](double ahead, double strength) {
        constexpr double kFarthest = 0.12;  // of the cloud's size: a veil never leaves its cloud
        const double larger = grown(1.0, look.veil_size, growth);
        const auto moved = [&](double place, std::int32_t from, std::int32_t to, double size) {
            const double most = kFarthest * size;
            return place + most * std::tanh((place - (from + to) / 2.0) * ahead * growth / most);
        };
        const FinePoint middle{moved(cloud.x + cloud.w / 2.0, area.x1, area.x2, cloud.w),
                               moved(cloud.y + cloud.h / 2.0, area.y1, area.y2, cloud.h)};
        painter.veil(
            surface.pixels(), area, large,
            {middle.x - cloud.w * larger / 2.0, middle.y - cloud.h * larger / 2.0, cloud.w * larger, cloud.h * larger},
            strength * std::min(growth * 3.0, 1.0));
    };
    const bool deep = look.veil > 0.0 && growth > 0.0;
    if (deep) {
        veil(-look.veil_ahead, look.veil);
    }
    painter.picture(surface.pixels(), area, small, &large, detail_share(growth), cloud);
    if (deep) {
        veil(look.veil_ahead, look.veil * 0.5);  // fainter: the cloud and its own edge have to be seen
    }
}

constexpr std::uint8_t kNoEmpireText[2] = {4, 11};  // the eta text of monsters and of owner 8
constexpr std::uint8_t kNameOutline = 2;
constexpr std::uint8_t kNameOutlineSlot0 = 1;  // outline of the text's colour-slot-0 pixels
constexpr unsigned kNameOutlineStyle = 4;
constexpr std::int32_t kNameSpacing = 1;
constexpr std::size_t kStardateFont = 2;
constexpr std::uint8_t kStardateColours[3] = {14, 23, 15};  // slot 0, slots 1 and 3..7, slot 2
constexpr render::Point kStardateCentre{580, 29};           // centre x and top y of the stardate text
constexpr std::int32_t kStarSpriteWidths[6] = {33, 29, 25, 23, 21, 17};

// The text format has one "%d" for the turns left.
std::string format_eta(const std::string& format, std::int32_t turns) {
    std::string out = format;
    const auto at = out.find("%d");
    if (at != std::string::npos) {
        out.replace(at, 2, std::to_string(turns));
    }
    return out;
}

// Where a fleet's icon stands beside its star, from the star's middle pixel to its top-left corner
// (docs/re/galaxy-map.md "Fleets"); `c` = 1 - step; the slots hang off the star sprite's box: primary top right,
// ordered top left, the others in a column below the ordered slot.
render::Point icon_offset(sim::FleetSpot spot, std::size_t step, std::int32_t width, std::int32_t icon_width,
                          bool monster, std::uint16_t scale) noexcept {
    const std::int32_t c = 1 - static_cast<std::int32_t>(step);
    const std::int32_t left = -(width / 2);
    const std::int32_t half_w = icon_width / 2;
    const std::int32_t slot_x = left - half_w - c + 2;  // left column
    const std::int32_t slot_y = left + c - 2;
    switch (spot) {
        case sim::FleetSpot::star_primary:
            return {c + left + width - half_w, left + c - 1};
        case sim::FleetSpot::star_ordered:
            // Monster icons of the larger scales sit two pixels further left (static reading).
            return {slot_x - (monster && (scale == 10 || scale == 15) ? 2 : 0), slot_y};
        default: {
            const std::int32_t k = spot == sim::FleetSpot::star_second ? 1 : 2;
            return {slot_x - 1, slot_y + (11 - static_cast<std::int32_t>(step)) * k};
        }
    }
}

// A fleet's icon on the canvas.
struct IconPlace {
    render::Rect box{};
    render::ExactRect exact{};  // the same with parts of pixels, for the seamless zoom
};

// Empty when the fleet has no icon (a star outside the table, a picture that is missing).
std::optional<IconPlace> fleet_icon_place(const GalaxyMapArt& art, const sim::GalaxyView& view,
                                          const MapViewport& viewport, const sim::FleetSight& f) {
    const bool in_transit = f.spot == sim::FleetSpot::in_transit;
    if (f.picture >= kFleetPictures || (!in_transit && f.star >= view.stars.size())) {
        return std::nullopt;
    }
    const std::int32_t x = in_transit ? f.x : view.stars[f.star].x;
    const std::int32_t y = in_transit ? f.y : view.stars[f.star].y;
    const std::uint8_t star_size = in_transit ? std::uint8_t{0} : view.stars[f.star].size;
    const bool monster = view.layout.from_monsters(f.owner);
    // The icon's size and its corner from the middle at one of the original's steps.
    const auto original = [&](std::size_t step, std::uint16_t scale) -> std::optional<render::Rect> {
        const auto& icon = art.fleet_icons[f.picture][step];
        if (!icon) {
            return std::nullopt;
        }
        render::Point corner{};
        if (in_transit) {
            const render::Sprite* anchor = art.fleet_anchors[step].get();
            corner = {anchor ? -(anchor->size.w / 2) : 0, anchor ? -(anchor->size.h / 2) : 0};
        } else {
            corner = icon_offset(f.spot, step, star_sprite_width(step, star_size), icon->size.w, monster, scale);
        }
        return render::Rect{corner.x, corner.y, icon->size.w, icon->size.h};
    };
    if (!viewport.fine) {
        const auto r = original(viewport.sprite_step(), viewport.scale);
        if (!r) {
            return std::nullopt;
        }
        const render::Point c = viewport.to_screen(x, y);
        return IconPlace{.box = {c.x + r->x, c.y + r->y, r->w, r->h}};
    }
    constexpr std::uint16_t kLargest = 10;
    const auto small = original(whole_step(viewport), viewport.whole_scale);
    const auto large = original(0, kLargest);
    if (!small || !large) {
        return std::nullopt;
    }
    const double growth = map_growth(viewport);
    const double most = in_transit ? kClosestGrowth : star_limit(viewport, f.star);  // as large as its star
    const auto way = [&](double a, double b) { return grown(a, b * most, growth); };
    const FinePoint c = growing_place(viewport, x, y);
    const render::ExactRect exact{c.x + way(small->x - kHalf, large->x - kHalf),
                                  c.y + way(small->y - kHalf, large->y - kHalf), way(small->w, large->w),
                                  way(small->h, large->h)};
    const auto whole = [](double v) { return static_cast<std::int32_t>(std::lround(v)); };
    return IconPlace{.box = {whole(exact.x), whole(exact.y), whole(exact.w), whole(exact.h)}, .exact = exact};
}

// Centre of an icon's empire sign (#482): on the side away from its star, so that the sign never lies on the star
// (at the small sizes the icon is smaller than the sign); in transit at the icon's lower left.
render::Point fleet_sign_at(sim::FleetSpot spot, const render::Rect& icon) noexcept {
    const std::int32_t y = icon.y + icon.h - 2;
    switch (spot) {
        case sim::FleetSpot::in_transit:
            return {icon.x + 2, y};
        case sim::FleetSpot::star_primary:  // right of the star
            return {icon.x + icon.w + 1, y};
        default:  // the column left of the star
            return {icon.x - 4, y};
    }
}

// Icons of the fleets, drawn after the stars from the last fleet to the first so the first is on top.
// With `marked` only the icon of the fleet whose panel is open and then the one under the pointer: they play their
// frames.
void draw_fleets(Surface& surface, render::SmoothPainter* painter, const GalaxyMapArt& art, const sim::GalaxyView& view,
                 const MapViewport& viewport, MapMarks& marks, bool marked) {
    const std::size_t step = painter != nullptr ? whole_step(viewport) : viewport.sprite_step();
    const auto draw = [&](const sim::FleetSight& f) {
        if (f.picture >= kFleetPictures || !art.fleet_icons[f.picture][step]) {
            return;
        }
        const std::uint8_t frame = marks.take_icon(f.picture, marked && !viewport.first_icons);
        const auto picture = [&](std::size_t at) -> const render::Sprite& {
            const auto& other = art.fleet_icon_frames[f.picture][at];
            return frame != 0 && frame <= other.size() ? *other[frame - 1U] : *art.fleet_icons[f.picture][at];
        };
        if (const auto place = fleet_icon_place(art, view, viewport, f)) {
            const render::Rect& icon = place->box;
            if (painter != nullptr) {
                painter->picture(surface.pixels(), *surface.clip(), picture(step), &picture(0),
                                 detail_share(map_growth(viewport)), place->exact);
            } else {
                surface.draw(picture(step), {icon.x, icon.y});
            }
            if (marked && !viewport.first_icons) {
                draw_held_mark(surface, icon);
            }
            // Whole inside the map's window when the icon is in it (#549).
            render::Point sign = fleet_sign_at(f.spot, icon);
            const render::ClipRect area = MapLayout::for_canvas(surface.pixels().size()).area();
            const render::Point middle{icon.x + icon.w / 2, icon.y + icon.h / 2};
            if (middle.x >= area.x1 && middle.x <= area.x2 && middle.y >= area.y1 && middle.y <= area.y2) {
                sign.x = std::clamp(sign.x, area.x1 + kSignBox / 2, area.x2 - kSignBox / 2);
                sign.y = std::clamp(sign.y, area.y1 + kSignBox / 2, area.y2 - kSignBox / 2);
            }
            draw_picture_sign(surface, sign, f.picture);
        }
    };
    for (std::size_t i = view.fleets.size(); i-- > 0;) {
        const bool selected = view.fleets[i].selected;
        if (marked ? selected : !selected && marks.hover_fleet != i) {
            draw(view.fleets[i]);
        }
    }
    if (marked && marks.hover_fleet && *marks.hover_fleet < view.fleets.size()) {
        draw(view.fleets[*marks.hover_fleet]);
    }
}

// A line of the map while the seamless zoom looks: as wide as the map has grown, and never jumping by whole pixels.
void draw_growing_line(Surface& surface, render::SmoothPainter& painter, const MapViewport& viewport, FinePoint from,
                       FinePoint to, const render::LinePattern& pattern) {
    painter.line(surface.pixels(), *surface.clip(),
                 {.x1 = from.x, .y1 = from.y, .x2 = to.x, .y2 = to.y, .width = line_width(viewport)}, pattern,
                 viewport.animation);
}

// Wormhole lines (docs/re/galaxy-map.md "Wormhole lines"): from every star that shows its wormhole to the star at the
// other end, in star-table order, so a pair whose ends are both shown is drawn twice (the same pixels).
void draw_wormhole_lines(Surface& surface, render::SmoothPainter* painter, const sim::GalaxyView& view,
                         const MapViewport& viewport, const render::LinePattern& pattern) {
    for (const sim::StarSight& s : view.stars) {
        if (s.wormhole_to >= view.stars.size()) {
            continue;
        }
        const sim::StarSight& partner = view.stars[s.wormhole_to];
        if (painter != nullptr) {
            draw_growing_line(surface, *painter, viewport, growing_place(viewport, s.x, s.y),
                              growing_place(viewport, partner.x, partner.y), pattern);
            continue;
        }
        render::draw_pattern_line(surface.pixels(), viewport.to_screen(s.x, s.y),
                                  viewport.to_screen(partner.x, partner.y), pattern, 0, &*surface.clip());
    }
}

// Relocation lines (docs/re/galaxy-map.md "Relocation lines"): from every star to the star its new ships go to, moving
// like the lines of the fleets.
void draw_relocation_lines(Surface& surface, render::SmoothPainter* painter, const sim::GalaxyView& view,
                           const MapViewport& viewport) {
    for (const sim::StarSight& s : view.stars) {
        if (s.relocation_to >= view.stars.size()) {
            continue;
        }
        const sim::StarSight& target = view.stars[s.relocation_to];
        if (painter != nullptr) {
            draw_growing_line(surface, *painter, viewport, growing_place(viewport, s.x, s.y),
                              growing_place(viewport, target.x, target.y), kRelocationPattern);
            continue;
        }
        render::movement_line(surface.pixels(), viewport.to_screen(s.x, s.y), viewport.to_screen(target.x, target.y),
                              kRelocationPattern, viewport.animation, &*surface.clip());
    }
}

FinePoint middle_of(const render::ExactRect& r) noexcept {
    return {r.x + r.w / 2.0, r.y + r.h / 2.0};
}

// The "eta" text of a fleet whose icon ends at `corner`; none for a negative number of turns. `place`: finds the text's
// corner from its size and its usual corner, null = the usual one.
void draw_eta(Surface& surface, const GalaxyMapArt& art, const sim::FleetSight& f, render::Point corner,
              std::size_t step, std::int16_t eta,
              const std::function<render::Point(render::Size, render::Point)>& place = nullptr) {
    if (eta < 0 || !art.fonts || art.eta_format.empty()) {
        return;
    }
    render::TextStyle style;
    style.font = step > 1 ? 0 : 1;
    style.hspace = kNameSpacing;
    if (const auto colour = sim::picture_colour(f.picture)) {
        const EmpireInk ink(surface.palette(), kMapEmpires, *colour);
        style.colours.fill(ink(kEmpireText[ink.row()][1]));
        style.colours[0] = ink(kEmpireText[ink.row()][0]);
    } else {
        style.colours.fill(kNoEmpireText[1]);
        style.colours[0] = kNoEmpireText[0];
    }
    const std::string text = format_eta(art.eta_format, eta);
    const std::int32_t width = render::text_width(*art.fonts, style, text);
    render::Point at{corner.x - (width - 1), corner.y};
    if (place) {
        at = place({width, art.fonts->faces[style.font].height}, at);
    }
    render::draw_text(surface.pixels(), *art.fonts, style, at, text, &*surface.clip());
}

// Movement lines and "eta" texts (docs/re/galaxy-map.md "Movement lines"), drawn after the stars and before the icons,
// from the last fleet to the first. A line runs from the centre of the icon's size class to the destination star's
// centre; own fleets get the green pattern, all others the red one. The text sits at the icon's bottom right corner,
// right aligned, in the small font and the colours of the fleet's owner.
void draw_fleet_lines(Surface& surface, render::SmoothPainter* painter, const GalaxyMapArt& art,
                      const sim::GalaxyView& view, const MapViewport& viewport) {
    const std::size_t step = viewport.sprite_step();
    const render::Sprite* anchor = art.line_anchors[step].get();
    for (auto it = view.fleets.rbegin(); it != view.fleets.rend(); ++it) {
        const sim::FleetSight& f = *it;
        const std::uint16_t line_to = f.selected ? f.route_to : f.line_to;
        const std::int16_t eta = f.selected ? f.route_eta : f.eta;
        const auto place = line_to < view.stars.size() ? fleet_icon_place(art, view, viewport, f) : std::nullopt;
        if (!place) {
            continue;
        }
        const render::Rect& icon = place->box;
        const render::Point from{icon.x + (anchor ? anchor->size.w / 2 : 4),
                                 icon.y + (anchor ? anchor->size.h / 2 : 4)};
        const sim::StarSight& dest = view.stars[line_to];
        const render::Point to = viewport.to_screen(dest.x, dest.y);
        const bool own = f.owner == view.viewer;
        const render::LinePattern pattern = access_line(surface, own, own ? kOwnLinePattern : kForeignLinePattern);
        if (painter != nullptr) {
            draw_growing_line(surface, *painter, viewport, middle_of(place->exact),
                              growing_place(viewport, dest.x, dest.y), pattern);
        } else {
            render::movement_line(surface.pixels(), from, to, pattern, viewport.animation, &*surface.clip());
        }
        draw_eta(surface, art, f, {icon.x + icon.w, icon.y + icon.h}, step, eta);
    }
}

// The fleet panel's trip line: the same dashed pattern as the movement lines, green for an order that can be given
// and red for one the planner refuses, from the icon's centre to the star's.
void draw_trip_line(Surface& surface, render::SmoothPainter* painter, const GalaxyMapArt& art,
                    const sim::GalaxyView& view, const MapViewport& viewport, const TripLine& trip) {
    if (trip.icon >= view.fleets.size() || trip.star >= view.stars.size()) {
        return;
    }
    const std::size_t step = viewport.sprite_step();
    const auto place = fleet_icon_place(art, view, viewport, view.fleets[trip.icon]);
    if (!place) {
        return;
    }
    const render::Rect& icon = place->box;
    const render::Sprite* anchor = art.line_anchors[step].get();
    const render::Point from{icon.x + (anchor ? anchor->size.w / 2 : 4), icon.y + (anchor ? anchor->size.h / 2 : 4)};
    const sim::StarSight& star = view.stars[trip.star];
    const render::Point to = viewport.to_screen(star.x, star.y);
    const render::LinePattern pattern =
        access_line(surface, trip.green, trip.green ? kOwnLinePattern : kForeignLinePattern);
    if (painter != nullptr) {
        draw_growing_line(surface, *painter, viewport, middle_of(place->exact), growing_place(viewport, star.x, star.y),
                          pattern);
        return;
    }
    render::movement_line(surface.pixels(), from, to, pattern, viewport.animation,
                          surface.clip() ? &*surface.clip() : nullptr);
}

// The stardate at the top of the right panel (docs/re/galaxy-map.md "Stardate readout"): "%d%c%d" of the stardate / 10,
// the separator and the tenth, in font 2 with the colour slots 14, 23, 15 and 23 for the rest, outline style 4 (outline
// colours 2 and 1 for slot 0), the text centred on x 580 with its top at y 29. The original draws it last, unclipped.
void draw_stardate(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view) {
    if (!art.fonts) {
        return;
    }
    render::TextStyle style;
    style.font = kStardateFont;
    style.colours = {kStardateColours[0], kStardateColours[1], kStardateColours[2], kStardateColours[1],
                     kStardateColours[1], kStardateColours[1], kStardateColours[1], kStardateColours[1]};
    style.outline_style = kNameOutlineStyle;
    style.outline_colour = kNameOutline;
    style.outline_slot0 = kNameOutlineSlot0;
    const std::string text =
        std::format("{}{}{}", (std::int64_t{view.stardate_x10} + view.date_shift) / 10, art.stardate_separator,
                    (std::int64_t{view.stardate_x10} + view.date_shift) % 10);
    const std::int32_t width = render::text_width(*art.fonts, style, text);
    const render::Point centre = MapLayout::for_canvas(surface.pixels().size()).moved(kStardateCentre);
    render::draw_text(surface.pixels(), *art.fonts, style, {centre.x - width / 2, centre.y}, text, nullptr);
}

// With the accessibility signs (#297): the class of a star, which the original tells by its colour alone, as a letter
// at the place chosen for it (#516: usually at its lower left).
void draw_class_letter(Surface& surface, const GalaxyMapArt& art, sim::StarClass spectral, render::Point at) {
    render::TextStyle style;
    style.font = 0;
    style.outline_style = kNameOutlineStyle;
    style.outline_colour = kNameOutline;
    style.outline_slot0 = kNameOutlineSlot0;
    style.colours.fill(kPlainText[1]);
    style.colours[0] = kPlainText[0];
    render::draw_text(surface.pixels(), *art.fonts, style, at, class_letter(spectral), &*surface.clip());
}

// The fleet icons on the map: a moved sign rather stays beside them.
std::vector<render::Rect> fleet_boxes(const GalaxyMapArt& art, const sim::GalaxyView& view,
                                      const MapViewport& viewport) {
    std::vector<render::Rect> out;
    for (const sim::FleetSight& f : view.fleets) {
        if (const auto place = fleet_icon_place(art, view, viewport, f)) {
            out.push_back(place->box);
        }
    }
    return out;
}

// ---- Overlays (#170) ----

// Small text in the colours of the viewer's empire (as its star names); `place` says where, from its size.
void overlay_text(Surface& surface, const GalaxyMapArt& art, std::uint8_t colour, std::size_t font,
                  const std::string& text, const std::function<render::Point(render::Size)>& place) {
    if (!art.fonts) {
        return;
    }
    render::TextStyle style;
    style.font = font;
    style.hspace = kNameSpacing;
    style.outline_style = kNameOutlineStyle;
    style.outline_colour = kNameOutline;
    style.outline_slot0 = kNameOutlineSlot0;
    if (colour < kAllColours) {
        const EmpireInk ink(surface.palette(), kMapEmpires, colour);
        style.colours.fill(ink(kEmpireText[ink.row()][1]));
        style.colours[0] = ink(kEmpireText[ink.row()][0]);
    } else {
        style.colours.fill(kPlainText[1]);
        style.colours[0] = kPlainText[0];
    }
    const render::Point at = place({render::text_width(*art.fonts, style, text), art.fonts->faces[font].height});
    render::draw_text(surface.pixels(), *art.fonts, style, at, text, &*surface.clip());
}

// What a figure that has to move at the window's edge rather does not cover: icons, names and the signs beside them.
std::vector<render::Rect> figure_neighbours(const Surface& surface, const GalaxyMapArt& art,
                                            const sim::GalaxyView& view, const MapViewport& viewport,
                                            std::span<const StarSigns> signs) {
    std::vector<render::Rect> out = fleet_boxes(art, view, viewport);
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        if (const render::Rect name = map_name_box(surface.pixels().size(), art, view, viewport, i); !name.empty()) {
            out.push_back(name);
        }
    }
    for (const StarSigns& s : signs) {
        for (const auto& [centre, colour] : s.shapes) {
            out.push_back({centre.x - kSignBox / 2, centre.y - kSignBox / 2, kSignBox, kSignBox});
        }
        if (s.letter) {
            out.push_back({s.letter->x, s.letter->y, kSignBox, kSignBox});
        }
    }
    return out;
}

// The Remake overlays that are switched on: scanner ranges, colony counts, fleet sizes, order turns, arrivals.
void draw_overlays(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, const MapViewport& viewport,
                   const MapOverlays& overlays, MapFigures& figures) {
    const OverlaySettings& on = overlays.settings;
    const std::size_t step = viewport.sprite_step();
    const std::size_t small_font = step > 1 ? 0 : 1;
    const auto& stars = overlays.data.stars;
    const auto star_place = [&](std::size_t i) {
        return FigureStar{.centre = viewport.to_screen(view.stars[i].x, view.stars[i].y),
                          .half = shown_star_side(viewport, view, i) / 2,
                          .name = map_name_box(surface.pixels().size(), art, view, viewport, i)};
    };
    if (on.scan_range) {
        for (std::size_t i = 0; i < stars.size() && i < view.stars.size(); ++i) {
            if (stars[i].scan_units == 0) {
                continue;
            }
            const auto corners = scan_outline(view.stars[i].x, view.stars[i].y, stars[i].scan_units);
            std::array<render::Point, 8> p{};
            for (std::size_t k = 0; k < 8; ++k) {
                p[k] = viewport.to_screen(corners[k].x, corners[k].y);
            }
            for (std::size_t k = 0; k < 8; ++k) {
                render::draw_pattern_line(surface.pixels(), p[k], p[(k + 1) % 8],
                                          access_line(surface, true, kScanPattern), 0, &*surface.clip());
            }
        }
    }
    if (on.colony_badges) {
        for (std::size_t i = 0; i < stars.size() && i < view.stars.size(); ++i) {
            const sim::StarOverlay& s = stars[i];
            if (s.own_colonies == 0 && s.own_outposts == 0) {
                continue;
            }
            std::string text = std::to_string(s.own_colonies);
            if (s.own_outposts != 0) {
                text += "+" + std::to_string(s.own_outposts);
            }
            const FigureStar star = star_place(i);
            overlay_text(surface, art, overlays.data.viewer_colour, small_font, text, [&](render::Size size) {
                return figures.at_star(star, size, {star.centre.x + star.half + 2, star.centre.y - 3});
            });
        }
    }
    if (on.fleet_ships) {
        for (const sim::FleetSight& f : view.fleets) {
            if (f.owner != view.viewer || f.ships < 2) {
                continue;
            }
            if (const auto place = fleet_icon_place(art, view, viewport, f)) {
                // Past the sign that stands right of a primary fleet's icon.
                const bool sign = access_signs() && f.spot == sim::FleetSpot::star_primary &&
                                  sim::picture_colour(f.picture).has_value();
                const render::Point usual{place->box.x + place->box.w + (sign ? kSignBox - 2 : 1), place->box.y - 2};
                overlay_text(surface, art, overlays.data.viewer_colour, small_font, "x" + std::to_string(f.ships),
                             [&](render::Size size) { return figures.at_icon(place->box, size, usual); });
            }
        }
    }
    if (on.order_turns) {
        for (const sim::FleetSight& f : view.fleets) {
            if (const auto place = fleet_icon_place(art, view, viewport, f)) {
                // The icon waits at the upper left of its star: a little to the left, so that the number stays clear.
                draw_eta(
                    surface, art, f, {place->box.x + place->box.w - 4, place->box.y + place->box.h}, step, f.order_eta,
                    [&](render::Size size, render::Point usual) { return figures.at_icon(place->box, size, usual); });
            }
        }
    }
    if (on.arrivals && !art.eta_format.empty()) {
        for (const sim::Arrival& a : overlays.data.arrivals) {
            if (a.star >= view.stars.size()) {
                continue;
            }
            const FigureStar star = star_place(a.star);
            overlay_text(surface, art, overlays.data.viewer_colour, small_font, format_eta(art.eta_format, a.turns),
                         [&](render::Size size) {
                             return figures.at_star(star, size,
                                                    {star.centre.x - size.w / 2, star.centre.y - star.half - 9});
                         });
        }
    }
}

}  // namespace

// Width of the star sprite of a size at a zoom step.
std::int32_t star_sprite_width(std::size_t step, std::uint8_t size) noexcept {
    return kStarSpriteWidths[std::min<std::size_t>(step + size, 5)];
}

// Height of the star names at the viewport's scale.
std::int32_t map_name_height(const GalaxyMapArt& art, const MapViewport& viewport) noexcept {
    return art.fonts ? art.fonts->faces[name_font(viewport.scale)].height : 0;
}

// The eight corners of a scanner range outline around (cx, cy).
std::array<render::Point, 8> scan_outline(std::int32_t cx, std::int32_t cy, std::int32_t r) noexcept {
    const std::int32_t d = r * 2 / 3;  // the corner where both axis differences are equal
    return {{{cx + r, cy},
             {cx + d, cy + d},
             {cx, cy + r},
             {cx - d, cy + d},
             {cx - r, cy},
             {cx - d, cy - d},
             {cx, cy - r},
             {cx + d, cy - d}}};
}

// BUFFER0 entry of a fleet icon: empires have their sizes backwards, monsters forwards.
std::size_t fleet_icon_entry(std::uint8_t picture, std::size_t step) noexcept {
    if (const auto colour = sim::picture_colour(picture)) {
        const std::size_t row = is_new_colour(*colour) ? kMapEmpires.like : *colour;
        return kFirstFleetAnchorEntry + 4 * row + (3 - step);
    }
    if (picture == 8) {
        return 237 + (3 - step);
    }
    return 241 + 4 * static_cast<std::size_t>(picture - 9) + step;
}

// The viewport that shows the whole galaxy.
MapViewport MapViewport::whole_galaxy(std::uint16_t max_scale, std::int16_t zoom_cap) noexcept {
    return {.scale = max_scale, .x = 0, .y = 0, .zoom_cap = zoom_cap, .whole_scale = max_scale};
}

// This viewport moved to where the camera looks.
MapViewport MapViewport::seen_by(const MapCamera& camera, const MapExtent& extent,
                                 const MapLayout& layout) const noexcept {
    MapViewport out = *this;
    const render::Point corner = view_corner(camera, extent, layout);
    out.scale = scale_of(camera, extent);
    out.whole_scale = extent.whole_scale;
    out.x = static_cast<std::int16_t>(std::clamp(corner.x, -32768, 32767));
    out.y = static_cast<std::int16_t>(std::clamp(corner.y, -32768, 32767));
    out.fine.reset();
    return out;
}

// Sprite size class of the scale (0 largest), capped by zoom_cap.
std::size_t MapViewport::sprite_step() const noexcept {
    // Between the original's four scales (larger and wide galaxies): the size of the next one further away.
    std::int32_t step = 3;
    if (scale != 0 && scale <= 10) {
        step = 0;
    } else if (scale != 0 && scale <= 15) {
        step = 1;
    } else if (scale != 0 && scale <= 20) {
        step = 2;
    }
    step = std::min<std::int32_t>(step, zoom_cap);
    return static_cast<std::size_t>(std::clamp<std::int32_t>(step, 0, kSpriteSteps - 1));
}

// Screen position of galaxy coordinates, with the original's 16-bit wrap.
render::Point MapViewport::to_screen(std::int32_t gx, std::int32_t gy) const noexcept {
    if (fine) {
        // A star exactly on a pixel (the one under the pointer) must not fall beside it by the last binary digit.
        constexpr double kRounding = 1e-4;
        constexpr double kFar = 32000.0;
        const auto pixel = [&](double exact) {
            return static_cast<std::int32_t>(std::clamp(std::floor(exact + kRounding), -kFar, kFar));
        };
        const FinePoint exact = to_screen_exactly(gx, gy);
        return {pixel(exact.x), pixel(exact.y)};
    }
    const std::int32_t s = scale == 0 ? 1 : scale;  // a zero scale never comes from a valid save; avoid dividing by it
    const std::int32_t sx = wrap16(wrap16(gx - x) * 10 / s + kMapOrigin);
    const std::int32_t sy = wrap16(wrap16(gy - y) * 10 / s + kMapOrigin);
    return {sx, sy};
}

FinePoint MapViewport::to_screen_exactly(std::int32_t gx, std::int32_t gy) const noexcept {
    const double s = fine ? fine->scale : static_cast<double>(std::max<std::uint16_t>(scale, 1));
    const FinePoint corner = fine ? fine->corner : FinePoint{static_cast<double>(x), static_cast<double>(y)};
    return {(gx - corner.x) * 10.0 / s + kMapOrigin, (gy - corner.y) * 10.0 / s + kMapOrigin};
}

render::Point MapViewport::to_galaxy(render::Point screen) const noexcept {
    const render::Point in{screen.x - kMapOrigin, screen.y - kMapOrigin};
    if (fine) {
        return {static_cast<std::int32_t>(std::floor(fine->corner.x + in.x * fine->scale / 10.0)),
                static_cast<std::int32_t>(std::floor(fine->corner.y + in.y * fine->scale / 10.0))};
    }
    return {x + in.x * scale / 10, y + in.y * scale / 10};
}

double MapViewport::names_inside() const noexcept {
    if (!fine) {
        return scale == whole_scale ? 1.0 : 0.0;
    }
    constexpr double kGone = 0.2;  // so much closer than the whole view every name stands under its star
    return std::clamp(1.0 - (whole_scale / fine->scale - 1.0) / kGone, 0.0, 1.0);
}

namespace {

// The palette entry nearest to a colour between two others. A wrong hue counts more than a wrong brightness: the
// palette has few dull colours, and a dull green must not become a bright one for a moment.
std::uint8_t nearest_between(const formats::Vga6Palette& palette, std::array<std::int32_t, 3> want) noexcept {
    std::int32_t best = std::numeric_limits<std::int32_t>::max();
    std::uint8_t found = 0;
    for (std::size_t i = 0; i < palette.size(); ++i) {
        const std::int32_t r = palette[i].r - want[0];
        const std::int32_t g = palette[i].g - want[1];
        const std::int32_t b = palette[i].b - want[2];
        const std::int32_t hue = (r - g) * (r - g) + (g - b) * (g - b) + (r - b) * (r - b);
        const std::int32_t d = r * r + g * g + b * b + 2 * hue;
        if (d < best) {
            best = d;
            found = static_cast<std::uint8_t>(i);
        }
    }
    return found;
}

}  // namespace

// The colours on the screen while the map shows, as draw_galaxy_map sets them.
Expected<formats::Vga6Palette, std::string> galaxy_map_palette(Assets& assets) {
    auto palette = assets.font_palette(kGalaxyPalette);
    if (!palette) {
        return Unexpected<std::string>{palette.error()};
    }
    auto frame = assets.picture(kBuffer0, kFrameEntry);
    if (!frame) {
        return Unexpected<std::string>{frame.error()};
    }
    Surface screen;
    screen.set_palette((*palette)->colours);
    if ((*frame)->palette) {
        screen.apply(*(*frame)->palette);
    }
    return screen.palette();
}

Expected<std::shared_ptr<const GalaxyMapArt>, std::string> load_galaxy_map_art(Assets& assets,
                                                                               const sim::GalaxyView& view) {
    auto art = std::make_shared<GalaxyMapArt>();
    // Sprites are collected with their first error, the other data fails at once.
    std::string error;
    const auto load = [&](std::string_view archive, std::size_t entry) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry);
        if (!s) {
            if (error.empty()) {
                OPENMOO2_LOG_WARN("ui", "galaxy map: picture missing: {}", s.error());
                error = std::format("galaxy map: {}", s.error());
            }
            return nullptr;
        }
        return *s;
    };
    auto palette = assets.font_palette(kGalaxyPalette);
    if (!palette) {
        OPENMOO2_LOG_WARN("ui", "galaxy map: palette {} missing: {}", kGalaxyPalette, palette.error());
        return Unexpected<std::string>{std::format("galaxy map: {}", palette.error())};
    }
    art->base_palette = (*palette)->colours;
    if (view.layout.slots > static_cast<int>(kDataColours)) {
        add_empire_colours(art->base_palette, kMapEmpires);
    }
    art->pointer_images = *palette;
    auto frame_pic = assets.picture(kBuffer0, kFrameEntry);
    if (!frame_pic) {
        OPENMOO2_LOG_WARN("ui", "galaxy map: frame missing: {}", frame_pic.error());
        return Unexpected<std::string>{std::format("galaxy map: {}", frame_pic.error())};
    }
    art->frame_palette = (*frame_pic)->palette;
    art->frame = load(kBuffer0, kFrameEntry);
    art->turn_button = load(kBuffer0, kTurnPictureEntry);
    Surface shown;  // for its colours
    shown.set_palette(art->base_palette);
    if (art->frame_palette) {
        shown.apply(*art->frame_palette);
    }
    const formats::Vga6Palette colours = shown.palette();
    art->run_button = respelled(art->turn_button, nullptr, button_word(ButtonWordKind::map_run), &colours);
    if (const auto down = assets.sprite(kBuffer0, kTurnPictureEntry, 1)) {
        art->run_down = respelled(art->turn_button, *down, button_word(ButtonWordKind::map_run_held), &colours);
    }
    for (std::size_t k = 0; k < kMapButtons; ++k) {
        art->pressed[k] = pressed_picture(assets, kBuffer0, 1 + k);
    }
    for (std::size_t k = 0; k < kStarfieldLayers; ++k) {
        art->starfield[k] = load(kStarBg, k);
    }
    // Nebulae and stars the galaxy has.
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
    // The black hole frames are loaded only when the galaxy has a black hole (as many as the picture has, up to 16).
    bool has_black_hole = false;
    for (const sim::StarSight& s : view.stars) {
        has_black_hole = has_black_hole || s.spectral == sim::StarClass::black_hole;
    }
    for (std::size_t step = 0; step < kSpriteSteps && has_black_hole; ++step) {
        auto pic = assets.picture(kBuffer0, kFirstBlackHoleEntry + step);
        if (!pic) {
            if (error.empty()) {
                OPENMOO2_LOG_WARN("ui", "galaxy map: black hole picture missing: {}", pic.error());
                error = std::format("galaxy map: {}", pic.error());
            }
            continue;
        }
        const std::size_t frames = std::min<std::size_t>((*pic)->frame_count, kBlackHoleFrames);
        for (std::size_t f = 0; f < frames; ++f) {
            auto sprite = assets.sprite(kBuffer0, kFirstBlackHoleEntry + step, f);
            if (!sprite) {
                if (error.empty()) {
                    error = std::format("galaxy map: {}", sprite.error());
                }
                continue;
            }
            art->black_holes[step][f] = *sprite;
            art->black_hole_frames[step] = f + 1;
        }
    }
    // Icons only for the fleets on the map, with their animation frames; those of a new colour are made from an old
    // one's.
    const auto new_colours = map_empire_palette(assets);
    if (!new_colours) {
        return Unexpected<std::string>{std::format("galaxy map: {}", new_colours.error())};
    }
    for (const sim::FleetSight& f : view.fleets) {
        if (f.picture >= kFleetPictures) {
            continue;
        }
        for (std::size_t step = 0; step < kSpriteSteps; ++step) {
            if (!art->fleet_icons[f.picture][step]) {
                const std::size_t entry = fleet_icon_entry(f.picture, step);
                const auto colour = sim::picture_colour(f.picture);
                const auto in_colour = [&](std::shared_ptr<const render::Sprite> icon) {
                    if (!icon || !colour || !is_new_colour(*colour)) {
                        return icon;
                    }
                    return std::make_shared<const render::Sprite>(
                        EmpireInk(*new_colours, kMapEmpires, *colour).sprite(*icon));
                };
                art->fleet_icons[f.picture][step] = in_colour(load(kBuffer0, entry));
                auto pic = assets.picture(kBuffer0, entry);
                const std::size_t frames = pic ? std::min<std::size_t>((*pic)->frame_count, kIconFrames) : 0;
                for (std::size_t frame = 1; frame < frames; ++frame) {
                    if (auto sprite = assets.sprite(kBuffer0, entry, frame)) {
                        art->fleet_icon_frames[f.picture][step].push_back(in_colour(*sprite));
                    }
                }
            }
        }
    }
    if (!view.fleets.empty()) {
        for (std::size_t step = 0; step < kSpriteSteps; ++step) {
            art->fleet_anchors[step] = load(kBuffer0, kFirstFleetAnchorEntry + step);
            // For the fleet panel's line too, which needs no fleet under way.
            art->line_anchors[step] = load(kBuffer0, kFirstFleetAnchorEntry + (kSpriteSteps - 1 - step));
        }
    }
    // Marks of the stars with a gate.
    for (const sim::StarSight& s : view.stars) {
        for (std::size_t small = 0; small < 2; ++small) {
            if (s.gate_second && !art->gate_marks[0][small]) {
                art->gate_marks[0][small] = load(kBuffer0, kGateMarkEntries[0] + small);
            }
            if (s.gate_first && !art->gate_marks[1][small]) {
                art->gate_marks[1][small] = load(kBuffer0, kGateMarkEntries[1] + small);
            }
        }
    }
    if (view.hyperspace_flux) {
        auto strings = assets.h_strings();
        if (!strings) {
            OPENMOO2_LOG_WARN("ui", "galaxy map: string table missing: {}", strings.error());
            return Unexpected<std::string>{std::format("galaxy map: {}", strings.error())};
        }
        auto flux = (*strings)->at(kFluxText);
        if (!flux) {
            OPENMOO2_LOG_WARN("ui", "galaxy map: flux text missing: {}", flux.error().message);
            return Unexpected<std::string>{std::format("galaxy map: {}", flux.error().message)};
        }
        art->flux_text = std::string{*flux};
    }
    const bool any_line = std::any_of(view.fleets.begin(), view.fleets.end(), [](const sim::FleetSight& f) {
        return f.line_to != sim::kNoStar || f.route_to != sim::kNoStar;
    });
    // With any own fleet too: an order can start the first trip while the map is open (the overlay `order_turns`).
    const bool own_fleet =
        std::ranges::any_of(view.fleets, [&](const sim::FleetSight& f) { return f.owner == view.viewer; });
    if (any_line || own_fleet) {
        auto strings = assets.h_strings();
        if (!strings) {
            OPENMOO2_LOG_WARN("ui", "galaxy map: string table missing: {}", strings.error());
            return Unexpected<std::string>{std::format("galaxy map: {}", strings.error())};
        }
        auto eta = (*strings)->at(kEtaText);
        if (!eta) {
            OPENMOO2_LOG_WARN("ui", "galaxy map: eta text missing: {}", eta.error().message);
            return Unexpected<std::string>{std::format("galaxy map: {}", eta.error().message)};
        }
        art->eta_format = std::string{*eta};
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        OPENMOO2_LOG_WARN("ui", "galaxy map: fonts missing: {}", fonts.error());
        return Unexpected<std::string>{std::format("galaxy map: {}", fonts.error())};
    }
    art->fonts = *fonts;
    auto value_texts = load_map_value_texts(assets);
    if (!value_texts) {
        OPENMOO2_LOG_WARN("ui", "galaxy map: value texts missing: {}", value_texts.error());
        return Unexpected<std::string>{std::format("galaxy map: {}", value_texts.error())};
    }
    art->value_texts = std::move(*value_texts);
    art->stardate_separator = stardate_separator(assets.language());
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    OPENMOO2_LOG_DEBUG("ui", "galaxy map art: {} stars, {} fleets, {} nebulae", view.stars.size(), view.fleets.size(),
                       view.nebulae.size());
    return std::shared_ptr<const GalaxyMapArt>{std::move(art)};
}

// The two text colours of an empire.
EmpireTextColours empire_text_colours(const Surface& surface, std::uint8_t colour) {
    const EmpireInk ink(surface.palette(), kMapEmpires, colour);
    const std::uint8_t body = kEmpireText[ink.row()][1];
    return {ink(kEmpireText[ink.row()][0]), ink(body), {ink(body), ink(body + 1), ink(body + 2), ink(body + 3)}};
}

// One frame of the map in the original's drawing order; returns the text style of the panel's values.
render::TextStyle draw_galaxy_map(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view,
                                  const MapViewport& viewport, const Parallax& parallax, const MapOverlays* overlays,
                                  const TripLine* trip, const WideFrame* wide_frame) {
    const MapLayout layout = MapLayout::for_canvas(surface.pixels().size());
    const render::ClipRect area = layout.area();
    // An opaque screen: start from black (index 0), whatever the previous screen left.
    surface.clear_clip();
    surface.fill(0);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    // The seamless zoom draws everything at its own size and place (#905).
    render::SmoothPainter own_painter;
    render::SmoothPainter* const painter =
        !viewport.fine ? nullptr : (viewport.painter != nullptr ? viewport.painter : &own_painter);
    const double growth = map_growth(viewport);
    // Starfield (three layers, each tiled to follow its parallax offset), clipped to the map window.
    surface.set_clip(area);
    for (std::size_t k = 0; k < kStarfieldLayers; ++k) {
        if (art.starfield[k] && painter != nullptr) {
            draw_far_stars(surface, painter->dots(*art.starfield[k]), viewport.fine->far[k],
                           grown(1.0, depth_look(viewport.fine->depth).spread[k], growth),
                           k + 1 == kStarfieldLayers ? depth_look(viewport.fine->depth).wide * growth : 0.0, area);
        } else if (art.starfield[k]) {
            draw_starfield(surface, *art.starfield[k], parallax[k]);
        }
    }
    // The frame with the panels; its palette part sets the screen colours 0..191.
    surface.set_clip({0, 0, surface.width() - 1, surface.height() - 1});
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    if (art.frame && layout.original()) {
        surface.draw(*art.frame, {0, 0});
    } else if (art.frame) {
        draw_wide_frame(surface.pixels(), wide_frame != nullptr ? *wide_frame : make_wide_frame(*art.frame, layout));
    }
    if (art.turn_button && viewport.turn_button) {
        surface.draw(*art.turn_button, layout.moved(kTurnPictureAt));
    }
    if (painter != nullptr) {
        constexpr std::size_t kSteady = 192;  // boxes over the map change the colours from here on
        painter->use(surface.palette(), kSteady);
    }
    // Nebulae: top-left corner at their galaxy coordinates.
    const std::size_t step = viewport.sprite_step();
    surface.set_clip(area);
    const MapAreaStyle style = overlays != nullptr ? overlays->settings.areas : MapAreaStyle::off;
    const bool areas = style != MapAreaStyle::off;
    const auto draw_lines = [&] {
        draw_wormhole_lines(surface, painter, view, viewport, areas ? kWormholeOnAreasPattern : kWormholePattern);
        if (viewport.relocation_lines) {
            draw_relocation_lines(surface, painter, view, viewport);
        }
    };
    // With the areas on, the lines always come after the nebulae: they lie above the areas.
    if (viewport.lines_below_nebulae && !areas) {
        draw_lines();
    }
    for (const sim::Nebula& n : view.nebulae) {
        if (n.kind < sim::kNebulaKinds && painter != nullptr) {
            draw_growing_nebula(surface, *painter, art.nebulae[n.kind], n, viewport);
        } else if (n.kind < sim::kNebulaKinds) {
            draw_nebula(surface, art.nebulae[n.kind], step, viewport, viewport.to_screen(n.x, n.y));
        }
    }
    if (areas) {
        if (viewport.area_painter != nullptr) {
            viewport.area_painter->draw(surface, view, viewport, style);
        } else {
            AreaPainter{}.draw(surface, view, viewport, style);
        }
    }
    if (!viewport.lines_below_nebulae || areas) {
        draw_lines();
    }

    MapMarks marks = viewport.marks;
    const bool kept = access_signs() && viewport.signs != nullptr;
    const std::vector<StarSigns> placed =
        access_signs() && !kept
            ? layout_map_signs(surface.pixels().size(), art, view, viewport, fleet_boxes(art, view, viewport))
            : std::vector<StarSigns>{};
    const std::vector<StarSigns>& signs = kept ? *viewport.signs : placed;
    const auto marked_name = [&](std::optional<std::size_t> star) {
        if (star && has_map_name(view, *star)) {
            draw_star_name(surface, art, view, viewport, *star, signs,
                           marks.take_name(view.stars[*star].shares.size() > 1));
        }
    };
    const auto draw_stars = [&] {
        // Stars whose centre lies strictly inside the map window border (21 < x < 527, 21 < y < 421), sprite by class
        // and size + step, frame 0.
        for (std::size_t i = 0; i < view.stars.size(); ++i) {
            const sim::StarSight& s = view.stars[i];
            const auto cls = static_cast<std::size_t>(s.spectral);
            const std::size_t size_step = static_cast<std::size_t>(s.size) + step;
            if (s.spectral == sim::StarClass::black_hole || cls >= art.stars.size() || size_step >= kStarSpriteSizes ||
                !art.stars[cls][size_step]) {
                continue;
            }
            const render::Point c = viewport.to_screen(s.x, s.y);
            // The seamless zoom lets a star slide out of the window instead (the clip cuts it).
            if (!viewport.fine && (c.x <= area.x1 - 1 || c.x >= area.x2 || c.y <= area.y1 - 1 || c.y >= area.y2)) {
                continue;
            }
            const double share = viewport.blink_star == i ? viewport.blink_share : 1.0;
            if (painter != nullptr) {
                const auto size = std::min<std::size_t>(s.size, kStarSpriteSizes - 1);
                const auto& small = art.stars[cls][std::min(size + whole_step(viewport), kStarSpriteSizes - 1)];
                if (small) {
                    painter->picture(
                        surface.pixels(), area, *small, art.stars[cls][size].get(), detail_share(growth),
                        square_at(growing_place(viewport, s.x, s.y), exact_star_side(viewport, view, i) * share));
                }
            } else if (share < 1.0) {  // the whole galaxy is as close as it gets: only this star changes its size
                constexpr std::size_t kSteady = 192;
                const render::Sprite& sprite = *art.stars[cls][size_step];
                const render::Point corner = centred(sprite, c);
                const double w = sprite.size.w, h = sprite.size.h;
                own_painter.use(surface.palette(), kSteady);
                own_painter.picture(
                    surface.pixels(), area, sprite, nullptr, 0.0,
                    {corner.x + w * (1.0 - share) / 2.0, corner.y + h * (1.0 - share) / 2.0, w * share, h * share});
            } else {
                const render::Sprite& sprite = *art.stars[cls][size_step];
                surface.draw(sprite, centred(sprite, c));
            }
            if (i < signs.size() && signs[i].letter) {
                draw_class_letter(surface, art, s.spectral, *signs[i].letter);
            }
        }
    };
    if (viewport.measuring) {  // the original's other drawing order: the names cover the stars and their marks
        draw_stars();
        draw_gate_marks(surface, painter, art, view, viewport);
    }
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        draw_star_name(surface, art, view, viewport, i, signs);
    }
    // Black holes before the stars, centred on their position. Each hole runs one frame ahead of the one before it in
    // the star table (verified with three holes, docs/re/new-game.md); the first shows the animation counter's frame.
    std::size_t hole_ordinal = 0;
    for (const sim::StarSight& s : view.stars) {
        if (s.spectral != sim::StarClass::black_hole) {
            continue;
        }
        const std::size_t hole_step = painter != nullptr ? whole_step(viewport) : step;
        const std::size_t frames = art.black_hole_frames[hole_step];
        const std::size_t frame = frames == 0 ? 0 : (viewport.black_hole_frame + hole_ordinal) % frames;
        const std::size_t before = frames == 0 ? 0 : (viewport.black_hole_before + hole_ordinal) % frames;
        ++hole_ordinal;
        if (painter != nullptr) {
            const auto& small = art.black_holes[hole_step][frame];
            const auto& large = art.black_holes[0][frame];
            if (frames != 0 && small && large) {
                const double side = grown(small->size.w, kClosestGrowth * large->size.w, growth);
                FinePoint middle = growing_place(viewport, s.x, s.y);
                if (small->size.w % 2 == 0) {  // the original puts the middle of such a picture half a pixel further
                    middle = {middle.x + kHalf * (1.0 - growth), middle.y + kHalf * (1.0 - growth)};
                }
                painter->picture(surface.pixels(), area, *small, large.get(), detail_share(growth),
                                 square_at(middle, side));
            }
        } else if (frames != 0 && art.black_holes[step][frame]) {
            const render::Point c = viewport.to_screen(s.x, s.y);
            // While measuring, the pass that steps the frame shows the old one below the new one (galaxy-map.md).
            if (viewport.measuring && before != frame && art.black_holes[step][before]) {
                surface.draw(*art.black_holes[step][before], centred(*art.black_holes[step][before], c));
            }
            const render::Sprite& sprite = *art.black_holes[step][frame];
            surface.draw(sprite, centred(sprite, c));
        }
    }
    if (!viewport.measuring) {
        draw_gate_marks(surface, painter, art, view, viewport);
        if (viewport.movement) {
            draw_fleet_lines(surface, painter, art, view, viewport);
        }
    }
    if (trip != nullptr) {
        draw_trip_line(surface, painter, art, view, viewport, *trip);
        marked_name(trip->star);
    }
    marked_name(marks.hover_star);
    if (!viewport.measuring) {
        draw_stars();
    }
    draw_fleets(surface, painter, art, view, viewport, marks, false);
    marked_name(marks.box_star);
    draw_fleets(surface, painter, art, view, viewport, marks, true);
    if (overlays != nullptr && overlays->settings.any()) {
        surface.set_clip(area);
        MapFigures figures(area, figure_neighbours(surface, art, view, viewport, signs));
        draw_overlays(surface, art, view, viewport, *overlays, figures);
        draw_star_marks(surface, art, view, viewport, *overlays, &figures);
        draw_ship_range(surface, view, viewport, *overlays);
    }
    surface.clear_clip();
    draw_stardate(surface, art, view);
    draw_flux_label(surface, art, view, viewport.value_pulse);
    if (view.values && art.fonts) {
        const render::Rect first = layout.place(kValueBoxes[0]);
        return draw_map_values(surface, *art.fonts, art.value_texts, *view.values, viewport.value_pulse,
                               {first.x - kValueBoxes[0].x, first.y - kValueBoxes[0].y});
    }
    return {};
}

// Whether a point is on an icon, its right and lower border included.
static bool on_icon(const render::Rect& icon, render::Point at) noexcept {
    return at.x >= icon.x && at.x <= icon.x + icon.w && at.y >= icon.y && at.y <= icon.y + icon.h;
}

// See the header.
GalaxyMapScreen::GalaxyMapScreen(sim::GalaxyView view, MapViewport viewport, std::shared_ptr<const GalaxyMapArt> art)
    : view_(std::move(view)), viewport_(viewport), saved_scale_(viewport.whole_scale), art_(std::move(art)) {
    given_ = art_;
    // The icon rectangles of the fleets (#108) stop a click from picking the star below (#117).
    icon_hit_ = [this](render::Point at) {
        return art_ && std::any_of(view_.fleets.begin(), view_.fleets.end(), [&](const sim::FleetSight& f) {
                   const auto place = fleet_icon_place(*art_, view_, viewport_, f);
                   return place && on_icon(place->box, at);
               });
    };
}

// An order can bring a technology with a longer scanner range: fleets of another colour come into sight.
bool GalaxyMapScreen::lacks_icons(const sim::GalaxyView& view) const noexcept {
    return art_ && std::ranges::any_of(view.fleets, [this](const sim::FleetSight& f) {
               return f.picture < kFleetPictures && !art_->fleet_icons[f.picture][0];
           });
}

// Where the pressed pictures of the six painted buttons are among those of kMapButtonFields.
constexpr std::array<std::size_t, kPaintedBar> kBarPictures{2, 3, 4, 7, 8, 9};

// This map writes the bar's words in our own letters (#2626, Remake at every size): the frame and the pictures of the
// buttons held down get clean plates and our words. The art as loaded stays, and Classic draws it as it is.
void GalaxyMapScreen::mend_frame() {
    art_ = given_;
    plates_.reset();
    faces_of_.reset();
    bar_parts_.reset();
    wide_frame_.reset();
    if (!art_ || !art_->frame || !(art_->frame->size == kScreenSize) || !bar_buttons_.shown ||
        !is_grey_bar(*art_->frame)) {
        return;
    }
    auto plates = std::make_shared<GalaxyMapArt>(*art_);
    plates->frame = std::make_shared<const render::Sprite>(without_bar_words(*art_->frame, {0, 0}));
    const auto written = [](const render::Sprite& clean, render::Point corner, std::optional<std::size_t> held) {
        auto out = std::make_shared<render::Sprite>(clean);
        write_bar_words(dots_of(*out, corner), held);
        return out;
    };
    auto art = std::make_shared<GalaxyMapArt>(*plates);
    art->frame = written(*plates->frame, {0, 0}, std::nullopt);
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        const std::size_t n = kBarPictures.at(k);
        if (art_->pressed.at(n)) {
            const render::Point at = kMapButtonPictureAt.at(n);
            plates->pressed.at(n) =
                std::make_shared<const render::Sprite>(without_bar_words(*art_->pressed.at(n), at, k));
            art->pressed.at(n) = written(*plates->pressed.at(n), at, k);
        }
    }
    art_ = std::move(art);
    plates_ = std::move(plates);
    // The long bar is made of the clean plates: our wider words reach columns it lays its metal from.
    const GalaxyMapArt& clean = *plates_;
    std::array<std::shared_ptr<const render::Sprite>, kPaintedBar> pressed;
    std::array<render::Point, kPaintedBar> at;
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        pressed.at(k) = clean.pressed.at(kBarPictures.at(k));
        at.at(k) = kMapButtonPictureAt.at(kBarPictures.at(k));
    }
    bar_parts_ = BarParts::from(clean.frame.get(), pressed, at);
}

void GalaxyMapScreen::set_art(std::shared_ptr<const GalaxyMapArt> art) {
    given_ = std::move(art);
    mend_frame();
    look_at_bar();
    painter_ = {};
    star_most_old_ = true;
}

void GalaxyMapScreen::pictures_changed() {
    if (auto again = art_source_ ? art_source_(view_) : nullptr) {
        set_art(std::move(again));
    }
}

// The fleet icon under a point, the topmost one.
std::optional<std::size_t> GalaxyMapScreen::icon_at(render::Point at) const {
    // On a zoomed map there are icons beyond its window, under the panel and the buttons.
    const render::ClipRect area = map_layout_.area();
    if (!art_ || at.x < area.x1 || at.x > area.x2 || at.y < area.y1 || at.y > area.y2) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < view_.fleets.size(); ++i) {
        const auto place = fleet_icon_place(*art_, view_, viewport_, view_.fleets[i]);
        if (place && on_icon(place->box, at)) {
            return i;  // the first icon of the list is drawn last, so it is the one on top
        }
    }
    return std::nullopt;
}

// Screen position of a fleet's icon.
std::optional<render::Point> GalaxyMapScreen::icon_position(std::size_t icon) const {
    if (!art_ || icon >= view_.fleets.size()) {
        return std::nullopt;
    }
    const auto place = fleet_icon_place(*art_, view_, viewport_, view_.fleets[icon]);
    return place ? std::optional{render::Point{place->box.x, place->box.y}} : std::nullopt;
}

// The star under a point.
std::optional<std::size_t> GalaxyMapScreen::star_at(render::Point p) const {
    const render::ClipRect area = map_layout_.area();
    if (p.x < area.x1 || p.x > area.x2 || p.y < area.y1 || p.y > area.y2) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < view_.stars.size(); ++i) {
        const render::Point c = viewport_.to_screen(view_.stars[i].x, view_.stars[i].y);
        const std::int32_t d = (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y);
        const std::int32_t radius = star_reach(viewport_, view_, i);
        if (d <= radius * radius) {
            return i;  // the first of the table, not the nearest
        }
    }
    return std::nullopt;
}

// The galaxy's size for the camera.
MapExtent GalaxyMapScreen::extent() const noexcept {
    return {.width = view_.width,
            .height = view_.height,
            .whole_scale = viewport_.whole_scale,
            .saved_scale = saved_scale_};
}

// Takes scale, corner and starfield from the original's zoom view or from the Remake camera.
void GalaxyMapScreen::look() {
    visit_.reset();
    viewport_.blink_star.reset();
    if (zoom_ != nullptr) {
        viewport_.fine.reset();
        seamless_shown_ = false;
        viewport_.scale = zoom_->scale == 0 ? viewport_.whole_scale : zoom_->scale;
        viewport_.x = static_cast<std::int16_t>(zoom_->corner.x);
        viewport_.y = static_cast<std::int16_t>(zoom_->corner.y);
        parallax_ = zoom_->starfield;
        return;
    }
    MapExtent whole = extent();
    whole.whole_scale = whole_scale_for(whole, map_layout_);  // depends on the window (#432, #503)
    old_pictures_.reset();
    seamless_shown_ = seamless();
    if (seamless_shown_) {
        glide_.show(fine_view(*camera_, whole, map_layout_));
        look_fine(whole);
        return;
    }
    if (camera_ != nullptr && camera_->fine) {  // the setting was switched off
        *camera_ = stepped_camera(*camera_, whole, map_layout_);
    }
    viewport_ = viewport_.seen_by(camera_ != nullptr ? *camera_ : MapCamera{}, whole, map_layout_);
    parallax_ = parallax_at(viewport_);
}

// The viewport of the seamless zoom. The whole galaxy is drawn as without it, pixel for pixel.
void GalaxyMapScreen::look_fine(const MapExtent& whole) {
    const FineView& view = glide_.shown();
    if (shows_whole(view, whole)) {
        viewport_ = viewport_.seen_by({}, whole, map_layout_);
        parallax_ = parallax_at(viewport_);
        return;
    }
    const FinePoint corner = fine_corner(view, map_layout_);
    const auto unit = [](double v) { return static_cast<std::int16_t>(std::clamp(std::floor(v), -32768.0, 32767.0)); };
    viewport_.whole_scale = whole.whole_scale;
    viewport_.scale = picture_scale(view.scale, whole.whole_scale);
    viewport_.x = unit(corner.x);
    viewport_.y = unit(corner.y);
    viewport_.fine =
        FineLook{.scale = view.scale, .corner = corner, .whole_corner = view_corner({}, whole, map_layout_)};
    viewport_.fine->depth = depth_ != nullptr && *depth_;
    viewport_.fine->far =
        far_offsets(view, fine_view({}, whole, map_layout_), map_growth(viewport_), viewport_.fine->depth);
}

// Takes over what the glide shows now. Letters of another size do not replace the old ones at once, they fade in.
void GalaxyMapScreen::follow_glide() {
    const MapExtent whole = extent();
    const std::uint16_t before = viewport_.scale;
    if (!visit_) {
        *camera_ = fine_camera(glide_.goal(), whole);
    }
    look_fine(whole);
    if (name_font(before) != name_font(viewport_.scale) && !access_look().calm) {
        // A second change during a fade starts from the letters that are seen most.
        const bool early = old_pictures_ && old_pictures_->ticks * 2 < kFadeTicks;
        old_pictures_ = OldPictures{early ? old_pictures_->scale : before, 0};
    }
}

void GalaxyMapScreen::set_seamless(const bool* on) {
    seamless_ = on;
    if (camera_ != nullptr) {
        look();
    }
}

// Begins a look at a star. The map is drawn as with the seamless zoom until it ends.
bool GalaxyMapScreen::visit(std::size_t star) {
    if (camera_ == nullptr || star >= view_.stars.size() || access_look().calm || box_above() || disabled_by_box()) {
        return false;
    }
    look();
    const MapExtent whole = extent();
    const sim::StarSight& s = view_.stars[star];
    visit_whole_ = !in_window(star);
    const FineView from = fine_view(*camera_, whole, map_layout_);
    visit_.emplace(star, FinePoint{static_cast<double>(s.x), static_cast<double>(s.y)}, from,
                   visit_whole_ ? fine_view({}, whole, map_layout_) : from);
    seamless_shown_ = true;
    glide_.show(from);
    look_fine(whole);
    OPENMOO2_LOG_DEBUG("ui", "map: a look at star {}, scale {:.2f}, in the window: {}", star, from.scale,
                       !visit_whole_);
    return true;
}

void GalaxyMapScreen::end_visit() {
    if (!visit_) {
        return;
    }
    if (visit_whole_) {
        *camera_ = {};
    }
    look();
    OPENMOO2_LOG_DEBUG("ui", "map: the look at a star is over, scale {}", viewport_.scale);
}

void GalaxyMapScreen::tick_visit() {
    visit_->tick();
    if (visit_->part() == MapVisit::Part::over) {
        end_visit();
        return;
    }
    glide_.show(visit_->view());
    follow_glide();
    viewport_.blink_star = visit_->star();
    viewport_.blink_share = visit_->star_share();
}

void GalaxyMapScreen::rest_glide() {
    end_visit();
    if (gliding()) {
        glide_.rest();
        follow_glide();
    }
}

void GalaxyMapScreen::centre_on(render::Point galaxy) {
    if (camera_ == nullptr || camera_->scale == 0) {
        return;  // the whole galaxy is shown
    }
    camera_->middle = galaxy;
    if (camera_->fine) {
        camera_->fine->x = galaxy.x;
        camera_->fine->y = galaxy.y;
    }
    look();
}

void GalaxyMapScreen::set_camera(MapCamera* camera) {
    camera_ = camera;
    look();
}

void GalaxyMapScreen::set_zoom(MapZoomView* zoom) {
    zoom_ = zoom;
    look();
    zoom_step_ = static_cast<std::int32_t>(viewport_.sprite_step());
}

// +1 / -1 when the event is a zoom key or button, else 0.
int GalaxyMapScreen::zoom_request(const InputEvent& event) const {
    if (event.type == InputEvent::Type::key_down && event.key == Key::character) {
        return event.character == '+' ? 1 : (event.character == '-' ? -1 : 0);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (map_layout_.place(kZoomInButton).contains(event.pos)) {
            return 1;
        }
        return map_layout_.place(kZoomOutButton).contains(event.pos) ? -1 : 0;
    }
    return 0;
}

void GalaxyMapScreen::zoom_into(const render::ClipRect& frame) {
    if (zoom_ == nullptr) {
        return;
    }
    *zoom_ = zoomed_into(*zoom_, frame, viewport_.scale, zoom_step_scale(zoom_step_, viewport_.whole_scale));
    look();
}

// One zoom step: the Remake camera at once, the original's way through its zoom screen.
Transition GalaxyMapScreen::zoom(int direction) {
    if (camera_ != nullptr) {
        const render::ClipRect a = map_layout_.area();
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: zoom {} with the camera", direction);
        if (seamless()) {
            const double from = glide_.goal().scale;
            const FinePoint middle{(a.x1 + a.x2 - 1) / 2.0, (a.y1 + a.y2 - 1) / 2.0};
            glide_.zoom(next_stop(from, direction, extent()) / from, middle, access_look().calm, extent(), map_layout_);
            follow_glide();
            return Transition::stay();
        }
        *camera_ = zoomed(*camera_, extent(), map_layout_, direction, {(a.x1 + a.x2 + 1) / 2, (a.y1 + a.y2 + 1) / 2});
        look();
        return Transition::stay();
    }
    if (zoom_ == nullptr) {
        return Transition::stay();
    }
    if (direction > 0) {
        constexpr std::uint16_t kClosest = 10;
        if (viewport_.scale <= kClosest) {
            return Transition::stay();
        }
        zoom_step_ = std::max(zoom_step_ - 1, 0);
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: zoom in from scale {}, the zoom screen opens", viewport_.scale);
        return Transition::push(std::make_unique<MapZoomScreen>(*this, pointer_));
    }
    if (viewport_.scale < viewport_.whole_scale) {
        const auto before = static_cast<std::int32_t>(viewport_.sprite_step());
        zoom_step_ = std::min<std::int32_t>(zoom_step_ + 1, viewport_.zoom_cap);
        // The last step is the whole galaxy, also where it lies between the original's scales (sizes of the Remake).
        const std::uint16_t to = zoom_step_ >= viewport_.zoom_cap ? viewport_.whole_scale
                                                                  : zoom_step_scale(zoom_step_, viewport_.whole_scale);
        *zoom_ = zoomed_back(*zoom_, to, viewport_.whole_scale, zoom_step_ - before);
        look();
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: zoomed out to scale {}", viewport_.scale);
    }
    return Transition::stay();
}

void GalaxyMapScreen::canvas_changed() {
    map_layout_ = MapLayout::for_canvas({canvas_width(), canvas_height()});
    wide_frame_.reset();
    look_at_bar();
    if (!visit_) {
        look();
        return;
    }
    // A look at a star is over at once; a star that the new window does not show gives the whole galaxy (#1920).
    const std::size_t star = visit_->star();
    const bool whole = visit_whole_;
    look();
    visit_whole_ = whole || !in_window(star);
    if (visit_whole_) {
        *camera_ = {};
        look();
    }
}

// Whether the star lies inside the map window as it is shown now.
bool GalaxyMapScreen::in_window(std::size_t star) const {
    const render::ClipRect a = map_layout_.area();
    const sim::StarSight& s = view_.stars[star];
    const render::Point at = viewport_.to_screen(s.x, s.y);
    return at.x > a.x1 && at.x < a.x2 && at.y > a.y1 && at.y < a.y2;
}

void GalaxyMapScreen::set_bar_buttons(BarButtons buttons) {
    bar_buttons_ = std::move(buttons);
    mend_frame();
    look_at_bar();
}

void GalaxyMapScreen::look_at_bar() {
    // A frame without the pictures the bar is made of keeps the original's buttons.
    const bool drawable = !art_ || !art_->frame || bar_parts_ != nullptr;
    const bool now = drawable && bar_buttons_.shown && bar_buttons_.codex && design_handler_ &&
                     long_bar_fits({map_layout_.width, map_layout_.height}) && bar_buttons_.shown();
    if (now != map_layout_.long_bar) {
        map_layout_.long_bar = now;
        wide_frame_.reset();
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: {} buttons in the bar at {}x{}", now ? kLongBar : kPaintedBar,
                           map_layout_.width, map_layout_.height);
    }
}

std::optional<BarButton> GalaxyMapScreen::bar_button_at(render::Point at) const noexcept {
    for (const BarButton b : kBarButtons) {
        if (map_layout_.bar_button(b).contains(at)) {
            return b;
        }
    }
    return std::nullopt;
}

// How many columns each word of the original's bar has moved right in a widened picture; `held`: the button that is
// down in it, whose word stands lower.
std::array<std::int32_t, kPaintedBar> bar_word_moves(const MapLayout& layout, std::optional<std::size_t> held) {
    constexpr std::int32_t kWordMiddle = 446, kSunk = 7;
    std::array<std::int32_t, kPaintedBar> out{};
    for (std::size_t k = 0; k < kPaintedBar; ++k) {
        const std::int32_t row = kWordMiddle + (held == k ? kSunk : 0);
        const BarSpan plate = painted_span(k, kWordMiddle);
        const std::int32_t middle = (plate.from + plate.to) / 2;
        const std::vector<std::int32_t> columns = layout.columns(row, held);
        const auto now = std::ranges::find(columns, middle);
        out.at(k) = static_cast<std::int32_t>(now - columns.begin()) - middle;
    }
    return out;
}

// The frame picture and the pressed buttons at the size of the canvas.
void GalaxyMapScreen::make_frame() {
    const bool long_one = map_layout_.long_bar && bar_parts_;
    // With the original's six buttons our words are written after widening: the columns that widen a plate lie beside
    // the painted words, which are narrower than some of ours.
    const bool words = !long_one && plates_ != nullptr;
    const GalaxyMapArt& art = words ? *plates_ : *art_;
    wide_frame_ = long_one ? make_wide_frame(*art.frame, map_layout_, bar_parts_->bar(map_layout_.width))
                           : make_wide_frame(*art.frame, map_layout_);
    if (words) {
        render::Framebuffer8& pixels = wide_frame_->pixels;
        const std::int32_t lower = map_layout_.extra_rows();
        write_bar_words(
            [&pixels, lower](std::int32_t x, std::int32_t y) -> std::uint8_t* {
                return x >= 0 && x < pixels.size().w ? &pixels.row(y + lower)[static_cast<std::size_t>(x)] : nullptr;
            },
            std::nullopt, bar_word_moves(map_layout_, std::nullopt));
    }
    const auto held = [this](std::size_t place) {
        return make_bar_part(bar_parts_->bar(map_layout_.width, place), map_layout_, place >= kBarSide);
    };
    constexpr std::array<std::optional<std::size_t>, kMapButtons> kInBar{std::nullopt, std::nullopt, 0, 1, 2,
                                                                         std::nullopt, std::nullopt, 3, 4, 5};
    for (std::size_t k = 0; k < kMapButtons; ++k) {
        if (long_one && kInBar[k]) {
            wide_pressed_[k] = held(long_bar_place(*kInBar[k]));
        } else if (art.pressed[k]) {
            wide_pressed_[k] =
                make_wide_part(*art.pressed[k], map_layout_, kMapButtonPictureAt[k], kMapButtonFields[k]);
            if (words && kInBar[k]) {
                write_bar_words(dots_of(wide_pressed_[k], {0, -map_layout_.extra_rows()}), kInBar[k],
                                bar_word_moves(map_layout_, kInBar[k]));
            }
        }
    }
    for (std::size_t k = 0; long_one && k < kBarButtons.size(); ++k) {
        bar_pressed_[k] = held(long_bar_place(kBarButtons[k]));
    }
}

bool GalaxyMapScreen::ends_turn_at(render::Point at) const {
    return map_layout_.place(kTurnButton).contains(at);
}

// The Remake camera: drag, wheel and arrow keys; true when the event was taken.
bool GalaxyMapScreen::navigate(const InputEvent& event) {
    if (camera_ == nullptr || visiting()) {
        return false;
    }
    const bool free_ground = event.type == InputEvent::Type::mouse_down && !star_at(event.pos) && !icon_at(event.pos);
    if (seamless()) {
        return navigate_fine(event, free_ground);
    }
    if (!navigator_.handle(event, *camera_, extent(), map_layout_, free_ground)) {
        return false;
    }
    look();
    return true;
}

// The same with the seamless zoom. Whole notches glide; the small steps of a touch pad are a movement already.
bool GalaxyMapScreen::navigate_fine(const InputEvent& event, bool free_ground) {
    const MapNavigator::Wish wish = navigator_.read(event, map_layout_, free_ground);
    if (!wish.taken) {
        return false;
    }
    if (wish.wheel != 0) {
        const bool at_once = std::abs(wish.wheel) < kWheelParts || access_look().calm;
        // The star under the pointer keeps exactly its place; without one the middle of the pointer's pixel does.
        FinePoint at{event.pos.x + 0.5, event.pos.y + 0.5};
        if (const auto star = star_at(event.pos)) {
            at = viewport_.to_screen_exactly(view_.stars[*star].x, view_.stars[*star].y);
        }
        glide_.zoom(std::pow(kWheelFactor, -static_cast<double>(wish.wheel) / kWheelParts), at, at_once, extent(),
                    map_layout_);
        OPENMOO2_LOG_TRACE("ui", "map: wheel {}/120, scale {:.2f} to {:.2f}", wish.wheel, glide_.shown().scale,
                           glide_.goal().scale);
    }
    if (!(wish.by == render::Point{})) {
        navigator_.note_drag(glide_.pan(wish.by, extent(), map_layout_));
    }
    follow_glide();
    return true;
}

// Scrolls one step; the camera keeps itself inside the galaxy.
bool GalaxyMapScreen::scroll_edge(render::Point direction) {
    if (camera_ == nullptr || navigator_.dragging() || disabled_by_box() || box_above() || visiting()) {
        return false;
    }
    if (seamless()) {
        const bool moved = glide_.pan({direction.x * kMapEdgeStep, direction.y * kMapEdgeStep}, extent(), map_layout_);
        follow_glide();
        return moved;
    }
    const MapCamera before = *camera_;
    *camera_ = scrolled(*camera_, extent(), map_layout_, {direction.x * kMapEdgeStep, direction.y * kMapEdgeStep});
    look();
    return !(*camera_ == before);
}

// Opens the system window of a star through the app's handler.
Transition GalaxyMapScreen::open_star(std::size_t star) {
    if (!star_handler_ || star >= view_.stars.size()) {
        return Transition::stay();
    }
    last_star_ = star;
    if (light_ != nullptr) {
        *light_ = star;  // also for a click: the light begins where the player looked last
    }
    rest_glide();
    OPENMOO2_LOG_DEBUG("ui", "galaxy map: star {} opens", star);
    return star_handler_(star, viewport_.to_screen(view_.stars[star].x, view_.stars[star].y));
}

namespace {

constexpr double kStarLight = 2;  // LitPart::strong of stars and fleets on the black map

// How far a point lies that way: 0 when it is not ahead. Half a turn counts, but what lies in the quarter straight
// ahead comes first: so every star and every fleet beside one can be reached (tried with scattered maps, tests/ui).
std::int64_t way_to(render::Point from, render::Point to, MarkStep step) noexcept {
    const std::int64_t dx = to.x - from.x;
    const std::int64_t dy = to.y - from.y;
    const std::int64_t ahead = step == MarkStep::left    ? -dx
                               : step == MarkStep::right ? dx
                               : step == MarkStep::up    ? -dy
                                                         : dy;
    const std::int64_t across = std::abs(step == MarkStep::left || step == MarkStep::right ? dy : dx);
    if (ahead <= 0) {
        return 0;
    }
    constexpr std::int64_t kAside = std::int64_t{1} << 40;
    return dx * dx + dy * dy + (across > ahead ? kAside : 0);
}

}  // namespace

// Which view the map shows, with which pictures, on which canvas, from where.
GalaxyMapScreen::SpotsOf GalaxyMapScreen::picture_of_map() const noexcept {
    const auto& fine = viewport_.fine;
    return {.view = view_number_,
            .art = art_.get(),
            .canvas = {canvas_width(), canvas_height()},
            .look = {fine ? fine->scale : static_cast<double>(viewport_.scale),
                     fine ? fine->corner.x : static_cast<double>(viewport_.x),
                     fine ? fine->corner.y : static_cast<double>(viewport_.y), fine ? 1.0 : 0.0}};
}

const std::vector<GalaxyMapScreen::Spot>& GalaxyMapScreen::spots() const {
    find_spots();
    return spots_;
}

const std::vector<GalaxyMapScreen::Spot>& GalaxyMapScreen::star_spots() const {
    find_spots();
    return star_spots_;
}

// Where a click meets each star and each fleet: its middle, else the free point nearest to it. What is covered whole
// the mouse cannot choose either.
void GalaxyMapScreen::find_spots() const {
    const SpotsOf now = picture_of_map();
    if (spots_of_ == now) {
        return;
    }
    spots_of_ = now;
    spots_.clear();
    star_spots_.clear();
    struct Star {
        render::Point at{};
        std::int32_t reach = 0;
    };
    std::vector<Star> stars;
    for (std::size_t i = 0; i < view_.stars.size(); ++i) {
        stars.push_back({viewport_.to_screen(view_.stars[i].x, view_.stars[i].y), star_reach(viewport_, view_, i)});
    }
    std::vector<std::optional<render::Rect>> icons;
    for (const sim::FleetSight& f : view_.fleets) {
        const auto place = art_ ? fleet_icon_place(*art_, view_, viewport_, f) : std::nullopt;
        icons.push_back(place ? std::optional{place->box} : std::nullopt);
    }
    // As star_at and icon_at: the first of the table wins.
    const auto star_of = [&stars](render::Point p) {
        return static_cast<std::size_t>(std::ranges::find_if(stars,
                                                             [p](const Star& s) {
                                                                 const std::int32_t dx = s.at.x - p.x;
                                                                 const std::int32_t dy = s.at.y - p.y;
                                                                 return dx * dx + dy * dy <= s.reach * s.reach;
                                                             }) -
                                        stars.begin());
    };
    // Of the first `count` icons those that touch `field`, their borders included: no other can cover a point of it.
    // So a covered icon, whose every point is tried, asks its few neighbours and not all icons of the galaxy (#1956).
    const auto touching = [&](const render::Rect& field, std::size_t count) {
        std::vector<render::Rect> out;
        for (std::size_t k = 0; k < count; ++k) {
            if (const auto& o = icons[k]; o && o->x <= field.x + field.w && field.x <= o->x + o->w &&
                                          o->y <= field.y + field.h && field.y <= o->y + o->h) {
                out.push_back(*o);
            }
        }
        return out;
    };
    spot_compares_ = 0;
    const auto uncovered = [this](const std::vector<render::Rect>& above, render::Point p) {
        return std::ranges::none_of(above, [this, p](const render::Rect& o) {
            ++spot_compares_;
            return on_icon(o, p);
        });
    };
    const auto nearest_free = [](render::Point middle, std::int32_t reach,
                                 const auto& is) -> std::optional<render::Point> {
        for (std::int32_t r = 0; r <= reach; ++r) {
            for (std::int32_t y = -r; y <= r; ++y) {
                for (std::int32_t x = -r; x <= r; x += std::abs(y) == r ? 1 : 2 * r) {
                    if (const render::Point p{middle.x + x, middle.y + y}; is(p)) {
                        return p;
                    }
                }
            }
        }
        return std::nullopt;
    };
    const render::ClipRect a = map_layout_.area();
    const render::Rect window{a.x1, a.y1, a.x2 - a.x1 + 1, a.y2 - a.y1 + 1};
    const auto add = [&window](std::vector<Spot>& to, std::int64_t name, const std::optional<render::Point>& at,
                               const render::Rect& lit) {
        if (at) {
            to.push_back(
                {.name = name, .at = *at, .lit = render::intersect(lit, window), .seen = window.contains(*at)});
        }
    };
    constexpr std::int32_t kLeast = 9;  // the light goes at least so far from the middle of a star
    for (std::size_t i = 0; i < stars.size(); ++i) {
        const Star& s = stars[i];
        const std::int32_t half = std::max(kLeast, s.reach + 2);
        const render::Rect lit{s.at.x - half, s.at.y - half, 2 * half + 1, 2 * half + 1};
        const auto alone = nearest_free(s.at, s.reach, [&](render::Point p) { return star_of(p) == i; });
        const std::vector<render::Rect> above =
            touching({s.at.x - s.reach, s.at.y - s.reach, 2 * s.reach, 2 * s.reach}, icons.size());
        add(star_spots_, static_cast<std::int64_t>(i), alone, lit);
        add(spots_, static_cast<std::int64_t>(i),
            alone ? nearest_free(s.at, s.reach, [&](render::Point p) { return star_of(p) == i && uncovered(above, p); })
                  : std::nullopt,
            lit);
    }
    for (std::size_t i = 0; i < icons.size(); ++i) {
        if (!icons[i]) {
            continue;
        }
        const render::Rect& box = *icons[i];
        const std::vector<render::Rect> above = touching(box, i);  // the first of the list is drawn on top
        const auto& members = view_.fleets[i].members;
        constexpr std::int64_t kNoShips = 1'000'000;  // told by its place in the list then
        add(spots_, members.empty() ? kNoShips + static_cast<std::int64_t>(i) : kFleetSpot + members.front(),
            nearest_free({box.x + box.w / 2, box.y + box.h / 2}, std::max(box.w, box.h) / 2,
                         [&](render::Point p) { return on_icon(box, p) && uncovered(above, p); }),
            {box.x - 3, box.y - 3, box.w + 6, box.h + 6});
    }
}

// The star of a place of the map: the star itself or the one a fleet stands at.
std::optional<std::size_t> GalaxyMapScreen::spot_star(std::int64_t name) const {
    if (name >= 0 && name < static_cast<std::int64_t>(view_.stars.size())) {
        return static_cast<std::size_t>(name);
    }
    for (const sim::FleetSight& f : view_.fleets) {
        if (!f.members.empty() && kFleetSpot + f.members.front() == name && f.star < view_.stars.size() &&
            f.spot != sim::FleetSpot::in_transit) {
            return f.star;
        }
    }
    return std::nullopt;
}

void GalaxyMapScreen::bring_near(render::Point at) {
    constexpr std::int32_t kMargin = 48;
    const render::ClipRect a = map_layout_.area();
    const auto wanted = [](std::int32_t p, std::int32_t low, std::int32_t high) {
        return p < low + kMargin ? p - low - kMargin : p > high - kMargin ? p - high + kMargin : 0;
    };
    const render::Point by{wanted(at.x, a.x1, a.x2), wanted(at.y, a.y1, a.y2)};
    if (camera_ == nullptr || by == render::Point{} || visiting()) {
        return;
    }
    if (seamless()) {
        glide_.pan(by, extent(), map_layout_);
        follow_glide();
        return;
    }
    *camera_ = scrolled(*camera_, extent(), map_layout_, by);
    look();
}

// Of its window, not of the galaxy.
render::Point GalaxyMapScreen::middle_of_map() const noexcept {
    const render::ClipRect a = map_layout_.area();
    return {(a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2};
}

std::optional<std::int64_t> GalaxyMapScreen::walk(std::int64_t from, MarkStep step, bool stars_only,
                                                  const std::function<bool(const Spot&)>& free) {
    const std::vector<Spot>& all = stars_only ? star_spots() : spots();
    const auto start = std::ranges::find(all, from, &Spot::name);
    if (start == all.end() && from != kNoSpot) {
        return std::nullopt;
    }
    const render::Point begin = start == all.end() ? middle_of_map() : start->at;
    std::int64_t least = 0;
    std::optional<Spot> to;
    for (const Spot& s : all) {
        const std::int64_t way = way_to(begin, s.at, step);
        if (way > 0 && (!to || way < least) && (!free || free(s))) {
            least = way;
            to = s;
        }
    }
    if (!to) {
        return std::nullopt;
    }
    bring_near(to->at);
    OPENMOO2_LOG_DEBUG("ui", "galaxy map: the light goes from {} to {}", from, to->name);
    return to->name;
}

bool GalaxyMapScreen::walk_mark(MarkStep step) {
    const auto now = marked_name();
    if (!now || (*now != kNoSpot && std::ranges::find(spots(), *now, &Spot::name) == spots().end())) {
        return false;  // another area
    }
    // Out of sight still when the map may not move now: the light stays.
    if (const auto to = walk(*now, step, false); to && mark_fields().named(*to)) {
        set_marked(0, *to);
        if (light_ != nullptr) {
            if (const auto star = spot_star(*to)) {
                *light_ = star;
            }
        }
    }
    return true;
}

// Compare the finished pictures once per layout. In particular the middle of a wide button is made anew, and
// DESIGN and CODEX combine ends from different buttons. TURN has a picture of its own over the frame.
void GalaxyMapScreen::make_faces() {
    faces_ = {};
    faces_of_ = map_layout_;
    render::Framebuffer8 original;
    if (!wide_frame_) {
        original.resize(kScreenSize);
        render::draw_sprite(original, *art_->frame, {}, nullptr);
    }
    const auto& frame = wide_frame_ ? wide_frame_->pixels : original;
    for (std::size_t k = 0; k < kMapButtons; ++k) {
        if (!art_->pressed[k]) {
            continue;
        }
        const auto& pressed = wide_frame_ ? wide_pressed_[k] : *art_->pressed[k];
        const render::Point at = wide_frame_ ? render::Point{} : kMapButtonPictureAt[k];
        const render::Rect field = kMapButtonFields[k];
        const auto found = std::ranges::find(kBarPictures, k);
        if (found != kBarPictures.end()) {
            const auto n = static_cast<std::size_t>(found - kBarPictures.begin());
            const auto bounds = map_layout_.bar_shape(map_layout_.long_bar ? long_bar_place(n) : n);
            faces_[k] = bounds.moving_face(frame, pressed, at);
        } else if (field == kTurnButton && art_->turn_button) {
            // Use the ordinary plate even when a different word is written on it during a run of turns.
            const auto place = map_layout_.place(field);
            render::Framebuffer8 turn({place.w, place.h});
            render::draw_sprite(turn, *art_->turn_button, {}, nullptr);
            const MapLayout::BarShape bounds{{0, 0, place.w, place.h}};
            faces_[k] = bounds.moving_face(turn, *art_->pressed[k], {});
            faces_[k].area = place;
        } else if (field == kGameButton) {
            const MapLayout::BarShape bounds{map_layout_.place(kGameLight)};
            faces_[k] = bounds.moving_face(frame, pressed, at, true);
        }
    }
    for (std::size_t k = 0; map_layout_.long_bar && k < kBarButtons.size(); ++k) {
        const auto bounds = map_layout_.bar_shape(long_bar_place(kBarButtons[k]));
        faces_[kMapButtons + k] = bounds.moving_face(frame, bar_pressed_[k], {});
    }
}

MarkFields GalaxyMapScreen::mark_fields() const {
    MarkFields out;
    // The light follows the moving face. A missing picture must never turn it into a rectangle over the frame.
    const auto plate = [&](std::size_t k) {
        const auto& shape = faces_.at(k);
        if (faces_of_ == map_layout_) {
            out.parts.push_back({.place = out.places.size(),
                                 .area = shape.plate ? shape.area : render::Rect{},
                                 .keeps = shape.plate,
                                 .keeps_at = {shape.area.x, shape.area.y},
                                 .only = true,
                                 .plate = true});
        }
        out.add_button(k < kMapButtons ? map_layout_.place(kMapButtonFields.at(k))
                                       : map_layout_.bar_button(kBarButtons.at(k - kMapButtons)));
    };
    if (game_handler_) {
        out.begin_area();
        plate(0);
    }
    // The stars and fleets in sight; the others are reached with the arrows, which move the map along.
    const render::Point middle = middle_of_map();
    const std::size_t begin = out.places.size();
    std::array<std::optional<std::size_t>, 3> first{};  // the last star, the home star, the nearest to the middle
    std::int64_t least = 0;
    for (const Spot& s : spots()) {
        if (!s.seen) {
            continue;
        }
        const std::size_t at = out.places.size();
        out.parts.push_back({.place = at, .area = s.lit, .strong = kStarLight});
        out.add({s.at.x - 1, s.at.y - 1, 3, 3}, s.name);
        const auto is = [&s](const std::optional<std::size_t>& star) {
            return star && static_cast<std::int64_t>(*star) == s.name;
        };
        first[0] = light_ != nullptr && is(*light_) ? std::optional{at} : first[0];
        first[1] = is(home_) ? std::optional{at} : first[1];
        const std::int64_t dx = s.at.x - middle.x;
        const std::int64_t dy = s.at.y - middle.y;
        if (!first[2] || dx * dx + dy * dy < least) {
            least = dx * dx + dy * dy;
            first[2] = at;
        }
    }
    if (out.places.size() == begin) {  // nothing in sight: Enter does nothing here, the arrows find a star
        out.add({middle.x - 6, middle.y - 6, 13, 13}, kNoSpot);
        first[2] = begin;
    }
    const std::size_t on = first[0] ? *first[0] : first[1] ? *first[1] : *first[2];
    out.areas.push_back({.begin = begin, .first = on});
    out.first = on;
    std::optional<std::size_t> numbers;
    for (std::size_t k = 0; k < kValueBoxes.size(); ++k) {
        const bool research = static_cast<ValueBox>(k) == ValueBox::research;
        if (research ? static_cast<bool>(research_handler_) : static_cast<bool>(value_box_handler_)) {
            if (!numbers) {
                numbers = out.places.size();
                out.begin_area();
            }
            out.add_button(map_layout_.place(kValueBoxes[k]));
        }
    }
    if (colonies_handler_ || planets_handler_ || fleets_handler_ || leaders_handler_ || diplomacy_handler_ ||
        info_handler_) {
        out.begin_area();
        if (camera_ != nullptr) {
            out.areas.back().up = map_layout_.place(kZoomInButton);
            out.areas.back().down = map_layout_.place(kZoomOutButton);
        }
        const auto painted = [&](std::size_t k, bool works) {
            if (works) {
                plate(kBarPictures.at(k));
            }
        };
        painted(0, static_cast<bool>(colonies_handler_));
        painted(1, static_cast<bool>(planets_handler_));
        painted(2, static_cast<bool>(fleets_handler_));
        if (map_layout_.long_bar) {
            plate(kMapButtons);
        }
        painted(3, static_cast<bool>(leaders_handler_));
        painted(4, static_cast<bool>(diplomacy_handler_));
        painted(5, static_cast<bool>(info_handler_));
        if (map_layout_.long_bar) {
            plate(kMapButtons + 1);
        }
    }
    if (turn_handler_) {
        out.begin_area();
        plate(1);
    }
    return out;
}

// The buttons and value boxes that react on release.
std::vector<HeldButton> GalaxyMapScreen::held_buttons() const {
    const bool zooms = camera_ != nullptr || zoom_ != nullptr;
    const std::array<bool, kMapButtons> works{static_cast<bool>(game_handler_),
                                              static_cast<bool>(turn_handler_),
                                              static_cast<bool>(colonies_handler_),
                                              static_cast<bool>(planets_handler_),
                                              static_cast<bool>(fleets_handler_),
                                              zooms,
                                              zooms,
                                              static_cast<bool>(leaders_handler_),
                                              static_cast<bool>(diplomacy_handler_),
                                              static_cast<bool>(info_handler_)};
    std::vector<HeldButton> out;
    for (std::size_t k = 0; k < kMapButtons; ++k) {
        if (works[k]) {
            const render::Rect field = map_layout_.place(kMapButtonFields[k]);
            if (run_handler_ && kMapButtonFields[k] == kTurnButton) {
                out.push_back({field, art_->run_down.get(), {field.x, field.y}});
                continue;
            }
            if (wide_frame_) {
                out.push_back({field, &wide_pressed_[k], {0, 0}});
            } else {
                out.push_back({field, art_ ? art_->pressed[k].get() : nullptr, kMapButtonPictureAt[k]});
            }
        }
    }
    for (std::size_t k = 0; map_layout_.long_bar && k < kBarButtons.size(); ++k) {
        out.push_back({map_layout_.bar_button(kBarButtons[k]), wide_frame_ ? &bar_pressed_[k] : nullptr, {0, 0}});
    }
    for (std::size_t k = 0; k < kValueBoxes.size(); ++k) {
        const bool research = static_cast<ValueBox>(k) == ValueBox::research;
        if (research ? static_cast<bool>(research_handler_) : static_cast<bool>(value_box_handler_)) {
            out.push_back({map_layout_.place(kValueBoxes[k])});
        }
    }
    return out;
}

// The buttons, the value boxes and the map itself; the frame between them has none.
bool GalaxyMapScreen::has_field_at(render::Point at) const {
    const render::ClipRect a = map_layout_.area();
    return (at.x >= a.x1 && at.x <= a.x2 && at.y >= a.y1 && at.y <= a.y2) || button_field_at(at);
}

// The sounds of the original's fields, read from its running program (docs/re/game-audio.md): GAME and the value boxes
// sound like plain fields, the other buttons like buttons; on the map itself only a star or a fleet sounds.
ClickSound GalaxyMapScreen::click_sound(render::Point at) const {
    const auto on = [&](render::Rect field) { return map_layout_.place(field).contains(at); };
    if (on(kGameButton) || std::ranges::any_of(kValueBoxes, on)) {
        return ClickSound::field;
    }
    if (std::ranges::any_of(kMapButtonFields, on) || bar_button_at(at)) {
        return ClickSound::button;
    }
    const render::ClipRect map = map_layout_.area();
    const bool on_map = at.x >= map.x1 && at.x <= map.x2 && at.y >= map.y1 && at.y <= map.y2;
    return on_map && (icon_at(at) || star_at(at)) ? ClickSound::field : ClickSound::none;
}

// 'T' or the TURN button.
bool GalaxyMapScreen::ends_turn(const InputEvent& event) const {
    if (event.type == InputEvent::Type::key_down) {
        return original_keys_ && event.key == Key::character && event.character == 't';
    }
    return event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left &&
           map_layout_.place(kTurnButton).contains(event.pos);
}

// How the box above the map lets this event pass to the map (see MapBox).
BoxPass GalaxyMapScreen::pass_for(const InputEvent& event) {
    if (zoom_request(event) != 0) {
        return BoxPass::aside;
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::function && event.number <= 2) {
        // The panel is closed before the key comes to the map: next_fleet() cannot see whose fleet it was.
        const auto shown = std::ranges::find(view_.fleets, true, &sim::FleetSight::selected);
        walk_owner_ = shown != view_.fleets.end() ? std::optional<sim::PlayerId>{shown->owner} : std::nullopt;
    }
    if (event.type == InputEvent::Type::key_down) {
        const bool own = event.character == 'g' || (event.character == 'd' && design_handler_);
        const bool letter = event.key == Key::character && (own || original_keys_);
        const bool function = event.key == Key::function && original_keys_;
        if (letter) {
            return event.character == 't' ? BoxPass::close : BoxPass::hide;
        }
        if (!function) {
            return BoxPass::none;
        }
        // Seen in the original with both boxes: only the next star or fleet takes the place of the box. The notices of
        // F4, F10 and the switches (Alt) stand over it, after the distances (F9) it is back, F3, F7 and F8 do nothing.
        const bool next = event.number == 1 || event.number == 2 || event.number == 5 || event.number == 6;
        return event.alt || (!next && event.number != 9) ? BoxPass::keep : next ? BoxPass::close : BoxPass::hide;
    }
    if (event.type != InputEvent::Type::mouse_down || event.button == MouseButton::middle) {
        return BoxPass::none;
    }
    const auto hit = [&](const render::Rect& r) { return map_layout_.place(r).contains(event.pos); };
    for (std::size_t k = 0; k < kValueBoxes.size(); ++k) {
        if (hit(kValueBoxes[k])) {
            const bool tax = static_cast<ValueBox>(k) == ValueBox::money && event.button == MouseButton::left;
            return tax ? BoxPass::close : BoxPass::hide;
        }
    }
    if (bar_button_at(event.pos)) {
        return BoxPass::hide;  // also a right click, which explains the button
    }
    if (event.button != MouseButton::left) {
        // Classic: it moves the zoomed view, and the box stays where it is.
        const render::ClipRect a = map_layout_.area();
        const bool on_map = event.pos.x >= a.x1 && event.pos.x <= a.x2 && event.pos.y >= a.y1 && event.pos.y <= a.y2;
        return zoom_ != nullptr && on_map ? BoxPass::aside : BoxPass::none;
    }
    if (hit(kTurnButton)) {
        return BoxPass::close;
    }
    for (const render::Rect& button :
         {kGameButton, kColoniesButton, kPlanetsButton, kFleetsButton, kLeadersButton, kRacesButton, kInfoButton}) {
        if (hit(button)) {
            return BoxPass::hide;
        }
    }
    return icon_at(event.pos) || star_at(event.pos) ? BoxPass::close : BoxPass::none;
}

// F1 / F2: the panel of the previous or next fleet of the same empire.
Transition GalaxyMapScreen::next_fleet(bool forward) {
    // The original walks its list of fleets, which is in the order of their first ships, not the list of icons. With
    // the panel of another empire's fleet open it stays with that empire.
    const sim::PlayerId owner = std::exchange(walk_owner_, std::nullopt).value_or(view_.viewer);
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < view_.fleets.size(); ++i) {
        if (!view_.fleets[i].members.empty()) {
            order.push_back(i);
        }
    }
    const auto lowest = [this](std::size_t i) { return view_.fleets[i].members.front(); };
    std::ranges::sort(order, {}, lowest);
    const std::size_t count = order.size();
    std::size_t at = 0;
    if (const auto last = last_fleet_ship_ ? sim::fleet_of_ship(view_, *last_fleet_ship_) : std::nullopt) {
        at = static_cast<std::size_t>(std::ranges::find(order, *last) - order.begin());
    }
    for (std::size_t n = 0; n < count; ++n) {
        at = forward ? (at + 1) % count : (at + count - 1) % count;
        if (view_.fleets[order[at]].owner == owner) {
            return open_fleet(order[at]);
        }
    }
    return Transition::stay();
}

// F5 / F6: the previous or next own star.
Transition GalaxyMapScreen::next_own_star(bool forward) {
    const std::size_t count = view_.stars.size();
    std::size_t at = last_star_ && *last_star_ < count ? *last_star_ : 0;
    for (std::size_t n = 0; n < count; ++n) {
        at = forward ? (at + 1) % count : (at + count - 1) % count;
        if (original_keys_->own_star && original_keys_->own_star(at)) {
            return open_star(at);
        }
    }
    return Transition::stay();
}

// The original's function and letter keys.
Transition GalaxyMapScreen::original_key(const InputEvent& event) {
    const auto open = [](const std::function<Transition()>& handler) {
        return handler ? handler() : Transition::stay();
    };
    if (event.key == Key::function) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: key F{} (alt {})", event.number, event.alt);
        relocating_ = false;  // as in the original every function key ends it, only the pointer stays
        if (event.alt) {
            return original_keys_->with_alt ? original_keys_->with_alt(event.number) : Transition::stay();
        }
        switch (event.number) {
            case 1:
                return next_fleet(false);  // F1 goes down the list, F2 up
            case 2:
                return next_fleet(true);
            case 4:
                if (original_keys_->relocation_count && original_keys_->relocation_count() > 1) {
                    relocating_ = true;
                    relocate_pointer_ = true;
                    return Transition::stay();
                }
                return open(original_keys_->relocations);
            case 5:
                return next_own_star(false);  // the original's F5 goes down the star table, F6 up
            case 6:
                return next_own_star(true);
            case 9:
                return original_keys_->distance
                           ? Transition::push(std::make_unique<MapDistanceScreen>(*this, original_keys_->distance))
                           : Transition::stay();
            case 10:
                return open(original_keys_->save);
            default:
                return Transition::stay();
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "galaxy map: key '{}'", event.character);
    switch (event.character) {
        case 'c':
            return open(colonies_handler_);
        case 'p':
            return open(planets_handler_);
        case 'f':
            return open(fleets_handler_);
        case 'l':
            return open(leaders_handler_);
        case 'r':
            return open(diplomacy_handler_);
        case 'i':
            return open(info_handler_);
        case 't':
            return open(turn_handler_);
        default:
            return Transition::stay();
    }
}

// Zoom first, then everything else; notes what another screen forgets.
Transition GalaxyMapScreen::handle(const InputEvent& event) {
    if (event.type != InputEvent::Type::key_down) {
        pointer_ = event.pos;
    }
    const int zoom_direction = zoom_request(event);
    if (zoom_direction != 0 && (camera_ != nullptr || zoom_ != nullptr)) {
        return zoom(zoom_direction);
    }
    Transition t = respond(event);
    if (t.next && t.next->opaque()) {
        relocate_pointer_ = false;
    }
    if (t.next) {
        zoom_step_ = static_cast<std::int32_t>(viewport_.sprite_step());  // forgotten when another screen opens
    }
    return t;
}

// Keys, value boxes, the right button, the frame's buttons and clicks into the map.
Transition GalaxyMapScreen::respond(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map closes: escape");
        if (!game_handler_) {
            return Transition::pop();
        }
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: escape, game menu {}", escape_opens_game_);
        return escape_opens_game_ ? game_handler_() : Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::character && event.character == 'g' &&
        game_handler_) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: key 'g': game menu");
        return game_handler_();
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::character && event.character == 'd' &&
        design_handler_) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: key 'd': ship design");
        return design_handler_();
    }
    if (event.type == InputEvent::Type::key_down && original_keys_ &&
        (event.key == Key::character || event.key == Key::function)) {
        return original_key(event);
    }
    const bool left_click = event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left;
    if (left_click && event.by_mark && marked_name() == kNoSpot) {
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) {
        relocating_ = false;
    }
    if (const auto extra = event.type == InputEvent::Type::mouse_down ? bar_button_at(event.pos) : std::nullopt) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: {} button, mouse button {}",
                           *extra == BarButton::design ? "DESIGN" : "CODEX", static_cast<int>(event.button));
        if (event.button == MouseButton::right) {
            return bar_buttons_.explain ? bar_buttons_.explain(*extra) : Transition::stay();
        }
        if (left_click) {
            return *extra == BarButton::design ? design_handler_() : bar_buttons_.codex();
        }
        return Transition::stay();
    }
    if (value_box_handler_ && left_click) {
        for (std::size_t k = 0; k < kValueBoxes.size(); ++k) {
            const auto box = static_cast<ValueBox>(k);
            if (box != ValueBox::research && map_layout_.place(kValueBoxes[k]).contains(event.pos)) {
                OPENMOO2_LOG_DEBUG("ui", "galaxy map: value box {} clicked", static_cast<int>(box));
                return value_box_handler_(box);
            }
        }
    }
    if (zoom_ != nullptr && event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) {
        const render::ClipRect a = map_layout_.area();
        if (event.pos.x >= a.x1 && event.pos.x <= a.x2 && event.pos.y >= a.y1 && event.pos.y <= a.y2) {
            *zoom_ = recentred(*zoom_, event.pos, extent());
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: right click at {},{} recentres the zoomed view", event.pos.x,
                               event.pos.y);
            look();
        }
        return Transition::stay();
    }
    if (!left_click) {
        navigate(event);
        return Transition::stay();
    }
    {
        const render::Point p = event.pos;
        const auto hit = [&](render::Rect button) { return map_layout_.place(button).contains(p); };
        if (game_handler_ && hit(kGameButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: GAME button");
            return game_handler_();
        }
        if (colonies_handler_ && hit(kColoniesButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: COLONIES button");
            return colonies_handler_();
        }
        if (hit(kResearchReadout)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: research readout");
            return research_handler_ ? research_handler_() : Transition::stay();
        }
        if (turn_handler_ && hit(kTurnButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: TURN button, shows RUN {}", shows_run());
            return run_handler_ ? run_handler_() : turn_handler_();
        }
        if (planets_handler_ && hit(kPlanetsButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: PLANETS button");
            return planets_handler_();
        }
        if (leaders_handler_ && hit(kLeadersButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: LEADERS button");
            return leaders_handler_();
        }
        if (diplomacy_handler_ && hit(kRacesButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: RACES button");
            return diplomacy_handler_();
        }
        if (info_handler_ && hit(kInfoButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: INFO button");
            return info_handler_();
        }
        if (fleets_handler_ && hit(kFleetsButton)) {
            OPENMOO2_LOG_DEBUG("ui", "galaxy map: FLEETS button");
            return fleets_handler_();
        }
        const render::ClipRect area = map_layout_.area();
        if (p.x >= area.x1 && p.x <= area.x2 && p.y >= area.y1 && p.y <= area.y2) {
            // A debugging aid, not the original's star picking.
            const render::Point g = viewport_.to_galaxy(p);
            OPENMOO2_LOG_INFO("ui", "galaxy map: click at screen {},{} = galaxy {},{}", p.x, p.y, g.x, g.y);
            if (fleet_handler_) {
                if (const auto icon = icon_at(p)) {
                    const sim::FleetSight& f = view_.fleets[*icon];
                    last_fleet_ship_ = f.members.empty() ? std::nullopt : std::optional{f.members.front()};
                    OPENMOO2_LOG_DEBUG("ui", "galaxy map: fleet icon {} of empire {} clicked, {} ships at star {}",
                                       *icon, f.owner, f.members.size(), f.star);
                    rest_glide();
                    return fleet_handler_(*this, *icon, panel_anchor(*icon));
                }
            }
            if (icon_hit_ && icon_hit_(p)) {
                return Transition::stay();  // the icon wins over the star below it
            }
            if (const auto star = star_at(p); star && star_handler_) {
                if (relocating_ && view_.stars[*star].spectral != sim::StarClass::black_hole) {
                    relocating_ = false;
                    relocate_pointer_ = false;
                    OPENMOO2_LOG_DEBUG("ui", "galaxy map: all colonies send their new ships to star {}", *star);
                    Transition said = original_keys_->relocate_all(*star);
                    if (refresh_) {  // the lines already go there under the message
                        refresh_(*this);
                    }
                    return said;
                }
                return open_star(*star);
            }
            navigate(event);
        }
    }
    return Transition::stay();
}

render::Size GalaxyMapScreen::icon_size(std::size_t icon) const {
    if (!art_ || icon >= view_.fleets.size()) {
        return {};
    }
    const auto place = fleet_icon_place(*art_, view_, viewport_, view_.fleets[icon]);
    return place ? render::Size{place->box.w, place->box.h} : render::Size{};
}

Transition GalaxyMapScreen::open_fleet(std::size_t icon) {
    if (!fleet_handler_ || icon >= view_.fleets.size()) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "galaxy map: fleet icon {} opens", icon);
    const sim::FleetSight& f = view_.fleets[icon];
    last_fleet_ship_ = f.members.empty() ? std::nullopt : std::optional{f.members.front()};
    const bool at_star = f.star < view_.stars.size() && f.spot != sim::FleetSpot::in_transit;
    // Zoomed in the fleet may be outside the window.
    centre_on(at_star ? render::Point{view_.stars[f.star].x, view_.stars[f.star].y} : render::Point{f.x, f.y});
    rest_glide();
    return fleet_handler_(*this, icon, panel_anchor(icon));
}

// Where the fleet panel hangs: the icon's corner, else the fleet's position.
render::Point GalaxyMapScreen::panel_anchor(std::size_t icon) const {
    // The original takes the corner of the icon less the map's margin, which is in the icon's position already.
    if (const auto at = icon_position(icon)) {
        return {at->x - kMapOrigin, at->y - kMapOrigin};
    }
    const sim::FleetSight& f = view_.fleets[icon];
    return viewport_.to_screen(f.x, f.y);
}

void GalaxyMapScreen::leave_colours(const std::function<void(formats::Vga6Palette&)>& change) {
    if (!left_palette_ && art_) {
        left_palette_ = art_->base_palette;
    }
    if (left_palette_) {
        change(*left_palette_);
    }
}

int GalaxyMapScreen::pointer_cursor(render::Point at) const noexcept {
    const render::ClipRect area = map_layout_.area();
    const bool in_map = at.x >= area.x1 && at.x <= area.x2 && at.y >= area.y1 && at.y <= area.y2;
    return !relocate_pointer_ ? kPointerNormal : in_map ? kPointerTo : kPointerNo;
}

// A renamed home star shows its new name at once.
void GalaxyMapScreen::rename_star(std::size_t star, const std::string& name) {
    if (star < view_.stars.size()) {
        view_.stars[star].name = name;
        star_most_old_ = true;
        ++view_number_;  // what is placed by the names is placed anew
    }
}

// Runs the screen's clock and what waits for the map: a start prompt, a demanded turn.
Transition GalaxyMapScreen::tick() {
    if (refresh_) {
        refresh_(*this);
    }
    if (start_prompt_) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: start prompt opens");
        const StartPrompt prompt = std::move(start_prompt_);
        start_prompt_ = nullptr;
        return prompt(*this);
    }
    turn_picture_ = true;
    if (turn_demand_ && turn_demand_()) {
        OPENMOO2_LOG_DEBUG("ui", "galaxy map: the turn is demanded");
        turn_demand_ = nullptr;
        return press_turn();
    }
    run_clock(pointer_);
    return Transition::stay();
}

void GalaxyMapScreen::tick_below(std::optional<render::Point> pointer) {
    run_clock(pointer);
}

// Marks the star or fleet under the pointer and the star of the box above.
void GalaxyMapScreen::mark_pointer(std::optional<render::Point> pointer) {
    MapMarks& marks = viewport_.marks;
    marks.box_star = box_above() ? box_above()->star : std::nullopt;
    marks.hover_star = pointed_star_;
    marks.hover_fleet = pointed_fleet_;
    if (visit_) {
        marks.hover_star = visit_->star();  // its name glows
        return;
    }
    if (!pointer || navigator_.dragging()) {
        return;
    }
    // Where an icon covers a star the icon is the marked one, but a fleet that can be sent looks for stars first.
    const auto star = star_at(*pointer);
    const auto icon = icon_at(*pointer);
    if (star && (!icon || selected_)) {
        marks.hover_star = star;
    } else if (icon) {
        marks.hover_fleet = icon;
    }
}

// One tick: the passes (lines, marks, black holes, values) advance.
void GalaxyMapScreen::run_clock(std::optional<render::Point> pointer) {
    if (seamless() != seamless_shown_) {
        look();  // the setting was changed
    }
    if (old_pictures_ && ++old_pictures_->ticks >= kFadeTicks) {
        old_pictures_.reset();
    }
    if (visit_) {
        tick_visit();
    }
    if (seamless_shown_ && glide_.tick(extent(), map_layout_)) {
        follow_glide();
    }
    mark_pointer(pointer);
    ++ticks_;
    if (passes_.tick()) {
        ++pass_count_;
        viewport_.black_hole_before = viewport_.black_hole_frame;
        viewport_.marks.pass(view_, trip_ ? std::optional{trip_->star} : std::nullopt);
        viewport_.animation = static_cast<std::uint8_t>((viewport_.animation + 1) & 7U);
        viewport_.value_pulse = value_pulse(pass_count_);
    }
    viewport_.black_hole_frame =
        static_cast<std::uint8_t>(ticks_ * kBlackHoleFramesPer600Ticks / 600U % kBlackHoleFrames);
    apply_held_counters();
}

void GalaxyMapScreen::hold_counters(const HeldCounters& held) noexcept {
    held_ = held;
    apply_held_counters();
}

void GalaxyMapScreen::apply_held_counters() noexcept {
    viewport_.animation = held_.lines.value_or(viewport_.animation);
    viewport_.value_pulse = held_.pulse.value_or(viewport_.value_pulse);
    viewport_.black_hole_frame = held_.black_hole.value_or(viewport_.black_hole_frame);
    viewport_.black_hole_before =
        held_.black_hole_before.value_or(held_.black_hole.value_or(viewport_.black_hole_before));
}

void GalaxyMapScreen::set_overlays(const OverlaySettings* settings, sim::MapOverlayView data) {
    overlay_settings_ = settings;
    overlays_.data = std::move(data);
    has_star_colonies_ = false;
}

void GalaxyMapScreen::renew_overlays(sim::MapOverlayView data) {
    data.colonies = std::move(overlays_.data.colonies);  // these come from the colonies list
    overlays_.data = std::move(data);
}

// The signs of the accessibility switch are placed so that they cover no name, which changes with every step of a zoom.
// While the map glides each keeps the place beside its star it had; only a new star gets its signs placed.
void GalaxyMapScreen::hold_signs(render::Size canvas) {
    viewport_.signs = nullptr;
    if (!access_signs() || !art_) {
        held_signs_.reset();
        signs_of_.reset();
        return;
    }
    if (!viewport_.fine || !(gliding() || visiting())) {  // the map rests: placed once, kept until it changes
        held_signs_.reset();
        const std::optional<render::Point> whole = viewport_.fine ? viewport_.fine->whole_corner : std::nullopt;
        SignsOf now{.map = picture_of_map(),
                    .look = {static_cast<double>(viewport_.scale), static_cast<double>(viewport_.whole_scale),
                             static_cast<double>(viewport_.zoom_cap), whole ? static_cast<double>(whole->x) : -1e9,
                             whole ? static_cast<double>(whole->y) : -1e9},
                    .language = access_language(),
                    .limited = viewport_.star_most != nullptr};
        now.map.canvas = canvas;
        if (signs_of_ != now) {
            signs_of_ = now;
            ++sign_layouts_;
            placed_signs_ = std::make_shared<std::vector<StarSigns>>(
                layout_map_signs(canvas, *art_, view_, viewport_, fleet_boxes(*art_, view_, viewport_)));
        }
        viewport_.signs = placed_signs_.get();
        return;
    }
    signs_of_.reset();  // the gliding map's list takes the place of the kept one
    const auto at_star = [this](std::size_t i) { return viewport_.to_screen(view_.stars[i].x, view_.stars[i].y); };
    const auto move = [](StarSigns& s, render::Point by) {
        if (s.letter) {
            *s.letter = {s.letter->x + by.x, s.letter->y + by.y};
        }
        for (auto& [centre, colour] : s.shapes) {
            centre = {centre.x + by.x, centre.y + by.y};
        }
    };
    if (!held_signs_ || held_scale_ != viewport_.scale || held_signs_->size() != view_.stars.size()) {
        held_signs_ = std::make_shared<std::vector<StarSigns>>(view_.stars.size());
        held_scale_ = viewport_.scale;
    }
    auto placed = std::make_shared<std::vector<StarSigns>>(
        layout_map_signs(canvas, *art_, view_, viewport_, fleet_boxes(*art_, view_, viewport_)));
    for (std::size_t i = 0; i < placed->size() && i < held_signs_->size(); ++i) {
        StarSigns& held = (*held_signs_)[i];
        StarSigns& now = (*placed)[i];
        const render::Point star = at_star(i);
        if (!held.letter && now.letter) {
            held.letter = render::Point{now.letter->x - star.x, now.letter->y - star.y};
        }
        if (held.shapes.empty() && !now.shapes.empty()) {
            held.shapes = now.shapes;
            for (auto& [centre, colour] : held.shapes) {
                centre = {centre.x - star.x, centre.y - star.y};
            }
        }
        now = held;
        move(now, star);
    }
    placed_signs_ = std::move(placed);
    viewport_.signs = placed_signs_.get();
}

render::TextStyle GalaxyMapScreen::draw_map(Surface& surface, const MapViewport& viewport) {
    return draw_galaxy_map(surface, *art_, view_, viewport, parallax_, overlays_.settings.any() ? &overlays_ : nullptr,
                           trip_ ? &*trip_ : nullptr, wide_frame_ ? &*wide_frame_ : nullptr);
}

// Lays the pictures of the size before over the finished map, weaker with every tick: colours between the two, from the
// screen's own palette. Only what differs is touched.
void GalaxyMapScreen::draw_old_pictures(Surface& surface) {
    MapViewport old = viewport_;
    old.scale = old_pictures_->scale;
    old.signs = nullptr;
    if (!old.fine) {  // the whole galaxy is reached
        old.fine = FineLook{.scale = static_cast<double>(viewport_.scale),
                            .corner = {static_cast<double>(viewport_.x), static_cast<double>(viewport_.y)},
                            .whole_corner = render::Point{viewport_.x, viewport_.y}};
    }
    const render::Framebuffer8 now = surface.pixels();
    draw_map(surface, old);
    const std::int32_t step = std::clamp(old_pictures_->ticks + 1, 1, kFadeTicks);
    constexpr std::size_t kPairs = std::size_t{256} * 256;
    if (old_pictures_->ticks == 0 || mixed_.empty()) {
        mixed_.assign(kPairs * static_cast<std::size_t>(kFadeTicks), std::int16_t{-1});
    }
    const formats::Vga6Palette& palette = surface.palette();
    const auto between = [&](std::uint8_t from, std::uint8_t to) {
        const auto part = [&](std::uint8_t a, std::uint8_t b) {
            return (a * (kFadeTicks + 1 - step) + b * step) / (kFadeTicks + 1);
        };
        std::int16_t& known =
            mixed_[static_cast<std::size_t>(step - 1) * kPairs + std::size_t{from} * 256 + std::size_t{to}];
        if (known < 0) {
            const formats::Vga6& a = palette[from];
            const formats::Vga6& b = palette[to];
            known = nearest_between(palette, {part(a.r, b.r), part(a.g, b.g), part(a.b, b.b)});
        }
        return static_cast<std::uint8_t>(known);
    };
    const std::span<std::uint8_t> out = surface.pixels().pixels();
    const std::span<const std::uint8_t> fresh = now.pixels();
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] != fresh[i]) {
            out[i] = between(out[i], fresh[i]);
        }
    }
}

// Sets up the viewport for this frame and draws.
void GalaxyMapScreen::draw(Surface& surface) {
    // While it fades out the view and the values may be another player's or another game's already (#1453).
    if (zoom_ != nullptr && !fading_out() && (viewport_.x != zoom_->corner.x || viewport_.y != zoom_->corner.y)) {
        look();  // a window of a star has moved the view (app/settings_effects)
    }
    if (values_source_ && !(fading_out() && view_.values)) {
        view_.values = values_source_();
    }
    look_at_bar();
    viewport_.marks.box_star = box_above() ? box_above()->star : std::nullopt;
    viewport_.turn_button = turn_picture_ && !disabled_by_box();
    viewport_.lines_below_nebulae = renewed_by_box();
    viewport_.first_icons = held_by_box();
    viewport_.measuring = disabled_by_box() && box_above();  // only F9 does both
    if (art_) {
        if (art_->frame && !map_layout_.original() && !wide_frame_) {
            make_frame();
        }
        if (plates_ && faces_of_ != map_layout_) {
            make_faces();
        }
        viewport_.painter = &painter_;
        if (!area_painter_) {
            area_painter_ = std::make_shared<AreaPainter>();
        }
        viewport_.area_painter = area_painter_.get();
        if (seamless_shown_ && std::exchange(star_most_old_, false)) {
            star_most_ = star_limits(*art_, view_);
        }
        viewport_.star_most = seamless_shown_ && !star_most_.empty() ? &star_most_ : nullptr;
        if (viewport_.fine && depth_ != nullptr && viewport_.fine->depth != *depth_) {  // changed on the settings page
            look();
        }
        viewport_.relocation_lines = relocation_lines_ == nullptr || *relocation_lines_;
        overlays_.settings = overlay_settings_ != nullptr ? *overlay_settings_ : OverlaySettings{};
        hold_signs(surface.pixels().size());
        panel_text_style_ = draw_map(surface, viewport_);
        if (old_pictures_ && seamless_shown_) {
            draw_old_pictures(surface);
        }
        if (run_handler_ && viewport_.turn_button) {
            surface.clear_clip();
            surface.draw(*art_->run_button, map_layout_.moved(kTurnPictureAt));
        }
        screen_palette_ = surface.palette();
        if (lit_star_) {
            const auto spot = std::ranges::find(star_spots(), static_cast<std::int64_t>(*lit_star_), &Spot::name);
            if (spot != star_spots().end() && spot->seen) {
                surface.clear_clip();
                MarkFields light;
                light.places = {spot->lit};
                light.parts = {{.place = 0, .area = spot->lit, .strong = kStarLight}};
                draw_field_mark(surface, light, spot->lit);
            }
        }
        constexpr render::Point kFirstBanner{73, 5};
        constexpr std::int32_t kBannerPitch = 11;
        for (std::size_t b = 0; b < done_banners_.banners.size(); ++b) {
            const std::size_t frame =
                done_banners_.flying ? viewport_.animation % DoneBanners::kFrames : DoneBanners::kStill;
            surface.draw(*done_banners_.banners[b][frame],
                         {kFirstBanner.x + kBannerPitch * static_cast<std::int32_t>(b), kFirstBanner.y});
        }
        if (decoration_) {
            const bool free = !box_above() && !disabled_by_box() && !renewed_by_box();
            decoration_(surface, *this, free ? std::optional{pointer_} : std::nullopt);
        }
    }
}

}  // namespace openmoo2::ui
