// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/chart_art.hpp"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {

using editor::StationKind;

namespace {

// Which picture and row or column of it each place of the target shows; -1 = none.
std::vector<std::int32_t> spread(std::span<const PictureSpan> parts, std::int32_t room, std::vector<bool>& middle) {
    std::int32_t fixed = 0, fills = 0;
    for (const PictureSpan& p : parts) {
        (p.fills ? fills : fixed) += p.fills ? 1 : p.to - p.from;
    }
    const std::int32_t left = std::max(room - fixed, 0);
    std::vector<std::int32_t> out;
    std::int32_t filled = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const PictureSpan& p = parts[i];
        const std::int32_t size = p.to - p.from;
        // The parts that fill share the room evenly.
        const std::int32_t count = p.fills ? left * (filled + 1) / fills - left * filled / fills : size;
        filled += p.fills ? 1 : 0;
        for (std::int32_t n = 0; n < count; ++n) {
            out.push_back(p.from + n % std::max(size, 1));
            middle.push_back(i > 0 && i + 1 < parts.size());
        }
    }
    out.resize(static_cast<std::size_t>(std::max(room, 0)), -1);
    middle.resize(out.size(), false);
    return out;
}

// Pictures made for other colours, in those of the main screen.
class Matcher {
public:
    Matcher(Assets& assets, const formats::Vga6Palette& colours)
        : assets_(assets), colours_(colours), finder_(colours) {}

    [[nodiscard]] PixelImage matched(PixelImage image, const formats::Vga6Palette& own) const {
        std::array<std::int16_t, 256> now{};
        for (std::size_t i = 0; i < now.size(); ++i) {
            now[i] = own[i] == colours_[i] ? static_cast<std::int16_t>(i) : finder_.closest(own[i]);
        }
        for (std::int16_t& p : image.pixels) {
            p = p < 0 ? p : now[static_cast<std::size_t>(p)];
        }
        return image;
    }
    // The same picture with its blue light turned to red.
    [[nodiscard]] PixelImage in_red(PixelImage image) const {
        std::array<std::int16_t, 256> now{};
        for (std::size_t i = 0; i < now.size(); ++i) {
            const formats::Vga6 c = colours_[i];
            const bool blue = c.b > c.r + 6;
            now[i] =
                blue ? finder_.closest({c.b, static_cast<std::uint8_t>(c.g / 2), static_cast<std::uint8_t>(c.r / 2)})
                     : static_cast<std::int16_t>(i);
        }
        for (std::int16_t& p : image.pixels) {
            p = p < 0 ? p : now[static_cast<std::size_t>(p)];
        }
        return image;
    }

    // A picture of the data: its colours are those of palette `base`, then those of picture `colours_of` of the same
    // archive, then its own.
    [[nodiscard]] PixelImage load(std::string_view archive, std::size_t entry, std::size_t frame = 0,
                                  std::size_t base = 0, std::optional<std::size_t> colours_of = std::nullopt) const {
        const auto sprite = assets_.sprite(archive, entry, frame);
        const auto palette = assets_.font_palette(base);
        if (!sprite || !palette) {
            OPENMOO2_LOG_WARN("ui", "chart: {}", !sprite ? sprite.error() : palette.error());
            return {};
        }
        Surface own;
        own.set_palette((*palette)->colours);
        for (const std::size_t part : {colours_of.value_or(entry), entry}) {
            const auto picture = assets_.picture(archive, part);
            if (picture && (*picture)->palette) {
                own.apply(*(*picture)->palette);
            }
        }
        return matched(to_pixels(**sprite), own.palette());
    }

private:
    Assets& assets_;
    formats::Vga6Palette colours_;
    ColourFinder finder_;
};

// Every second pixel of every second row.
PixelImage half(const PixelImage& image) {
    PixelImage out({image.size.w / 2, image.size.h / 2});
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            out.set(x, y, image.at(2 * x, 2 * y));
        }
    }
    return out;
}

void lay(PixelImage& on, const PixelImage& part, render::Point at) {
    for (std::int32_t y = 0; y < part.size.h; ++y) {
        for (std::int32_t x = 0; x < part.size.w; ++x) {
            if (part.at(x, y) != PixelImage::kClear) {
                on.set(at.x + x, at.y + y, part.at(x, y));
            }
        }
    }
}
// Its middle at this place, in per cent of the picture.
void lay_middle(PixelImage& on, const PixelImage& part, std::int32_t across, std::int32_t down) {
    lay(on, part, {on.size.w * across / 100 - part.size.w / 2, on.size.h * down / 100 - part.size.h / 2});
}
// The part of a larger picture that fills the place, `down` per cent from its top.
void cover(PixelImage& on, const PixelImage& part, render::Rect to, std::int32_t down) {
    if (part.empty()) {
        return;
    }
    const std::int32_t left = (part.size.w - to.w) / 2, top = std::max(part.size.h - to.h, 0) * down / 100;
    for (std::int32_t y = 0; y < to.h; ++y) {
        for (std::int32_t x = 0; x < to.w; ++x) {
            if (const std::int16_t v = part.at(left + x, top + y); v != PixelImage::kClear) {
                on.set(to.x + x, to.y + y, v);
            }
        }
    }
}

}  // namespace

void draw_parts(Surface& surface, const PixelImage& picture, std::span<const PictureSpan> across,
                std::span<const PictureSpan> down, render::Rect to, const render::Rect& clip, bool hollow) {
    if (picture.empty()) {
        return;
    }
    std::vector<bool> inner_x, inner_y;
    const std::vector<std::int32_t> columns = spread(across, to.w, inner_x), rows = spread(down, to.h, inner_y);
    render::Framebuffer8& pixels = surface.pixels();
    for (std::int32_t y = std::max(to.y, clip.y); y < std::min(to.y + to.h, clip.y + clip.h); ++y) {
        const auto row = static_cast<std::size_t>(y - to.y);
        for (std::int32_t x = std::max(to.x, clip.x); x < std::min(to.x + to.w, clip.x + clip.w); ++x) {
            const auto column = static_cast<std::size_t>(x - to.x);
            if (hollow && inner_x[column] && inner_y[row]) {
                continue;
            }
            if (const std::int16_t v = picture.at(columns[column], rows[row]); v >= 0) {
                pixels.put({x, y}, static_cast<std::uint8_t>(v));
            }
        }
    }
}

std::shared_ptr<const ChartArt> load_chart_art(Assets& assets, const formats::Vga6Palette& colours,
                                               const StarMapArt& stars, std::span<const PixelImage> faces,
                                               const formats::Vga6Palette& face_colours) {
    // Which entries of the player's data the parts are cut from.
    constexpr std::string_view kLeaders = "OFFICER.LBX", kDesign = "DESIGN.LBX", kMain = "BUFFER0.LBX",
                               kGlobes = "CMBTPLNT.LBX", kFleet = "SHIPS.LBX", kLands = "PLANETS.LBX",
                               kCouncil = "COUNCIL.LBX";
    constexpr std::array<std::size_t, 5> kSignEntries{103, 104, 111, 93, 88};
    constexpr std::array<std::size_t, ChartArt::kPlanets> kGlobeKinds{9, 5, 8, 1, 4, 2};
    constexpr std::array<std::size_t, ChartArt::kShips> kShipEntries{203, 212, 220};
    constexpr std::size_t kGlobeEntries = 6, kGlobePalette = 5, kShipPalette = 249;

    auto out = std::make_shared<ChartArt>();
    const Matcher from(assets, colours);
    out->card = {from.load(kLeaders, 141), from.load(kLeaders, 142)};
    out->plate[0] = from.load(kLeaders, 3, 1);
    out->plate_end[0] = from.load(kLeaders, 4, 1);
    out->head_right[0] = from.load(kDesign, 2, 1);
    out->head_down[0] = from.load(kLeaders, 6, 1);
    out->plate[1] = from.in_red(out->plate[0]);
    out->plate_end[1] = from.in_red(out->plate_end[0]);
    out->head_right[1] = from.in_red(out->head_right[0]);
    out->head_down[1] = from.in_red(out->head_down[0]);
    out->scan = cropped(from.load(kLeaders, 0), {100, 42, 100, 2});
    out->pipe = from.load(kDesign, 0);
    for (std::size_t i = 0; i < out->lamps.size(); ++i) {
        constexpr std::size_t kFirstLamp = 265;
        out->lamps[i] = cropped(from.load(kMain, kFirstLamp + i), {0, 1, 11, 12});
    }
    for (std::size_t i = 0; i < out->signs.size(); ++i) {
        out->signs[i] = from.load(kLeaders, kSignEntries[i]);
    }
    out->window = cropped(from.load(kMain, 0), {541, 46, 79, 77});
    for (std::size_t p = 0; p < out->planets.size(); ++p) {
        const std::size_t first = kGlobeEntries * kGlobeKinds[p];
        out->planets[p] = {from.load(kGlobes, first + 1, 0, 0, first + kGlobePalette),
                           from.load(kGlobes, first + 2, 0, 0, first + kGlobePalette)};
    }
    for (std::size_t s = 0; s < out->ships.size(); ++s) {
        out->ships[s] = from.load(kFleet, kShipEntries[s], 0, 0, kShipPalette);
    }
    out->grounds = {half(cropped(from.load(kLands, 0, 0, 1), {0, 190, 640, 290})),
                    half(cropped(from.load(kLands, 24, 0, 1), {0, 190, 640, 290}))};
    // The council's hall with one of its members: from farther away for a small picture, from close by for a large one.
    PixelImage hall({640, 480}, 0);
    lay(hall, from.load(kCouncil, 1, 0, 0, 0), {0, 0});
    lay(hall, from.load(kCouncil, 193, 0, 0, 0), {0, 0});
    out->rooms = {half(cropped(hall, {80, 150, 480, 300})), cropped(hall, {130, 190, 380, 250})};
    for (std::size_t f = 0; f < std::min(faces.size(), out->faces.size()); ++f) {
        out->faces[f] = from.matched(faces[f], face_colours);
    }
    // The stars have the colours of the main screen already.
    constexpr std::size_t kYellow = 2, kRed = 4;
    out->sun = stars.stars[kYellow].front();
    out->red_sun = stars.stars[kRed].front();
    return out;
}

PixelImage station_picture(const ChartArt& art, const StarMapArt& stars, StationKind kind, bool victory,
                           std::size_t number, int race, render::Size size) {
    PixelImage out(size, 0);
    // The star field, from another corner for each station.
    const auto shift = static_cast<std::int32_t>(number);
    for (const PixelImage& layer : stars.sky) {
        if (layer.empty()) {
            continue;
        }
        for (std::int32_t y = 0; y < size.h; ++y) {
            for (std::int32_t x = 0; x < size.w; ++x) {
                const std::int16_t v = layer.at((x + 97 * shift) % layer.size.w, (y + 61 * shift) % layer.size.h);
                if (v != PixelImage::kClear) {
                    out.set(x, y, v);
                }
            }
        }
    }
    const std::size_t large = size.h > 40 ? 1 : 0;
    const auto planet = [&](std::size_t n) -> const PixelImage& { return art.planets[n % art.planets.size()][large]; };
    const auto ship = [&](std::size_t n) -> const PixelImage& {
        return art.ships[std::min(n + (size.h > 110 ? 1U : 0U), art.ships.size() - 1)];
    };
    switch (kind) {
        case StationKind::map:
            switch (number % 3) {
                case 0:
                    lay_middle(out, art.sun, 82, 26);
                    lay_middle(out, planet(number / 3), 30, 88);
                    lay_middle(out, ship(1), 64, 50);
                    lay_middle(out, ship(0), 88, 76);
                    break;
                case 1:
                    lay_middle(out, art.sun, 16, 30);
                    lay_middle(out, planet(number / 3 + 2), 84, 76);
                    lay_middle(out, ship(1), 34, 60);
                    lay_middle(out, ship(0), 54, 26);
                    break;
                default:
                    lay_middle(out, art.red_sun, 48, 24);
                    lay_middle(out, planet(number / 3 + 1), 14, 70);
                    lay_middle(out, planet(number / 3 + 4), 88, 66);
                    lay_middle(out, ship(1), 52, 70);
                    break;
            }
            break;
        case StationKind::scene:
            if (number % 2 == 0) {
                cover(out, art.rooms[size.h > 60 ? 1 : 0], {0, 0, size.w, size.h}, 16);
            } else {
                lay_middle(out, planet(number / 2 + 3), 76, 14);
                cover(out, art.grounds[number / 2 % art.grounds.size()], {0, size.h * 2 / 5, size.w, size.h * 3 / 5},
                      0);
            }
            break;
        case StationKind::choice: {  // two faces, one answer
            const std::size_t left = static_cast<std::size_t>(std::max(race, 0)) % art.faces.size();
            const std::size_t right = (left + 1 + number % (art.faces.size() - 1)) % art.faces.size();
            const std::int32_t middle = size.w / 2;
            // Side by side in the middle; a small picture shows less of each.
            const std::int32_t wide = std::min(art.faces[left].size.w, middle - 1);
            cover(out, art.faces[left], {middle - 1 - wide, 0, wide, size.h}, 20);
            cover(out, art.faces[right], {middle + 1, 0, wide, size.h}, 20);
            break;
        }
        case StationKind::ending:
            if (victory) {
                lay_middle(out, art.sun, 50, 28);
                lay_middle(out, planet(number), 14, 66);
                lay_middle(out, planet(number + 3), 88, 62);
                lay_middle(out, ship(0), 50, 76);
            } else {
                lay_middle(out, art.red_sun, 84, 26);
                lay_middle(out, planet(5), 14, 84);
                lay_middle(out, ship(0), 60, 62);
            }
            break;
        case StationKind::unknown:
            break;
    }
    return out;
}

}  // namespace openmoo2::ui
