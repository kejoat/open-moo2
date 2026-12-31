// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/star_system_popup.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "BUFFER0.LBX";
constexpr std::size_t kFrameEntry = 73;
constexpr std::size_t kCloseEntry = 82;  // frame 1: pressed
// The panel of a guard (docs/re/star-system-popup.md "Monster panel"); places relative to the panel.
constexpr std::string_view kPanelArchive = "MAINPUPS.LBX";
constexpr std::size_t kGuardPictureFirst = 16;  // + star number % 5
constexpr std::size_t kEGuardName = 706;
constexpr std::size_t kGuardTextEntry = 9;
constexpr render::Point kGuardPanelAt{5, 47};  // from the box
constexpr render::Point kGuardPictureAt{4, 4}, kGuardTitleAt{222, 10}, kGuardTextAt{120, 23};
constexpr std::int32_t kGuardTextWidth = 205, kGuardTextPitch = 11;
constexpr std::array<std::uint8_t, 8> kGuardColours{0x6E, 0x71, 0x73, 0, 0, 0, 0, 0};
constexpr std::size_t kSunEntry = 83;       // + star class
constexpr std::size_t kAsteroidEntry = 91;  // frame = orbit
constexpr std::size_t kPlanetEntry = 92;    // + 5 * type + size
constexpr std::size_t kGasGiantEntry = 142;
constexpr std::size_t kMaskEntry = 143;         // + size (4 for gas giants)
constexpr std::size_t kColonyMarkerEntry = 35;  // + empire colour
constexpr std::size_t kOutpostMarkerEntry = 43;
constexpr std::size_t kRingEntry = 77;  // + orbit
constexpr std::size_t kBracketEntry = 75;
constexpr std::size_t kHMaxPop = 354;   // "%d max pop"
constexpr std::size_t kHPop = 385;      // "%d / %d pop"
constexpr std::size_t kHOutpost = 353;  // the tail of an outpost's race note
constexpr std::size_t kHGasGiant = 351;
constexpr std::size_t kHAsteroid = 352;
// E-string numbers: sizes tiny..huge, climates toxic..gaia, richness, gravity, planet specials 0..11.
constexpr std::array<std::size_t, 5> kESize{683, 480, 371, 360, 323};
constexpr std::array<std::size_t, 10> kEClimate{539, 719, 720, 721, 722, 399, 501, 184, 723, 303};
constexpr std::array<std::size_t, 5> kERichness{684, 423, 685, 450, 686};
constexpr std::array<std::size_t, 3> kEGravity{687, 688, 689};
constexpr std::size_t kESpecialFirst = 697;
constexpr std::int32_t kInfoFont = 2;
constexpr std::int32_t kInfoHSpace = 1;
constexpr std::array<std::uint8_t, 8> kInfoColours{60, 67, 67, 67, 67, 67, 67, 67};
constexpr std::int32_t kInfoTextDx = 4;
constexpr std::int32_t kInfoTextDy = 5;
constexpr std::int32_t kInfoWidthExtra = 10;  // box width = widest line + this (calibrated on captures)
constexpr std::int32_t kInfoHeightExtra = 7;  // box height = 12 + (lines - 1) x pitch + this
constexpr std::int32_t kDarkenPercent = 50;
constexpr std::uint8_t kFrameTopRight = 66;  // outer top and right edges
constexpr std::uint8_t kFrameInnerTop = 65;
constexpr std::uint8_t kFrameInnerLeft = 64;     // also the inner bottom edge
constexpr std::uint8_t kFrameOuterLeft = 63;     // outer left and bottom edges
constexpr std::uint8_t kBracketFirstValue = 73;  // picture values 73..81 are the replaceable ramp
constexpr std::size_t kShipIconEntry = 273;      // + icon picture number
constexpr std::int32_t kShipIconX = 18;
constexpr std::int32_t kShipIconGap = 3;
constexpr std::int32_t kShipIconBarTop = 236;
constexpr std::int32_t kShipIconBarHeight = 25;
constexpr std::size_t kGateFirstEntry = 33;
constexpr std::size_t kGateSecondEntry = 21;
constexpr render::Point kLeadersSunAt{448, 92};            // the sun's fixed top-left on the leaders screen (absolute)
constexpr std::int32_t kLeadersShipIconX = 306 + 5 - 296;  // strip: x of the first icon (relative to the origin)
constexpr std::int32_t kLeadersShipIconBottom = 17 + 177 + 27;      // strip: bottom edge (relative to the origin)
constexpr render::Point kLeadersGateShift{70, -32};                 // measured: the icon stands at (587, 185)
constexpr std::int32_t kStripEnd = 246;                             // the strip's last column for icons
constexpr std::array<std::int32_t, 2> kStripBesideGates{217, 205};  // ... beside one gate, beside two
constexpr render::Point kGateAt{221, 243};  // first gate icon; the second is 12 pixels further left, one lower
// Hover texts (docs/re/star-system-popup.md "Hover texts").
constexpr std::size_t kHFleetTitle = 355;  // "%s Fleet"
constexpr std::size_t kHColonyShip = 356;  // + 1 plural; then outpost ships 358 / 359, transports 360 / 361
constexpr std::size_t kSpecialLineFont = 1;
constexpr std::uint8_t kSpecialLineColour0 = 0x6E;  // the green of the line: colour slot 0, then 1..7
constexpr std::uint8_t kSpecialLineColour = 0x73;
constexpr std::int32_t kSpecialLineRight = 329;         // popup: right edge, relative to the box
constexpr std::int32_t kSpecialLineBottom = 231;        // popup: the line's bottom, relative to the box
constexpr std::int32_t kSpecialLineLeadersRight = 624;  // leaders screen: right edge and top, screen coordinates
constexpr std::int32_t kSpecialLineLeadersY = 187;
constexpr std::size_t kHWormholeKnown = 364;    // the star special line with the other end's name
constexpr std::size_t kHWormholeUnknown = 365;  // ... and without
constexpr std::size_t kHGateLabel = 377;        // + 2 first gate, + 3 second gate (labels that end in " (")
constexpr std::size_t kHullNameSingular = 542;  // TECHNAME index of hull class 0; the plurals start at 551
constexpr std::size_t kHullNamePlural = 551;
constexpr std::array<std::uint8_t, 8> kColourBase{73, 98, 110, 32, 62, 148, 45, 85};  // palette ramp start per colour
constexpr std::uint8_t kMonsterTextColours[2] = {110, 115};
constexpr std::int32_t kTipFont = 2;
constexpr std::int32_t kTipHSpace = 1;
constexpr std::int32_t kGateTipFont = 1;
constexpr render::Point kTipBoxAt{15, 49};
constexpr render::Point kTipTextAt{18, 54};
constexpr std::int32_t kTipIndent = 3;
constexpr std::int32_t kGateTipPadX = 5;
constexpr std::int32_t kGateTipPadY = 3;
constexpr std::int32_t kGateFieldRight = 239;  // x of the first gate field's right edge - 3 (then 12 less per gate)
constexpr std::int32_t kGateFieldTop = 249;
constexpr render::Point kLeadersGateFieldShift{64, -38};  // the first field at (587, 184), the original's field table
constexpr std::int32_t kGateFieldWidth = 16;              // the field takes both edges: 15 + 1 pixels
constexpr std::int32_t kGateFieldHeight = 16;
constexpr std::size_t kBuildingNameFirst = 295;  // TECHNAME index of building id 0
constexpr std::int32_t kBuildingGap = 5;         // above the first special building line
constexpr std::int32_t kSpecialGap = 4;          // above a planet special line that has no building lines
constexpr std::size_t kTitleFormat = 362;
constexpr std::size_t kTitleUnexplored = 363;
constexpr std::size_t kDescriptionFirst = 15;  // + star class
constexpr std::size_t kTitleFont = 4;
constexpr std::size_t kTitleSmallFont = 3;
constexpr std::int32_t kTitleMaxWidth = 265;
constexpr std::int32_t kTitleFitWidth = 305;
constexpr std::array<std::uint8_t, 8> kTitleColours{60, 65, 64, 65, 65, 65, 65, 65};
constexpr std::uint8_t kTitleShadow = 61;
constexpr std::int32_t kTitleCentreX = 173;
constexpr std::int32_t kDescriptionFont = 3;
constexpr std::int32_t kDescriptionLeft = 25;
constexpr std::int32_t kDescriptionWidth = 296;
constexpr std::int32_t kDescriptionPitch = 15;
constexpr std::int32_t kDescriptionAreaTop = 49;
constexpr std::int32_t kDescriptionAreaHeight = 182;
constexpr std::int32_t kMaskSide = 31;
constexpr std::int32_t kPierceRadius = 2;  // a diamond: |dx| + |dy| <= 2

constexpr std::array<std::pair<std::int32_t, std::int32_t>, 5> kOrbitRadii{
    {{464, 242}, {704, 372}, {949, 502}, {1199, 632}, {1423, 751}}};

// sin(0..90 degrees) in 16.16 fixed point, as the original's table.
const std::array<std::int32_t, 91>& sine_table() {
    static const std::array<std::int32_t, 91> table = [] {
        std::array<std::int32_t, 91> t{};
        for (std::size_t a = 0; a < t.size(); ++a) {
            t[a] = static_cast<std::int32_t>(
                std::lround(65536.0 * std::sin(static_cast<double>(a) * 3.14159265358979323846 / 180.0)));
        }
        return t;
    }();
    return table;
}

// r * sin(angle degrees) as the original computes it: table value times r, rounded, quadrant folded.
std::int32_t scaled_sine(std::int32_t angle, std::int32_t r) {
    if (r < 0) {
        r = -r;
        angle += 180;
    }
    angle %= 360;
    if (angle < 0) {
        angle += 360;
    }
    const auto part = [&](std::int32_t a) {
        return static_cast<std::int32_t>(
            (static_cast<std::int64_t>(sine_table()[static_cast<std::size_t>(a)]) * r + 0x8000) >> 16);
    };
    if (angle < 90) {
        return part(angle);
    }
    if (angle == 90) {
        return r;
    }
    if (angle < 180) {
        return part(180 - angle);
    }
    if (angle < 270) {
        return -part(angle - 180);
    }
    if (angle == 270) {
        return -r;
    }
    return -part(360 - angle);
}

// The original's rounding of a tenth-pixel value.
std::int32_t round_tenths(std::int32_t v) {
    return v < 0 ? -((5 - v) / 10) : (v + 5) / 10;
}

// The sprite's colour values row by row (0 = transparent).
std::vector<std::uint8_t> rasterize(const render::Sprite& sprite) {
    render::Framebuffer8 fb(sprite.size, 0);
    render::draw_sprite(fb, sprite, {0, 0}, nullptr);
    return {fb.pixels().begin(), fb.pixels().end()};
}

// Colours 192..255: the 22-colour palette parts of the box's planets (every planet adds all of its colours, equal
// colours included, in orbit order) are reduced to 64 colours by the original's median-cut routine when there are more
// than 64 (docs/re/star-system-popup.md "Palette quantiser"); fewer are used as they are.
struct PlanetPalette {
    std::vector<formats::Vga6> colours{};
    std::vector<std::array<std::uint8_t, 256>> remap{};  // [k][v]: screen colour of value v of planet k's sprite
};

// A box of the median cut: its range in the order list, how often it was split, its colour bounds.
struct Cube {
    std::int32_t first = 0;
    std::int32_t last = 0;
    std::int32_t level = 0;
    std::array<std::uint8_t, 3> lo{};
    std::array<std::uint8_t, 3> hi{};
};

// Component 0 = red, 1 = green, 2 = blue.
std::uint8_t channel(const formats::Vga6& c, std::int32_t axis) {
    return axis == 0 ? c.r : axis == 1 ? c.g : c.b;
}

// Sets the cube's bounds to the colours in its range.
void shrink_cube(Cube& cube, const std::vector<formats::Vga6>& colours, const std::vector<std::int32_t>& order) {
    cube.lo = {255, 255, 255};
    cube.hi = {0, 0, 0};
    for (std::int32_t i = cube.first; i <= cube.last; ++i) {
        const formats::Vga6& c = colours[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])];
        for (std::int32_t a = 0; a < 3; ++a) {
            const auto v = channel(c, a);
            cube.lo[static_cast<std::size_t>(a)] = std::min(cube.lo[static_cast<std::size_t>(a)], v);
            cube.hi[static_cast<std::size_t>(a)] = std::max(cube.hi[static_cast<std::size_t>(a)], v);
        }
    }
}

// The original's palette reduction (a median cut): repeatedly split the cube with the widest colour range at the
// point that halves the summed gaps between neighbouring colours along its longest axis; each result colour is the
// middle of its cube's bounding box.
std::vector<formats::Vga6> median_cut(const std::vector<formats::Vga6>& colours, std::size_t target) {
    std::vector<std::int32_t> order(colours.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = static_cast<std::int32_t>(i);
    }
    std::vector<Cube> cubes(1);
    cubes[0].last = static_cast<std::int32_t>(colours.size()) - 1;
    shrink_cube(cubes[0], colours, order);
    const auto value = [&](std::int32_t i, std::int32_t axis) {
        return static_cast<std::int32_t>(
            channel(colours[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])], axis));
    };
    while (cubes.size() < target) {
        // The cube with the largest range on any axis (the first one wins ties); cubes of one colour are skipped.
        std::int32_t pick = -1;
        std::int32_t widest = 0;
        for (std::size_t k = 0; k < cubes.size(); ++k) {
            const Cube& c = cubes[k];
            if (c.first == c.last || c.level >= 30000) {
                continue;
            }
            for (std::size_t a = 0; a < 3; ++a) {
                if (widest < c.hi[a] - c.lo[a]) {
                    pick = static_cast<std::int32_t>(k);
                    widest = c.hi[a] - c.lo[a];
                }
            }
        }
        if (pick < 0) {
            break;
        }
        Cube cube = cubes[static_cast<std::size_t>(pick)];
        const std::int32_t rr = cube.hi[0] - cube.lo[0];
        const std::int32_t rg = cube.hi[1] - cube.lo[1];
        const std::int32_t rb = cube.hi[2] - cube.lo[2];
        const std::int32_t axis = (rr < rg || rr < rb) ? ((rg < rr || rg < rb) ? 2 : 1) : 0;
        // Ascending along the axis; the original's bubble sort keeps equal colours in order.
        std::stable_sort(order.begin() + cube.first, order.begin() + cube.last + 1,
                         [&](std::int32_t a, std::int32_t b) {
                             return channel(colours[static_cast<std::size_t>(a)], axis) <
                                    channel(colours[static_cast<std::size_t>(b)], axis);
                         });
        std::vector<std::int32_t> weight(static_cast<std::size_t>(cube.last - cube.first + 1));
        std::int32_t total = 0;
        for (std::int32_t i = cube.first; i <= cube.last; ++i) {
            std::int32_t w = 0;
            if (i == cube.first) {
                w = value(i + 1, axis) - value(i, axis);
            } else if (i == cube.last) {
                w = value(i, axis) - value(i - 1, axis);
            } else {
                w = std::max(value(i, axis) - value(i - 1, axis), value(i + 1, axis) - value(i, axis));
            }
            w = w == 0 ? 1 : w;
            weight[static_cast<std::size_t>(i - cube.first)] = w;
            total += w;
        }
        std::int32_t at = cube.first;
        std::int32_t rest = total / 2 - weight[0];
        while (rest > 0 && at < cube.last) {
            ++at;
            rest -= weight[static_cast<std::size_t>(at - cube.first)];
        }
        Cube added;
        added.first = at + 1;
        added.last = cube.last;
        added.level = cube.level + 1;
        cubes[static_cast<std::size_t>(pick)].last = at;
        cubes[static_cast<std::size_t>(pick)].level = cube.level + 1;
        shrink_cube(cubes[static_cast<std::size_t>(pick)], colours, order);
        shrink_cube(added, colours, order);
        cubes.push_back(added);
    }
    std::vector<formats::Vga6> out;
    for (const Cube& c : cubes) {
        out.push_back({static_cast<std::uint8_t>((c.hi[0] + c.lo[0]) / 2),
                       static_cast<std::uint8_t>((c.hi[1] + c.lo[1]) / 2),
                       static_cast<std::uint8_t>((c.hi[2] + c.lo[2]) / 2)});
    }
    return out;
}

// Writes colours 192..255 of `palette` and works out each planet's value remap against the result.
PlanetPalette build_planet_palette(const std::vector<PopupPlanet>& planets, formats::Vga6Palette& palette) {
    PlanetPalette out;
    std::vector<const PopupPlanet*> by_orbit;
    for (const PopupPlanet& p : planets) {
        by_orbit.push_back(&p);
    }
    std::stable_sort(by_orbit.begin(), by_orbit.end(),
                     [](const PopupPlanet* a, const PopupPlanet* b) { return a->orbit < b->orbit; });
    std::vector<formats::Vga6> list;
    for (const PopupPlanet* p : by_orbit) {
        if (p->picture && p->picture->palette) {
            list.insert(list.end(), p->picture->palette->colours.begin(), p->picture->palette->colours.end());
        }
    }
    // In a game with more than eight empires the last entries hold their colours, and the planets get fewer.
    const std::size_t room = map_has_new_colours(palette) ? kMapSpareFirst - kPlanetPaletteFirst : kPlanetPaletteCount;
    if (list.size() > room) {
        list = median_cut(list, room);
    }
    out.colours = list;
    for (std::size_t i = 0; i < room; ++i) {
        palette[kPlanetPaletteFirst + i] = list.empty() ? formats::Vga6{} : list[std::min(i, list.size() - 1)];
    }
    const ColourFinder finder(palette);
    for (const PopupPlanet& p : planets) {
        std::array<std::uint8_t, 256> map{};
        for (std::size_t v = 0; v < map.size(); ++v) {
            map[v] = static_cast<std::uint8_t>(v);
        }
        if (p.picture && p.picture->palette) {
            const auto& part = *p.picture->palette;
            for (std::size_t i = 0; i < part.colours.size(); ++i) {
                if (part.start + i < map.size()) {
                    map[part.start + i] = finder.closest(part.colours[i]);
                }
            }
        }
        out.remap.push_back(map);
    }
    return out;
}

// Shading: the original's colour search (ColourFinder) for the colour scaled by (100 - percent) / 100.
std::uint8_t shaded_index(const ColourFinder& finder, const formats::Vga6Palette& palette, std::uint8_t colour,
                          std::uint8_t mask) {
    const std::int32_t percent = kShadingPercent[std::min<std::size_t>(mask - 1U, kShadingPercent.size() - 1)];
    const formats::Vga6& c = palette[colour];
    return finder.closest({static_cast<std::uint8_t>(c.r * (100 - percent) / 100),
                           static_cast<std::uint8_t>(c.g * (100 - percent) / 100),
                           static_cast<std::uint8_t>(c.b * (100 - percent) / 100)});
}

// Pixel tests and writes limited to the box's clip and the screen.
bool inside(const render::ClipRect& clip, std::int32_t x, std::int32_t y) {
    return x >= clip.x1 && x <= clip.x2 && y >= clip.y1 && y <= clip.y2;
}

void put_clipped(render::Framebuffer8& fb, const render::ClipRect& clip, std::int32_t x, std::int32_t y,
                 std::uint8_t index) {
    if (inside(clip, x, y) && x >= 0 && y >= 0 && x < fb.width() && y < fb.height()) {
        fb.put({x, y}, index);
    }
}

// One planet of the box: asteroid field, or ring (cut open around the planet) and shaded globe.
void draw_planet(Surface& surface, const PlanetPalette& pal, std::size_t k, const PopupPlanet& p, render::Point origin,
                 std::uint32_t frame_counter, bool picture_drawn, const render::ClipRect& clip) {
    auto& fb = surface.pixels();
    const std::size_t count = p.frames.size();
    if (count == 0) {
        return;
    }
    const std::size_t frame = frame_counter % count;
    const std::vector<std::uint8_t> planet = rasterize(*p.frames[frame]);
    const std::int32_t pw = p.frames[frame]->size.w;
    const std::int32_t ph = p.frames[frame]->size.h;
    // Asteroid field.
    if (p.kind == 1) {  // asteroid field: one picture, no ring
        for (std::int32_t y = 0; y < ph; ++y) {
            for (std::int32_t x = 0; x < pw; ++x) {
                const std::uint8_t v = planet[static_cast<std::size_t>(y * pw + x)];
                if (v != 0) {
                    put_clipped(fb, clip, origin.x + kPopupRingAt.x + x, origin.y + kPopupRingAt.y + y, v);
                }
            }
        }
        return;
    }
    // Ring: cut open by the planet sprite grown by two pixels along rows and columns (a diamond). The original sets the
    // picture's frame only after the cut, so the cut takes the frame the picture was drawn in last: the one of the pass
    // before, or the present one when another planet of the box has shown the same picture in this pass.
    if (p.ring) {
        const std::vector<std::uint8_t> last =
            rasterize(*p.frames[picture_drawn ? frame : (frame + count - 1) % count]);
        const std::vector<std::uint8_t> ring = rasterize(*p.ring);
        const std::int32_t rw = p.ring->size.w;
        const std::int32_t rh = p.ring->size.h;
        std::vector<std::uint8_t> cut(ring.size(), 0);
        const std::int32_t ox = p.corner.x - kPopupRingAt.x;
        const std::int32_t oy = p.corner.y - kPopupRingAt.y;
        for (std::int32_t y = 0; y < ph; ++y) {
            for (std::int32_t x = 0; x < pw; ++x) {
                if (last[static_cast<std::size_t>(y * pw + x)] == 0) {
                    continue;
                }
                for (std::int32_t dy = -kPierceRadius; dy <= kPierceRadius; ++dy) {
                    for (std::int32_t dx = -kPierceRadius; dx <= kPierceRadius; ++dx) {
                        if (std::abs(dx) + std::abs(dy) > kPierceRadius) {
                            continue;
                        }
                        const std::int32_t rx = ox + x + dx;
                        const std::int32_t ry = oy + y + dy;
                        if (rx >= 0 && ry >= 0 && rx < rw && ry < rh) {
                            cut[static_cast<std::size_t>(ry * rw + rx)] = 1;
                        }
                    }
                }
            }
        }
        for (std::int32_t y = 0; y < rh; ++y) {
            for (std::int32_t x = 0; x < rw; ++x) {
                const auto i = static_cast<std::size_t>(y * rw + x);
                if (ring[i] != 0 && cut[i] == 0) {
                    put_clipped(fb, clip, origin.x + kPopupRingAt.x + x, origin.y + kPopupRingAt.y + y, ring[i]);
                }
            }
        }
    }
    // The globe through the shading mask; shaded colours are searched once per mask value and colour.
    std::vector<std::uint8_t> mask;
    if (!p.masks.empty()) {
        const std::size_t mf = std::min<std::size_t>(static_cast<std::size_t>(p.place.frame), p.masks.size() - 1);
        mask = rasterize(*p.masks[mf]);
    }
    const formats::Vga6Palette& palette = surface.palette();
    const ColourFinder finder(palette);
    std::array<std::array<std::int16_t, 256>, 11> cache;
    for (auto& row : cache) {
        row.fill(-1);
    }
    for (std::int32_t y = 0; y < ph; ++y) {
        for (std::int32_t x = 0; x < pw; ++x) {
            const auto i = static_cast<std::size_t>(y * pw + x);
            const std::uint8_t v = planet[i];
            if (v == 0) {
                continue;
            }
            const std::uint8_t mapped = pal.remap[k][v];
            const std::uint8_t m = (!mask.empty() && x < kMaskSide && y < kMaskSide) ? mask[i] : 0;
            std::uint8_t out = mapped;
            if (m != 0) {
                const std::size_t row = std::min<std::size_t>(m, 10);
                if (cache[row][mapped] < 0) {
                    cache[row][mapped] = shaded_index(finder, palette, mapped, m);
                }
                out = static_cast<std::uint8_t>(cache[row][mapped]);
            }
            put_clipped(fb, clip, origin.x + p.corner.x + x, origin.y + p.corner.y + y, out);
        }
    }
}

// Roman numeral of a planet's rank in its system (1..5; larger values fall back to digits).
std::string roman(std::size_t n) {
    static constexpr std::array<std::string_view, 6> kRoman{"", "I", "II", "III", "IV", "V"};
    return n < kRoman.size() ? std::string{kRoman[n]} : std::to_string(n);
}

// A rectangle with its colours scaled to 50 % (the original's colour search, as for the planets) and a bevelled frame.
void draw_darkened_box(Surface& surface, std::int32_t x0, std::int32_t y0, std::int32_t w, std::int32_t h,
                       const render::ClipRect& clip) {
    auto& fb = surface.pixels();
    const std::int32_t x1 = x0 + w - 1;
    const std::int32_t y1 = y0 + h - 1;
    const formats::Vga6Palette& palette = surface.palette();
    const ColourFinder finder(palette);  // its order decides between colours equally near
    std::array<std::int16_t, 256> table;
    table.fill(-1);
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            if (!inside(clip, x, y) || x < 0 || y < 0 || x >= fb.width() || y >= fb.height()) {
                continue;
            }
            const std::uint8_t v = fb.at({x, y});
            if (table[v] < 0) {
                const formats::Vga6& c = palette[v];
                const formats::Vga6 target{static_cast<std::uint8_t>(c.r * (100 - kDarkenPercent) / 100),
                                           static_cast<std::uint8_t>(c.g * (100 - kDarkenPercent) / 100),
                                           static_cast<std::uint8_t>(c.b * (100 - kDarkenPercent) / 100)};
                table[v] = finder.closest(target);
            }
            fb.put({x, y}, static_cast<std::uint8_t>(table[v]));
        }
    }
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            std::uint8_t c = 0;
            if (y == y0 || x == x1) {
                c = (y == y1) ? kFrameOuterLeft : kFrameTopRight;
            } else if (y == y1 || x == x0) {
                c = kFrameOuterLeft;
            } else if (x == x0 + 1 || y == y1 - 1) {
                c = kFrameInnerLeft;
            } else if (y == y0 + 1 || x == x1 - 1) {
                c = kFrameInnerTop;
            } else {
                continue;
            }
            put_clipped(fb, clip, x, y, c);
        }
    }
}

// The hover box: a darkened rectangle (colours scaled to 50 %, nearest in 32..255) with a bevelled frame and the lines.
void draw_info_box(Surface& surface, const StarSystemPopupArt& art, const PopupPlanet& p, render::Point origin,
                   const render::ClipRect& clip) {
    if (!art.fonts || p.info.empty()) {
        return;
    }
    auto& fb = surface.pixels();
    render::TextStyle style;
    style.font = kInfoFont;
    style.colours = kInfoColours;
    style.hspace = kInfoHSpace;
    // The box is as wide as the widest line and as high as the lines plus their gaps.
    std::int32_t widest = 0;
    for (const std::string& line : p.info) {
        widest = std::max(widest, render::text_width(*art.fonts, style, line));
    }
    const auto lines = static_cast<std::int32_t>(p.info.size());
    const auto gap_before = [&](std::int32_t i) {
        return static_cast<std::size_t>(i) < p.info_gaps.size() ? p.info_gaps[static_cast<std::size_t>(i)] : 0;
    };
    std::int32_t gaps = 0;
    for (std::int32_t i = 0; i < lines; ++i) {
        gaps += gap_before(i);
    }
    const std::int32_t w = widest + kInfoWidthExtra;
    const std::int32_t h = 12 + (lines - 1) * kInfoPitch + kInfoHeightExtra + gaps;
    const std::int32_t x0 = origin.x + kInfoBoxAt.x;
    const std::int32_t y0 = origin.y + kInfoBoxAt.y;
    draw_darkened_box(surface, x0, y0, w, h, clip);
    std::int32_t extra = 0;
    for (std::int32_t i = 0; i < lines; ++i) {
        extra += gap_before(i);
        render::draw_text(fb, *art.fonts, style, {x0 + kInfoTextDx, y0 + kInfoTextDy + i * kInfoPitch + extra},
                          p.info[static_cast<std::size_t>(i)], &clip);
    }
}

// The tooltip box of a fleet or gate icon: darkened box at the info box's place, the text in the owner's colour.
void draw_tip(Surface& surface, const StarSystemPopupArt& art, const PopupTip& tip, render::Point origin,
              const render::ClipRect& clip) {
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    render::TextStyle style;
    style.colours = tip.colours;
    const std::int32_t bx = origin.x + kTipBoxAt.x;
    const std::int32_t by = origin.y + kTipBoxAt.y;
    // Gate tip: the text wrapped to the label's width.
    if (tip.kind == PopupTip::Kind::gate) {
        style.font = kGateTipFont;
        style.hspace = kTipHSpace;
        const std::int32_t limit = render::text_width(fonts, style, tip.label) + 2;
        const std::vector<std::string> lines = wrap_paragraph(fonts, style, tip.text, limit);
        const std::int32_t pitch = fonts.faces[style.font].height + fonts.faces[style.font].vspace;
        std::int32_t widest = 0;
        for (const std::string& l : lines) {
            widest = std::max(widest, render::text_width(fonts, style, l));
        }
        draw_darkened_box(surface, bx, by, widest + 13, static_cast<std::int32_t>(lines.size()) * pitch + 5, clip);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            render::draw_text(surface.pixels(), fonts, style,
                              {bx + kGateTipPadX, by + kGateTipPadY + static_cast<std::int32_t>(i) * pitch}, lines[i],
                              &clip);
        }
        return;
    }
    // Fleet or monster tip: title and indented count lines.
    style.font = kTipFont;
    style.hspace = kTipHSpace;
    const std::int32_t height = fonts.faces[style.font].height;
    const std::int32_t pitch = height + 1;
    std::int32_t widest = render::text_width(fonts, style, tip.title);
    for (const std::string& l : tip.lines) {
        widest = std::max(widest, render::text_width(fonts, style, l) + kTipIndent);
    }
    const auto rows = static_cast<std::int32_t>(tip.lines.size()) + 1;
    const std::int32_t h = tip.kind == PopupTip::Kind::monster ? height : rows * pitch;
    draw_darkened_box(surface, bx, by, widest + 10, h + 5, clip);
    const std::int32_t tx = origin.x + kTipTextAt.x;
    const std::int32_t ty = origin.y + kTipTextAt.y;
    render::draw_text(surface.pixels(), fonts, style, {tx, ty}, tip.title, &clip);
    for (std::size_t i = 0; i < tip.lines.size(); ++i) {
        render::draw_text(surface.pixels(), fonts, style,
                          {tx + kTipIndent, ty + (static_cast<std::int32_t>(i) + 1) * pitch}, tip.lines[i], &clip);
    }
}

// The corner brackets: the 35x35 picture (7 frames, a pulse) centred on the planet. Its values 73..81 are replaced by
// the owner's ramp (colour base + value - 73, colour 0 keeps them) or, for a planet without colony, by 6 + value - 73.
void draw_brackets(Surface& surface, const StarSystemPopupArt& art, const PopupPlanet& p, render::Point origin,
                   const render::ClipRect& clip, std::uint32_t frame) {
    if (art.brackets.empty() || p.kind == 1) {  // an asteroid field gets no brackets
        return;
    }
    const render::Sprite& sprite = *art.brackets[frame % art.brackets.size()];
    const std::vector<std::uint8_t> pic = rasterize(sprite);
    const EmpireInk ink(surface.palette(), kMapEmpires, p.bracket_colour);
    const std::int32_t w = sprite.size.w;
    const std::int32_t h = sprite.size.h;
    const render::Rect place = popup_planet_brackets(p, origin, sprite.size);
    const std::int32_t x0 = place.x;
    const std::int32_t y0 = place.y;
    for (std::int32_t y = 0; y < h; ++y) {
        for (std::int32_t x = 0; x < w; ++x) {
            std::uint8_t v = pic[static_cast<std::size_t>(y * w + x)];
            if (v == 0) {
                continue;
            }
            if (v >= kBracketFirstValue && v < kBracketFirstValue + 9) {
                v = ink(p.bracket_base + (v - kBracketFirstValue));
            }
            put_clipped(surface.pixels(), clip, x0 + x, y0 + y, v);
        }
    }
}

// One line of a justified paragraph: the surplus to `width` goes into the gaps, an equal share each and the remainder
// one pixel each to the first gaps (verified on the description paragraph of a capture).
void draw_justified(render::Framebuffer8& fb, const render::FontSet& fonts, const render::TextStyle& style,
                    render::Point at, const std::string& line, std::int32_t width, const render::ClipRect& clip) {
    const std::int32_t natural = render::text_width(fonts, style, line);
    const auto gaps = static_cast<std::int32_t>(std::count(line.begin(), line.end(), ' '));
    if (gaps == 0 || natural >= width) {
        render::draw_text(fb, fonts, style, at, line, &clip);
        return;
    }
    const std::int32_t extra = width - natural;
    const std::int32_t base = extra / gaps;
    const std::int32_t remainder = extra % gaps;
    const std::int32_t space = render::text_width(fonts, style, " ");
    std::int32_t x = at.x;
    std::int32_t gap = 0;
    std::size_t from = 0;
    while (from <= line.size()) {
        const std::size_t to = std::min(line.find(' ', from), line.size());
        const std::string word = line.substr(from, to - from);
        render::draw_text(fb, fonts, style, {x, at.y}, word, &clip);
        x += render::text_width(fonts, style, word);
        if (to == line.size()) {
            break;
        }
        x += space + base + (gap < remainder ? 1 : 0);
        ++gap;
        from = to + 1;
    }
}

// The format with its "%s" replaced by the name.
std::string format_title(std::string_view format, std::string_view name) {
    std::string out{format};
    if (const auto at = out.find("%s"); at != std::string::npos) {
        out.replace(at, 2, name);
    }
    return out;
}

// A message with one "%d" or "%2d" (width 2, space padded) for a count.
std::string format_count(std::string_view format, std::int32_t count) {
    std::string out{format};
    for (const std::string_view spec : {"%2d", "%d"}) {
        if (const auto at = out.find(spec); at != std::string::npos) {
            out.replace(at, spec.size(), spec == "%2d" ? std::format("{:2}", count) : std::to_string(count));
            break;
        }
    }
    return out;
}

// Pictures and texts of the panel that names the monster guarding an unexplored system.
Expected<StarSystemPopupArt::GuardPanel, std::string> load_guard_panel(Assets& assets, std::uint16_t star) {
    auto frame = assets.sprite(kPanelArchive, 0);
    auto picture = assets.sprite(kPanelArchive, kGuardPictureFirst + star % 5U);
    auto e = assets.e_strings();
    auto text = assets.main_text(kGuardTextEntry);
    if (!frame || !picture || !e || !text) {
        return Unexpected<std::string>{!frame     ? frame.error()
                                       : !picture ? picture.error()
                                       : !e       ? e.error()
                                                  : text.error()};
    }
    const auto title = (*e)->at(kEGuardName);
    return StarSystemPopupArt::GuardPanel{.frame = *frame,
                                          .picture = *picture,
                                          .title = title ? std::string{*title} : std::string{},
                                          .text = std::move(*text)};
}

// Draws the guard panel: emptied frame, picture, title, centred text.
void draw_guard_panel(Surface& surface, const StarSystemPopupArt& art, render::Point origin,
                      const render::ClipRect& clip) {
    const auto& panel = art.guard;
    const render::Point at{origin.x + kGuardPanelAt.x, origin.y + kGuardPanelAt.y};
    for (std::int32_t y = 3; y <= panel.frame->size.h - 3; ++y) {
        for (std::int32_t x = 3; x <= panel.frame->size.w - 3; ++x) {
            put_clipped(surface.pixels(), clip, at.x + x, at.y + y, 0);
        }
    }
    surface.draw(*panel.frame, at);
    surface.draw(*panel.picture, {at.x + kGuardPictureAt.x, at.y + kGuardPictureAt.y});
    if (!art.fonts) {
        return;
    }
    render::TextStyle style;
    style.font = 1;
    style.colours = kGuardColours;
    render::draw_text(
        surface.pixels(), *art.fonts, style,
        {at.x + kGuardTitleAt.x - render::text_width(*art.fonts, style, panel.title) / 2, at.y + kGuardTitleAt.y},
        panel.title, &clip);
    std::int32_t y = at.y + kGuardTextAt.y;
    for (const std::string& line : wrap_paragraph(*art.fonts, style, panel.text, kGuardTextWidth)) {
        const std::int32_t width = render::text_width(*art.fonts, style, line);
        render::draw_text(surface.pixels(), *art.fonts, style,
                          {at.x + kGuardTextAt.x + (kGuardTextWidth - width) / 2, y}, line, &clip);
        y += kGuardTextPitch;
    }
}

// A text of the game by number, or why it is missing.
Expected<std::string, std::string> h_string(const formats::StringTable& table, std::size_t number) {
    auto s = table.at(number);
    if (!s) {
        return Unexpected<std::string>{s.error().message};
    }
    return std::string{*s};
}

}  // namespace

render::Point popup_origin(render::Point star_screen) noexcept {
    constexpr std::int32_t kLeft = 22;
    constexpr std::int32_t kTop = 22;
    constexpr std::int32_t kRight = 527 - 347;
    constexpr std::int32_t kBottom = 421 - 273;
    if (star_screen.x < 253 && star_screen.y < 200) {
        return {kRight, kBottom};
    }
    if (star_screen.x < 253 && star_screen.y > 200) {
        return {kRight, kTop};
    }
    if (star_screen.x > 253 && star_screen.y < 200) {
        return {kLeft, kBottom};
    }
    return {kLeft, kTop};
}

OrbitPlacement orbit_placement(std::uint32_t star, std::uint32_t orbit, std::uint32_t stardate_x10) noexcept {
    const std::size_t o = std::min<std::size_t>(orbit, kOrbitRadii.size() - 1);
    const auto numerator = static_cast<std::int64_t>(star * 7U + stardate_x10) * 0x14bf;
    const std::int64_t divisor = static_cast<std::int64_t>(orbit) * 100 + 0x96 + star;
    const auto angle = static_cast<std::int32_t>((numerator / divisor) % 360);
    const std::int32_t c = scaled_sine(angle + 90, kOrbitRadii[o].first) + 5;
    const std::int32_t s = scaled_sine(angle, kOrbitRadii[o].second) - 5;
    OrbitPlacement p;
    p.dx = round_tenths(c);
    p.dy = -round_tenths(s);
    p.frame = (angle * 32 + 192) / 360;
    if (p.frame == 32) {
        p.frame = 0;
    }
    return p;
}

std::int32_t stack_leftover_count(std::string_view previous_text) noexcept {
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < 4 && i < previous_text.size(); ++i) {
        v |= static_cast<std::uint32_t>(static_cast<unsigned char>(previous_text[i])) << (8 * i);
    }
    return static_cast<std::int32_t>(v);
}

Expected<std::shared_ptr<const StarSystemPopupArt>, std::string> load_star_system_popup_art(
    Assets& assets, const sim::StarSystemView& view, PopupLayout layout, const PopupOptions& options) {
    auto art = std::make_shared<StarSystemPopupArt>();
    art->running = assets.running_frames();
    art->layout = layout;
    art->ring_cut_now = layout == PopupLayout::leaders || options.ring_cut_now;
    const bool embedded = layout == PopupLayout::leaders;
    art->new_colours =
        is_new_colour(view.viewer_colour) ||
        std::ranges::any_of(view.fleets, [](const auto& f) { return f.picture >= sim::kFirstNewPicture; }) ||
        std::ranges::any_of(view.slots, [](const auto& s) { return is_new_colour(s.owner_colour); });
    const auto map_colours = map_empire_palette(assets);
    if (!map_colours) {
        return Unexpected<std::string>{map_colours.error()};
    }
    art->explored = view.explored;
    auto fonts = assets.fonts();
    if (!fonts) {
        return Unexpected<std::string>{fonts.error()};
    }
    art->fonts = *fonts;
    auto strings = assets.h_strings();
    if (!strings) {
        return Unexpected<std::string>{strings.error()};
    }
    if (!embedded) {
        // The box's frame and the pressed CLOSE button (the leaders screen has its own).
        auto frame = assets.sprite(kArchive, kFrameEntry);
        if (!frame) {
            return Unexpected<std::string>{frame.error()};
        }
        art->frame = *frame;
        if (auto pressed = assets.sprite(kArchive, kCloseEntry, 1)) {
            art->close_pressed = *pressed;
        } else {
            OPENMOO2_LOG_WARN("ui", "star system box: no picture of the pressed button: {}", pressed.error());
        }
    }
    // Title: the given one, the star's name once it is known, else "unexplored".
    if (embedded) {
        // no title on the leaders screen
    } else if (!options.title_override.empty()) {
        art->title = options.title_override;
    } else if (view.explored || view.owner_known || view.monster_guard) {
        auto fmt = h_string(**strings, kTitleFormat);
        if (!fmt) {
            return Unexpected<std::string>{fmt.error()};
        }
        art->title = format_title(*fmt, view.name);
    } else {
        auto t = h_string(**strings, kTitleUnexplored);
        if (!t) {
            return Unexpected<std::string>{t.error()};
        }
        art->title = *t;
    }
    if (!view.explored) {
        OPENMOO2_LOG_DEBUG("ui", "star system box: star {} is unexplored and the leaders screen shows nothing",
                           view.star);
        if (embedded) {  // the leaders screen leaves the box empty (the system cannot be viewed)
            return std::shared_ptr<const StarSystemPopupArt>{std::move(art)};
        }
        if (view.monster_guard) {
            auto panel = load_guard_panel(assets, view.star);
            if (!panel) {
                return Unexpected<std::string>{panel.error()};
            }
            OPENMOO2_LOG_DEBUG("ui", "star system box: star {} is unexplored, monster guard panel", view.star);
            art->guard = std::move(*panel);
            return std::shared_ptr<const StarSystemPopupArt>{std::move(art)};
        }
        // An unexplored star gets a description of its class.
        auto d = h_string(**strings, kDescriptionFirst + view.star_class);
        if (!d) {
            return Unexpected<std::string>{d.error()};
        }
        art->description = *d;
        OPENMOO2_LOG_DEBUG("ui", "star system box: star {} is unexplored, description of class {}", view.star,
                           view.star_class);
        return std::shared_ptr<const StarSystemPopupArt>{std::move(art)};
    }
    if (view.wormhole) {
        // The line at the bottom right (docs/re/star-system-popup.md "Star special line"): a message with the other
        // end's name when the viewer explored it, else a plain one.
        auto line = h_string(**strings, view.wormhole_end_explored ? kHWormholeKnown : kHWormholeUnknown);
        if (!line) {
            return Unexpected<std::string>{line.error()};
        }
        art->special_line = view.wormhole_end_explored ? format_title(*line, view.wormhole_end_name) : *line;
    }
    // Sun and corner brackets.
    auto sun = assets.sprite(kArchive, kSunEntry + view.star_class);
    if (!sun) {
        return Unexpected<std::string>{sun.error()};
    }
    art->sun = *sun;
    if (auto pic = assets.picture(kArchive, kBracketEntry)) {
        for (std::size_t f = 0; f < (*pic)->frame_count; ++f) {
            if (auto bracket = assets.sprite(kArchive, kBracketEntry, f)) {
                art->brackets.push_back(*bracket);
            }
        }
    }
    // Names used by the hover texts; without them the lines stay empty.
    std::shared_ptr<const formats::StringTable> estrings;
    if (auto e = assets.e_strings()) {
        estrings = *e;
    } else {
        OPENMOO2_LOG_WARN("ui", "star system box: the names for the hover texts are missing: {}", e.error());
    }
    const auto text = [](const std::shared_ptr<const formats::StringTable>& t, std::size_t n) -> std::string {
        if (!t) {
            return {};
        }
        auto r = t->at(n);
        return r ? std::string{*r} : std::string{};
    };
    std::shared_ptr<const std::vector<std::string>> names;
    if (auto t = assets.shown_tech_names()) {
        names = *t;
    } else {
        OPENMOO2_LOG_WARN("ui", "star system box: the technology names are missing: {}", t.error());
    }
    const auto name_at = [&](std::size_t n) -> std::string { return names && n < names->size() ? (*names)[n] : ""; };
    const auto count_line = [&](std::size_t number, std::int32_t count) {
        auto fmt = h_string(**strings, number);
        return fmt ? format_count(*fmt, count) : std::string{};
    };
    {
        // The strip: icon x = 18 + the widths (+3 each) of all earlier fleets of the list; a second fleet of the same
        // owner moves that owner's icon to the later position (the table slot is overwritten).
        std::array<std::optional<PopupIcon>, 32> slots{};  // by owner code, also of a game with 13 empires
        std::int32_t advance = 0;
        for (const sim::SystemFleet& f : view.fleets) {
            auto sprite = marker_sprite(assets, kArchive, kShipIconEntry, f.picture, 0, *map_colours, kMapEmpires);
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            PopupIcon icon;
            icon.owner = f.owner;
            icon.colour = f.picture;
            icon.sprite = *sprite;
            icon.frames.push_back(*sprite);
            const auto empire = sim::picture_colour(f.picture);
            const std::size_t like = empire ? EmpireInk(*map_colours, kMapEmpires, *empire).row() : f.picture;
            if (auto pic = assets.picture(kArchive, kShipIconEntry + like)) {
                for (std::size_t k = 1; k < (*pic)->frame_count; ++k) {
                    auto icon_frame =
                        marker_sprite(assets, kArchive, kShipIconEntry, f.picture, k, *map_colours, kMapEmpires);
                    if (!icon_frame) {
                        return Unexpected<std::string>{icon_frame.error()};
                    }
                    icon.frames.push_back(*icon_frame);
                }
            }
            icon.corner = {kShipIconX + advance, (kShipIconBarHeight - (*sprite)->size.h) / 2 + kShipIconBarTop};
            if (embedded) {
                icon.corner = {kLeadersShipIconX + advance, kLeadersShipIconBottom - (*sprite)->size.h};
            }
            icon.field = {icon.corner.x, icon.corner.y, (*sprite)->size.w + 1, (*sprite)->size.h + 1};
            advance += (*sprite)->size.w + kShipIconGap;
            PopupTip tip;
            if (!empire) {
                tip.kind = PopupTip::Kind::monster;
                tip.title = f.head_name;
                tip.colours.fill(kMonsterTextColours[1]);
                tip.colours[0] = kMonsterTextColours[0];
            } else {
                const EmpireInk ink(*map_colours, kMapEmpires, *empire);
                const std::uint8_t base = kColourBase[ink.row()];
                tip.colours.fill(ink(base + 5));
                tip.colours[0] = ink(base);
                auto fmt = h_string(**strings, kHFleetTitle);
                if (!fmt) {
                    return Unexpected<std::string>{fmt.error()};
                }
                tip.title = format_title(*fmt, f.owner < view.races.size() ? view.races[f.owner] : std::string{});
                // The original formats every line into one buffer; the plural colony ship line reads its "count" from
                // the buffer's first bytes (see stack_leftover_count), so the previous text is tracked.
                std::string previous = tip.title;
                for (std::size_t c = 0; c < f.counts.by_hull.size(); ++c) {
                    const std::int32_t n = f.counts.by_hull[c];
                    if (n > 0) {
                        tip.lines.push_back(
                            std::format("{:2} {}", n, name_at((n == 1 ? kHullNameSingular : kHullNamePlural) + c)));
                        previous = tip.lines.back();
                    }
                }
                if (f.counts.colony_ships > 0) {
                    const bool leftover = options.colony_ship_stack_leftover && f.counts.colony_ships != 1;
                    tip.lines.push_back(count_line(kHColonyShip + (f.counts.colony_ships == 1 ? 0 : 1),
                                                   leftover ? stack_leftover_count(previous) : f.counts.colony_ships));
                }
                if (f.counts.outpost_ships > 0) {
                    tip.lines.push_back(
                        count_line(kHColonyShip + 2 + (f.counts.outpost_ships == 1 ? 0 : 1), f.counts.outpost_ships));
                }
                if (f.counts.transports > 0) {
                    tip.lines.push_back(
                        count_line(kHColonyShip + 4 + (f.counts.transports == 1 ? 0 : 1), f.counts.transports));
                }
            }
            icon.tip = std::move(tip);
            if (f.owner < slots.size()) {
                slots[f.owner] = std::move(icon);
            }
        }
        for (auto& icon : slots) {
            if (icon) {
                art->ships.push_back(std::move(*icon));
            }
        }
        if (view.races.size() > kDataColours) {
            fit_ship_strip(art->ships, (view.gate_second  ? kStripBesideGates.at(view.gate_first ? 1 : 0)
                                        : view.gate_first ? kStripBesideGates[0]
                                                          : kStripEnd) +
                                           (embedded ? kLeadersGateShift.x : 0));
        }
        // The gates: the first kind (star byte +0x3F) names the empires of its bit field by race, the second (+0x40) by
        // leader; the mouse field of a gate sits 12 pixels further left when an earlier gate exists.
        const EmpireInk viewer_ink(*map_colours, kMapEmpires, view.viewer_colour);
        const std::uint8_t viewer_base = kColourBase[viewer_ink.row()];
        std::int32_t field_right = kGateFieldRight;
        const auto add_gate = [&](bool present, std::size_t entry, std::int32_t dx, std::int32_t dy, std::size_t label,
                                  sim::EmpireMask bits,
                                  const std::vector<std::string>& owners) -> Expected<bool, std::string> {
            if (!present) {
                return true;
            }
            auto sprite = assets.sprite(kArchive, entry);
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            PopupIcon icon{.owner = 0, .sprite = *sprite, .corner = {kGateAt.x + dx, kGateAt.y + dy}};
            if (embedded) {
                icon.corner.x += kLeadersGateShift.x;
                icon.corner.y += kLeadersGateShift.y;
            }
            icon.frames.push_back(*sprite);
            icon.field = {field_right - 12, kGateFieldTop, kGateFieldWidth, kGateFieldHeight};
            if (embedded) {
                icon.field.x += kLeadersGateFieldShift.x;
                icon.field.y += kLeadersGateFieldShift.y;
            }
            field_right -= 12;
            auto fmt = h_string(**strings, label);
            if (!fmt) {
                return Unexpected<std::string>{fmt.error()};
            }
            PopupTip tip;
            tip.kind = PopupTip::Kind::gate;
            tip.label = *fmt;
            tip.text = *fmt;
            std::string joined;
            for (std::size_t k = 0; k < owners.size(); ++k) {
                if (((bits >> k) & 1U) != 0) {
                    joined += owners[k] + ", ";
                }
            }
            tip.text += joined;
            tip.text.erase(tip.text.size() >= 2 ? tip.text.size() - 2 : 0);
            tip.text += ")";
            tip.colours.fill(viewer_ink(viewer_base + 6));
            tip.colours[0] = viewer_ink(viewer_base);
            icon.tip = std::move(tip);
            art->gates.push_back(std::move(icon));
            return true;
        };
        if (auto r =
                add_gate(view.gate_first, kGateFirstEntry, 0, 0, kHGateLabel + 2, view.gate_first_empires, view.races);
            !r) {
            return Unexpected<std::string>{r.error()};
        }
        if (auto r = add_gate(view.gate_second, kGateSecondEntry, view.gate_first ? -12 : 0, 1, kHGateLabel + 3,
                              view.gate_second_empires, view.leaders);
            !r) {
            return Unexpected<std::string>{r.error()};
        }
    }
    // Special buildings are listed only for a viewer who is present in the system.
    const bool details = sim::sees_buildings(view);
    std::size_t rank = 0;
    // The original swaps width and height in the sun's centring.
    art->sun_corner = {(kPopupSize.w - (*sun)->size.h) / 2, (kPopupSize.h - (*sun)->size.w) / 2};

    // One entry per occupied orbit: pictures, marker, hover lines.
    for (std::size_t s = 0; s < view.slots.size(); ++s) {
        const sim::SystemSlot& slot = view.slots[s];
        if (!slot.present) {
            continue;
        }
        ++rank;
        PopupPlanet p;
        p.orbit = static_cast<std::uint8_t>(s);
        p.kind = slot.kind;
        p.place = orbit_placement(view.star, static_cast<std::uint32_t>(s), view.stardate_x10);
        const std::size_t size = std::min<std::size_t>(slot.size, 4);
        p.dim = kPlanetDims[p.kind == 2 ? 4 : size];
        p.corner = {kPopupPlanetBase.x + p.place.dx - p.dim / 2, kPopupPlanetBase.y + p.place.dy - p.dim / 2};
        std::size_t entry = 0;
        if (p.kind == 1) {
            entry = kAsteroidEntry;
        } else if (p.kind == 2) {
            entry = kGasGiantEntry;
        } else {
            entry = kPlanetEntry + 5U * std::min<std::size_t>(slot.planet_type, 9) + size;
        }
        auto pic = assets.picture(kArchive, entry);
        if (!pic) {
            return Unexpected<std::string>{pic.error()};
        }
        p.picture = *pic;
        if (p.kind == 1) {
            auto sprite = assets.sprite(kArchive, entry, std::min<std::size_t>(s, (*pic)->frame_count - 1U));
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            p.frames.push_back(*sprite);
            // The field adds the colours of the planet picture its stored climate and size stand for, although that
            // picture is never drawn (#263): they shift the reduced colours of the other planets.
            auto colours =
                assets.picture(kArchive, kPlanetEntry + 5U * std::min<std::size_t>(slot.planet_type, 9) + size);
            if (!colours) {
                return Unexpected<std::string>{colours.error()};
            }
            p.picture = *colours;
        } else {
            for (std::size_t f = 0; f < (*pic)->frame_count; ++f) {
                auto sprite = assets.sprite(kArchive, entry, f);
                if (!sprite) {
                    return Unexpected<std::string>{sprite.error()};
                }
                p.frames.push_back(*sprite);
            }
            const std::size_t mask_entry = kMaskEntry + (p.kind == 2 ? 4 : size);
            auto mpic = assets.picture(kArchive, mask_entry);
            if (!mpic) {
                return Unexpected<std::string>{mpic.error()};
            }
            for (std::size_t f = 0; f < (*mpic)->frame_count; ++f) {
                auto sprite = assets.sprite(kArchive, mask_entry, f);
                if (!sprite) {
                    return Unexpected<std::string>{sprite.error()};
                }
                p.masks.push_back(*sprite);
            }
            auto ring = assets.sprite(kArchive, kRingEntry + s);
            if (!ring) {
                return Unexpected<std::string>{ring.error()};
            }
            p.ring = *ring;
        }
        // Colony or outpost marker at the planet's corner.
        if (slot.colony != sim::kNoColony) {
            auto marker = empire_sprite(assets, kArchive, slot.outpost ? kOutpostMarkerEntry : kColonyMarkerEntry, 1,
                                        slot.owner_colour, 0, *map_colours, kMapEmpires);
            if (!marker) {
                return Unexpected<std::string>{marker.error()};
            }
            p.marker = *marker;
            p.marker_colour = slot.owner_colour;
            std::int32_t mx = p.corner.x;
            std::int32_t my = p.corner.y;
            if (p.kind == 1) {
                mx += p.dim / 2;
                my += p.dim / 2;
            }
            p.marker_corner = {mx - (*marker)->size.w + (slot.outpost ? 0 : 2), my};
        }
        // The lines of the hover box.
        {
            const std::shared_ptr<const formats::StringTable>& hs = *strings;
            const auto number = [](std::string f, long a, long b = 0) {
                std::string out;
                std::size_t k = 0;
                long args[2] = {a, b};
                std::size_t n = 0;
                for (; k < f.size(); ++k) {
                    if (f[k] == '%' && k + 1 < f.size() && f[k + 1] == 'd') {
                        out += std::to_string(args[n < 2 ? n : 1]);
                        ++n;
                        ++k;
                    } else {
                        out += f[k];
                    }
                }
                return out;
            };
            if (p.kind == 1) {
                p.info.push_back(text(hs, kHAsteroid));
            } else if (p.kind == 2) {
                p.info.push_back(text(hs, kHGasGiant));
            } else {
                std::string name = view.name + " " + roman(rank);
                if (slot.colony != sim::kNoColony) {
                    name += " (" + slot.owner_race;
                    name += slot.outpost ? text(hs, kHOutpost) : std::string{")"};
                }
                p.info.push_back(name);
                p.info.push_back(text(estrings, kESize[size]) + ", " +
                                 text(estrings, kEClimate[std::min<std::size_t>(slot.planet_type, 9)]));
                p.info.push_back(slot.colony == sim::kNoColony
                                     ? number(text(hs, kHMaxPop), slot.max_population)
                                     : number(text(hs, kHPop), slot.population, slot.max_population));
                const std::string richness = text(estrings, kERichness[std::min<std::size_t>(slot.richness, 4)]);
                p.info.push_back(slot.gravity == 1
                                     ? richness
                                     : richness + ", " +
                                           text(estrings, kEGravity[std::min<std::size_t>(slot.gravity, 2)]));
                // Special buildings (listed only when the viewer has a colony or a ship here, or sees everything),
                // then the planet's special; a special without buildings above it gets 4 extra pixels.
                bool buildings_shown = false;
                if (details && slot.colony != sim::kNoColony) {
                    for (const std::uint8_t id : slot.special_buildings) {
                        const std::size_t at = kBuildingNameFirst + id;
                        p.info.push_back(names && at < names->size() ? (*names)[at] : std::string{});
                        p.info_gaps.resize(p.info.size() - 1, 0);
                        p.info_gaps.push_back(buildings_shown ? 0 : kBuildingGap);
                        buildings_shown = true;
                    }
                }
                if (slot.special != 0 && slot.special != 11) {
                    p.info.push_back(text(estrings, kESpecialFirst + slot.special));
                    p.info_gaps.resize(p.info.size() - 1, 0);
                    p.info_gaps.push_back(buildings_shown ? 0 : kSpecialGap);
                }
            }
            if (slot.colony != sim::kNoColony) {
                p.bracket_base = kColourBase[EmpireInk(*map_colours, kMapEmpires, slot.owner_colour).row()];
                p.bracket_colour = slot.owner_colour;
            }
        }
        p.own = slot.own;
        p.colony = slot.colony;
        art->planets.push_back(std::move(p));
    }
    // The sun is drawn over the planets when orbit 1 stands behind it.
    for (const PopupPlanet& p : art->planets) {
        if (p.orbit == 0) {
            const std::int32_t f = p.place.frame;
            art->sun_after_planets = (f >= 0 && f <= 2) || (f > 11 && f < 16);
        }
    }
    std::stable_sort(art->planets.begin(), art->planets.end(),
                     [](const PopupPlanet& a, const PopupPlanet& b) { return a.corner.y < b.corner.y; });
    OPENMOO2_LOG_DEBUG("ui", "star system box: star {}: {} planets, {} fleet icons, {} gates, details {}", view.star,
                       art->planets.size(), art->ships.size(), art->gates.size(), details);
    return std::shared_ptr<const StarSystemPopupArt>{std::move(art)};
}

std::vector<std::string> wrap_paragraph(const render::FontSet& fonts, const render::TextStyle& style,
                                        std::string_view text, std::int32_t max_width) {
    std::vector<std::string> lines;
    std::string line;
    std::int32_t width = 0;
    // Byte by byte: a line breaks at the last space before it gets too wide, or inside a word without one.
    std::int32_t last_space = -1;  // index in `line` of the last break candidate
    const auto advance = [&](char c) {
        const std::array<std::uint8_t, 1> one{static_cast<std::uint8_t>(c)};
        return render::text_width(fonts, style, std::span<const std::uint8_t>{one});
    };
    for (const char c : text) {
        if (c == '\n' || c == '\r') {
            lines.push_back(line);
            line.clear();
            width = 0;
            last_space = -1;
            continue;
        }
        if (static_cast<unsigned char>(c) < 0x20 && c != '\t') {
            continue;
        }
        const char ch = c == '\t' ? ' ' : c;
        const std::int32_t w = advance(ch);
        if (ch != ' ' && width + w > max_width) {
            if (last_space >= 0) {
                std::string rest = line.substr(static_cast<std::size_t>(last_space) + 1);
                line.erase(static_cast<std::size_t>(last_space));
                lines.push_back(line);
                line = rest;
            } else {
                lines.push_back(line);
                line.clear();
            }
            width = 0;
            for (const char r : line) {
                width += advance(r);
            }
            last_space = -1;
        }
        if (ch == ' ') {
            if (line.empty()) {
                continue;
            }
            last_space = static_cast<std::int32_t>(line.size());
        }
        line.push_back(ch);
        width += w;
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    for (std::string& l : lines) {
        while (l.size() > 1 && l.back() == ' ') {
            l.pop_back();
        }
    }
    return lines;
}

void popup_planet_colours(const StarSystemPopupArt& art, formats::Vga6Palette& palette) {
    build_planet_palette(art.planets, palette);
}

std::array<std::uint8_t, 256> planet_colours_beside_empires(const formats::PalettePart& part,
                                                            formats::Vga6Palette& palette) {
    if (part.colours.size() <= kMapSpareFirst - kPlanetPaletteFirst) {  // all of them have room below the empires'
        std::array<std::uint8_t, 256> entries{};
        for (std::size_t v = 0; v < entries.size(); ++v) {
            entries[v] = static_cast<std::uint8_t>(v);
        }
        for (std::size_t i = 0; i < part.colours.size() && part.start + i < entries.size(); ++i) {
            entries[part.start + i] = static_cast<std::uint8_t>(kPlanetPaletteFirst + i);
            palette[kPlanetPaletteFirst + i] = part.colours[i];
        }
        return entries;
    }
    auto picture = std::make_shared<formats::Picture>();
    picture->palette = part;
    std::vector<PopupPlanet> planet(1);
    planet.front().picture = std::move(picture);
    return build_planet_palette(planet, palette).remap.front();
}

void draw_star_system_popup(Surface& surface, const StarSystemPopupArt& art, render::Point origin,
                            std::uint32_t frame_counter, const PopupHover& hover, const PopupFirstPass& first) {
    const std::optional<render::ClipRect> saved_clip = surface.clip();
    const render::ClipRect clip = art.layout == PopupLayout::leaders ? render::ClipRect{0, 0, 639, 479} : kPopupClip;
    surface.set_clip(clip);
    auto& fb = surface.pixels();
    if (art.frame) {
        surface.draw(*art.frame, origin);
    }
    if (art.explored) {
        formats::Vga6Palette palette = surface.palette();
        if (art.new_colours) {
            add_empire_colours(palette, kMapEmpires);
        }
        const PlanetPalette pal = build_planet_palette(art.planets, palette);
        surface.set_palette(palette);
        // Explored: sun, planets, markers, hover boxes, fleet and gate icons.
        const auto draw_sun = [&] {
            if (art.sun && art.layout == PopupLayout::leaders) {
                surface.draw(*art.sun, kLeadersSunAt);
            } else if (art.sun) {
                surface.draw(*art.sun, {origin.x + art.sun_corner.x, origin.y + art.sun_corner.y});
            }
        };
        if (art.fonts && !art.special_line.empty()) {
            render::TextStyle style;
            style.font = kSpecialLineFont;
            style.colours.fill(kSpecialLineColour);
            style.colours[0] = kSpecialLineColour0;
            const std::int32_t width = render::text_width(*art.fonts, style, art.special_line);
            render::Point at{};
            if (art.layout == PopupLayout::leaders) {
                at = {kSpecialLineLeadersRight + 1 - width, kSpecialLineLeadersY};
            } else {
                at = {origin.x + kSpecialLineRight + 1 - width,
                      origin.y + kSpecialLineBottom - (art.fonts->faces[style.font].height + 1) - 2};
            }
            render::draw_text(fb, *art.fonts, style, at, art.special_line, &clip);
        }
        if (!art.sun_after_planets) {
            draw_sun();
        }
        for (std::size_t k = 0; k < art.planets.size() && !first.no_planets; ++k) {
            const auto same_picture = [&](const PopupPlanet& p) {
                return p.kind != 1 && !p.frames.empty() && !art.planets[k].frames.empty() &&
                       p.frames.front() == art.planets[k].frames.front();
            };
            const auto here = art.planets.begin() + static_cast<std::ptrdiff_t>(k);
            // On the leaders screen and in the choice of a target the cut has the present frame (verified with
            // captures; the cause is not known).
            const bool picture_drawn = art.ring_cut_now || std::any_of(art.planets.begin(), here, same_picture);
            draw_planet(surface, pal, k, art.planets[k], origin, frame_counter, picture_drawn, clip);
        }
        if (art.sun_after_planets) {
            draw_sun();
        }
        for (const PopupPlanet& p : art.planets) {
            if (p.marker) {
                surface.draw(*p.marker, {origin.x + p.marker_corner.x, origin.y + p.marker_corner.y});
                draw_empire_sign(surface,
                                 {origin.x + p.marker_corner.x + p.marker->size.w, origin.y + p.marker_corner.y},
                                 p.marker_colour);
            }
        }
        if (hover.planet && *hover.planet < art.planets.size()) {
            draw_brackets(surface, art, art.planets[*hover.planet], origin, clip,
                          access_look().calm ? 0U : hover.bracket_frame);
            draw_info_box(surface, art, art.planets[*hover.planet], origin, clip);
        }
        // A fleet icon under the pointer gets its tooltip first, then plays its frames; the others show frame 0.
        const std::vector<PopupIcon>& ships = first.fleets != nullptr ? first.fleets->ships : art.ships;
        for (std::size_t k = 0; k < ships.size(); ++k) {
            const PopupIcon& icon = ships[k];
            const bool hot = hover.ship && *hover.ship == k;
            if (hot && icon.tip) {
                draw_tip(surface, art, *icon.tip, origin, clip);
            }
            const bool plays = hot && !icon.frames.empty() && !access_look().calm;
            const render::Sprite& sprite = plays ? *icon.frames[hover.icon_frame % icon.frames.size()] : *icon.sprite;
            const render::Point at{origin.x + icon.corner.x, origin.y + icon.corner.y};
            surface.draw(sprite, at);
            if (hot) {
                draw_held_mark(surface, {at.x, at.y, sprite.size.w, sprite.size.h});
            }
            draw_picture_sign(surface, {origin.x + icon.corner.x + 1, origin.y + icon.corner.y + 1}, icon.colour);
        }
        for (const PopupIcon& icon : art.gates) {
            surface.draw(*icon.sprite, {origin.x + icon.corner.x, origin.y + icon.corner.y});
        }
        if (hover.gate && *hover.gate < art.gates.size() && art.gates[*hover.gate].tip) {
            draw_tip(surface, art, *art.gates[*hover.gate].tip, origin, clip);
        }
        // Unexplored: the guard panel or the description.
    } else if (art.guard.frame && art.guard.picture) {
        draw_guard_panel(surface, art, origin, clip);
    } else if (art.fonts && !art.description.empty()) {
        render::TextStyle style;
        style.font = kDescriptionFont;
        style.colours = kTitleColours;
        const std::vector<std::string> lines = wrap_paragraph(*art.fonts, style, art.description, kDescriptionWidth);
        const auto count = static_cast<std::int32_t>(lines.size());
        // The paragraph counts one row more than its lines: four lines start one pixel higher than in the middle.
        const std::int32_t top =
            origin.y + kDescriptionAreaTop + (kDescriptionAreaHeight - count * kDescriptionPitch - 1) / 2;
        for (std::int32_t i = 0; i < count; ++i) {
            const render::Point at{origin.x + kDescriptionLeft, top + i * kDescriptionPitch};
            const std::string& text = lines[static_cast<std::size_t>(i)];
            if (i + 1 < count) {
                draw_justified(fb, *art.fonts, style, at, text, kDescriptionWidth, clip);
            } else {  // the last line stays left aligned
                render::draw_text(fb, *art.fonts, style, at, text, &clip);
            }
        }
    }
    // Title, centred, with a shadow.
    if (art.fonts && !art.title.empty()) {
        render::TextStyle style;
        style.font = kTitleFont;
        style.colours = kTitleColours;
        std::int32_t width = render::text_width(*art.fonts, style, art.title);
        if (width > kTitleMaxWidth) {
            style.font = kTitleSmallFont;
            width = render::text_width(*art.fonts, style, art.title);
        }
        style.hspace = width < 60 ? 4 : 2;
        width = render::text_width(*art.fonts, style, art.title);
        // A longer title is fitted: narrower spacing, then the next smaller font.
        while (width > kTitleFitWidth && (*style.hspace > 1 || style.font > 0)) {
            if (*style.hspace > 1) {
                --*style.hspace;
            } else {
                --style.font;
                style.hspace = 2;
            }
            width = render::text_width(*art.fonts, style, art.title);
        }
        const std::int32_t left = origin.x + kTitleCentreX - width / 2;
        const std::int32_t top = origin.y + (20 - (art.fonts->faces[style.font].height + 1)) / 2 + 17;
        // The shadow pass takes colour 61 for the glyph pixels of colour slots 1.., and the text's own colour 60 where
        // the glyph pixel is of slot 0.
        render::TextStyle shadow = style;
        shadow.colours.fill(kTitleShadow);
        shadow.colours[0] = kTitleColours[0];
        render::draw_text(fb, *art.fonts, shadow, {left + 1, top + 1}, art.title, &clip);
        render::draw_text(fb, *art.fonts, style, {left, top}, art.title, &clip);
    }
    if (saved_clip) {
        surface.set_clip(*saved_clip);
    } else {
        surface.clear_clip();
    }
}

render::Rect popup_planet_field(const StarSystemPopupArt& art, const PopupPlanet& planet) noexcept {
    const std::int32_t shift = art.layout == PopupLayout::leaders ? -1 : 2;
    return {planet.corner.x + shift, planet.corner.y + shift, planet.dim + 1, planet.dim + 1};
}

render::Rect popup_planet_brackets(const PopupPlanet& planet, render::Point origin, render::Size picture) noexcept {
    return {origin.x + kPopupPlanetBase.x + planet.place.dx - picture.w / 2,
            origin.y + kPopupPlanetBase.y + planet.place.dy - picture.h / 2, picture.w, picture.h};
}

std::optional<std::uint8_t> popup_orbit_at(render::Point from_centre) noexcept {
    // The five orbits between two guard lines: nearer to the sun or further out than halfway to a guard is no orbit.
    constexpr std::array<std::pair<std::int32_t, std::int32_t>, 7> kLines{
        {{225, 118}, kOrbitRadii[0], kOrbitRadii[1], kOrbitRadii[2], kOrbitRadii[3], kOrbitRadii[4], {1650, 873}}};
    if (from_centre == render::Point{}) {
        return std::nullopt;
    }
    // The original measures from the pointer to the sun, so its rounding is mirrored.
    const std::int32_t x = -from_centre.x;
    const std::int32_t y = from_centre.y;
    std::size_t nearest = 0;
    std::int32_t best = std::numeric_limits<std::int32_t>::max();
    for (std::size_t k = kLines.size(); k-- > 0;) {  // of two equally near lines the outer one counts
        const auto [rx, ry] = kLines[k];
        const double degrees =
            std::atan2(static_cast<double>(y * rx), static_cast<double>(x * ry)) * 180.0 / 3.14159265358979323846;
        const auto angle = static_cast<std::int32_t>(std::lround(degrees));
        const std::int32_t dx = round_tenths(scaled_sine(angle + 90, rx) + 5) - x;
        const std::int32_t dy = round_tenths(scaled_sine(angle, ry) - 5) - y;
        const std::int32_t distance = dx * dx + dy * dy;
        if (distance < best) {
            best = distance;
            nearest = k;
        }
    }
    if (nearest == 0 || nearest + 1 == kLines.size()) {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(nearest - 1);
}

void fit_ship_strip(std::vector<PopupIcon>& ships, std::int32_t end) {
    if (ships.size() < 2) {
        return;
    }
    std::int32_t first = ships.front().corner.x;
    std::int32_t last = 0;
    for (const PopupIcon& icon : ships) {
        first = std::min(first, icon.corner.x);
        last = std::max(last, icon.corner.x + icon.sprite->size.w);
    }
    if (last <= end) {
        return;
    }
    const auto gaps = static_cast<std::int32_t>(ships.size() - 1);
    const std::int32_t way = end - ships.back().sprite->size.w - first;
    for (std::int32_t k = 0; k <= gaps; ++k) {
        PopupIcon& icon = ships[static_cast<std::size_t>(k)];
        icon.corner.x = first + way * k / gaps;
        icon.field.x = icon.corner.x;
        if (k < gaps) {
            icon.field.w = std::min(icon.field.w, first + way * (k + 1) / gaps - icon.corner.x);
        }
    }
    OPENMOO2_LOG_TRACE("ui", "star system box: {} fleet icons stand closer, up to column {}", ships.size(), end);
}

PopupHover popup_hover_at(const StarSystemPopupArt& art, render::Point origin, render::Point pos,
                          const PopupHover& previous, render::Point belt_shift) {
    PopupHover hover = previous;
    hover.planet.reset();
    hover.ship.reset();
    hover.gate.reset();
    constexpr std::uint8_t kBelt = 1;
    const render::Point rel{pos.x - origin.x, pos.y - origin.y};
    for (std::size_t k = 0; k < art.planets.size(); ++k) {
        if (art.planets[k].kind != kBelt && popup_planet_field(art, art.planets[k]).contains(rel)) {
            hover.planet = k;
        }
    }
    for (std::size_t k = 0; k < art.ships.size(); ++k) {
        if (art.ships[k].field.contains(rel)) {
            hover.ship = k;
            hover.planet.reset();
            break;
        }
    }
    for (std::size_t k = 0; k < art.gates.size(); ++k) {
        if (art.gates[k].field.contains(rel)) {
            hover.gate = k;
            hover.planet.reset();
            break;
        }
    }
    if (!hover.planet && !hover.ship && !hover.gate) {
        const std::optional<std::uint8_t> orbit =
            popup_orbit_at({rel.x - kPopupOrbitCentre.x - belt_shift.x, rel.y - kPopupOrbitCentre.y - belt_shift.y});
        for (std::size_t k = 0; orbit && k < art.planets.size(); ++k) {
            if (art.planets[k].kind == kBelt && art.planets[k].orbit == *orbit) {
                hover.planet = k;
            }
        }
    }
    if (hover.ship != previous.ship) {
        hover.icon_frame = 1;  // the last draw of a non-hovered icon left its frame counter at 1
    }
    return hover;
}

PopupHover popup_hover_kept(const StarSystemPopupArt& art, render::Point origin, render::Point pos,
                            const PopupHover& previous) {
    PopupHover now = popup_hover_at(art, origin, pos, previous);
    return now.planet || now.ship || now.gate ? now : previous;
}

namespace {

// A place of `size` pixels round a point: a click on its middle meets that point.
render::Rect place_round(render::Point at, std::int32_t size) {
    return {at.x - size / 2, at.y - size / 2, size, size};
}

// Where a belt answers: a point of its orbit that no planet or icon covers, well away from them if there is one.
std::optional<render::Point> belt_point(const StarSystemPopupArt& art, std::size_t belt) {
    constexpr std::int32_t kStep = 15;  // degrees
    constexpr std::int32_t kApart = 24;
    std::vector<render::Point> others;
    for (const PopupPlanet& p : art.planets) {
        if (p.kind != 1) {
            others.push_back({p.corner.x + p.dim / 2, p.corner.y + p.dim / 2});
        }
    }
    const auto [rx, ry] = kOrbitRadii.at(std::min<std::size_t>(art.planets[belt].orbit, kOrbitRadii.size() - 1));
    std::optional<render::Point> any;
    for (std::int32_t angle = 0; angle < 360; angle += kStep) {
        const render::Point at{kPopupOrbitCentre.x + round_tenths(scaled_sine(angle + 90, rx)),
                               kPopupOrbitCentre.y - round_tenths(scaled_sine(angle, ry))};
        if (popup_hover_at(art, {}, at, {}).planet != belt || at.y <= kPopupTitle.h) {
            continue;
        }
        any = any ? any : std::optional{at};
        if (std::ranges::all_of(others, [at](const render::Point& o) {
                return std::max(std::abs(o.x - at.x), std::abs(o.y - at.y)) >= kApart;
            })) {
            return at;
        }
    }
    return any;
}

}  // namespace

MarkFields popup_mark_fields(const StarSystemPopupArt& art, render::Point origin, const PopupMarks& what) {
    constexpr std::int32_t kBeltPlace = 21;  // some rocks of a belt, as large as a planet
    constexpr std::int32_t kSmallPlace = 9;  // what is left of a place that another one covers
    MarkFields out;
    // The part of a field in which the pointer names `is`: all of it, or a small place round the free point nearest to
    // its middle. Nothing where the mouse finds nothing.
    const auto add = [&](const render::Rect& field, std::int64_t name, const auto& is) {
        const render::Rect seen =
            render::intersect({field.x + origin.x, field.y + origin.y, field.w, field.h}, what.seen);
        if (seen.empty()) {
            return;
        }
        const render::Point middle{seen.x + seen.w / 2, seen.y + seen.h / 2};
        if (is(popup_hover_at(art, origin, middle, {}))) {
            out.add(seen, name);
            return;
        }
        std::optional<render::Point> best;
        const auto far = [middle](render::Point p) { return std::abs(p.x - middle.x) + std::abs(p.y - middle.y); };
        for (std::int32_t y = seen.y; y < seen.y + seen.h; ++y) {
            for (std::int32_t x = seen.x; x < seen.x + seen.w; ++x) {
                const render::Point at{x, y};
                if ((!best || far(at) < far(*best)) && is(popup_hover_at(art, origin, at, {}))) {
                    best = at;
                }
            }
        }
        if (best) {
            out.add(place_round(*best, kSmallPlace), name);
        }
    };
    std::vector<std::size_t> order(art.planets.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::sort(order, {}, [&art](std::size_t k) { return art.planets[k].orbit; });
    for (const std::size_t k : order) {
        const PopupPlanet& planet = art.planets[k];
        const auto is = [k](const PopupHover& on) { return on.planet == k; };
        if (planet.kind != 1) {
            const std::size_t before = out.places.size();
            add(popup_planet_field(art, planet), planet.orbit, is);
            if (out.places.size() > before && !planet.frames.empty() && planet.frames.front()) {
                const render::Point at{origin.x + planet.corner.x, origin.y + planet.corner.y};
                const render::Size size = planet.frames.front()->size;
                out.parts.push_back({.place = before,
                                     .area = render::intersect({at.x, at.y, size.w, size.h}, what.seen),
                                     .keeps = planet.frames.front(),
                                     .keeps_at = at,
                                     .only = true});  // the planet lights up, not the sky round it
            }
        } else if (const auto at = belt_point(art, k)) {
            add(place_round(*at, kBeltPlace), planet.orbit, is);
        }
    }
    for (std::size_t k = 0; what.ships && k < art.ships.size(); ++k) {
        add(art.ships[k].field, kPopupShipName + art.ships[k].owner,
            [k](const PopupHover& on) { return on.ship == k; });
    }
    for (std::size_t k = 0; what.gates && k < art.gates.size(); ++k) {
        add(art.gates[k].field, kPopupGateName + static_cast<std::int64_t>(k),
            [k](const PopupHover& on) { return on.gate == k; });
    }
    return out;
}

void begin_mark_at(MarkFields& fields, std::optional<std::int64_t> name) noexcept {
    if (const auto at = name ? fields.named(*name) : std::nullopt) {
        fields.first = *at;
    }
}

bool popup_planet_has_field(const StarSystemPopupArt& art, const PopupHover& on) noexcept {
    constexpr std::uint8_t kBelt = 1;
    return on.planet && *on.planet < art.planets.size() && art.planets[*on.planet].kind != kBelt;
}

std::optional<std::size_t> popup_belt_by_corner(const StarSystemPopupArt& art, render::Point corner,
                                                render::Point pointer) noexcept {
    constexpr std::uint8_t kBelt = 1;
    const render::Point rel{pointer.x - corner.x, pointer.y - corner.y};
    if (rel.x <= 0 || rel.y <= 0 || rel.x >= kPopupSize.w || rel.y >= kPopupSize.h) {
        return std::nullopt;
    }
    const auto orbit = popup_orbit_at({rel.x - kPopupOrbitCentre.x, rel.y - kPopupOrbitCentre.y});
    for (std::size_t k = 0; orbit && k < art.planets.size(); ++k) {
        if (art.planets[k].kind == kBelt && art.planets[k].orbit == *orbit) {
            return k;
        }
    }
    return std::nullopt;
}

void popup_advance_animation(const StarSystemPopupArt& art, PopupHover& hover) noexcept {
    // Drawing a picture advances its frame: the pulse of the brackets goes on while a planet is hovered, and the
    // hovered fleet icon plays its frames (the pictures keep their frame between draws).
    if (hover.planet && !art.brackets.empty()) {
        hover.bracket_frame = (hover.bracket_frame + 1) % static_cast<std::uint32_t>(art.brackets.size());
    }
    if (hover.ship && *hover.ship < art.ships.size() && !art.ships[*hover.ship].frames.empty()) {
        hover.icon_frame = (hover.icon_frame + 1) % static_cast<std::uint32_t>(art.ships[*hover.ship].frames.size());
    }
}

StarSystemPopup::StarSystemPopup(std::shared_ptr<const StarSystemPopupArt> art, render::Point origin,
                                 OpenColony open_colony)
    : art_(std::move(art)), origin_(origin), open_colony_(std::move(open_colony)) {}

void StarSystemPopup::open_like_original(std::shared_ptr<render::Point> corner, render::Point pointer) {
    corner_drawn_ = std::move(corner);
    if (corner_drawn_ && shown().contains(pointer)) {
        hover_.planet = popup_belt_by_corner(*art_, *corner_drawn_, pointer);
        opened_at_ = hover_.planet ? std::optional{pointer} : std::nullopt;
    }
}

std::vector<HeldButton> StarSystemPopup::held_buttons() const {
    const render::Point close{origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y};
    std::vector<HeldButton> out;
    if (map_.movable) {
        out.push_back({.field = title(), .own = true});
    }
    // CLOSE, and the box itself: its planets, ships and lines count where the button is let go. Beside the box the
    // buttons of the map below go on working.
    if (shown().contains(close)) {
        out.push_back({.field = {close.x, close.y, kPopupCloseButton.w, kPopupCloseButton.h},
                       .picture = art_->close_pressed.get(),
                       .at = close,
                       .still = true});
    }
    out.push_back({.field = shown()});
    return out;
}

MarkFields StarSystemPopup::mark_fields() const {
    MarkFields out = popup_mark_fields(*art_, origin_, {.seen = shown(), .ships = true, .gates = true});
    // An own colony is what he most likely wants to open.
    const auto own = std::ranges::find(art_->planets, true, &PopupPlanet::own);
    begin_mark_at(out, own != art_->planets.end() ? std::optional<std::int64_t>{own->orbit} : std::nullopt);
    const render::Rect close{origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y, kPopupCloseButton.w,
                             kPopupCloseButton.h};
    if (render::intersect(close, shown()) == close) {
        out.add_button(close);
    }
    if (footer_.open) {
        out.add_button(footer_.rect);
    }
    return out;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// CLOSE is a button, planets and fleets are fields; belts, gates, the title and the rest of the box are silent.
ClickSound StarSystemPopup::click_sound(render::Point at) const {
    const render::Rect close{origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y, kPopupCloseButton.w,
                             kPopupCloseButton.h};
    if (close.contains(at)) {
        return ClickSound::button;
    }
    if (footer_.open && footer_.rect.contains(at)) {
        return ClickSound::field;
    }
    const PopupHover on = popup_hover_at(*art_, origin_, at, {});
    return on.ship || popup_planet_has_field(*art_, on) ? ClickSound::field : ClickSound::none;
}

render::Rect StarSystemPopup::reanchor(render::Point anchor, std::optional<MapBoxSide> side) {
    // On a side of its own as for a star in the opposite quarter of the map window.
    const render::Point next =
        popup_origin(side ? render::Point{side->right ? 0 : kScreenSize.w, side->below ? 0 : kScreenSize.h} : anchor);
    footer_.rect.x += next.x - origin_.x;
    footer_.rect.y += next.y - origin_.y;
    origin_ = next;
    return {origin_.x, origin_.y, kPopupSize.w, kPopupSize.h};
}

render::Rect StarSystemPopup::title() const noexcept {
    const render::Rect box = shown();
    return {origin_.x + kPopupTitle.x, origin_.y + kPopupTitle.y, kPopupTitle.w, std::min(kPopupTitle.h, box.h)};
}

Transition StarSystemPopup::handle(const InputEvent& event) {
    // The belt named at the opening goes as soon as the pointer is elsewhere, also when a press is the first to say so.
    if (opened_at_ && event.type != InputEvent::Type::key_down) {
        if (event.pos != *opened_at_) {
            opened_at_.reset();
            hover_.planet.reset();
        } else if (event.type == InputEvent::Type::mouse_move) {
            return Transition::stay();
        }
    }
    const bool dragged = drag_.held();
    if (map_.movable &&
        drag_.takes(event, {.title = title(), .box = kPopupSize, .window = kPopupClip, .title_rows = kPopupTitleRows},
                    origin_)) {
        if (dragged && !drag_.held()) {
            OPENMOO2_LOG_DEBUG("ui", "star system box: dragged to {},{}", origin_.x, origin_.y);
        }
        return Transition::stay();
    }
    // The line under the box.
    if (footer_.open && event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left &&
        footer_.rect.contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "star system box: the line under the box is clicked");
        return footer_.open();
    }
    const render::Rect close{origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y, kPopupCloseButton.w,
                             kPopupCloseButton.h};
    const bool on_close = close.contains(event.pos);
    // A held CLOSE counts when let go on it.
    if (close_held_ && event.type == InputEvent::Type::mouse_move) {
        close_lit_ = on_close;
        return Transition::stay();
    }
    if (close_held_ && event.type == InputEvent::Type::mouse_up) {
        close_held_ = close_lit_ = false;
        OPENMOO2_LOG_DEBUG("ui", "star system box: CLOSE let go, closes {}", on_close);
        return on_close ? Transition::pop() : Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        // The last planet whose field contains the pointer (the original keeps the last matching field). The strip and
        // gate fields win over planets, first registered first. Nothing lights up in the part below the map window.
        constexpr render::Point kAway{-1000, -1000};
        const bool below = event.pos.y > kPopupClip.y2 && !shown().contains(event.pos);
        hover_ = popup_hover_at(*art_, origin_, below ? kAway : event.pos, hover_);
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "star system box: closed with Escape");
        return Transition::pop();
    }
    const render::Rect box = shown();
    const bool click = event.type == InputEvent::Type::mouse_down;
    // Keys and clicks beside the box go to the map below, if it takes them.
    if (event.type == InputEvent::Type::key_down || (click && !box.contains(event.pos))) {
        // Outside the box the map's stars, fleets, buttons and pictures work, its ground does nothing (#117, #242).
        InputEvent e = event;
        e.pos = in_picture(event.pos);
        const BoxPass pass = map_.pass ? map_.pass(e) : BoxPass::none;
        OPENMOO2_LOG_DEBUG("ui", "star system box: {} beside the box, passed to the map {}", click ? "click" : "key",
                           pass != BoxPass::none);
        return pass == BoxPass::none ? Transition::stay() : Transition::below(event, pass);
    }
    if (click && event.button == MouseButton::left) {
        if (on_close) {
            close_held_ = close_lit_ = true;
            return Transition::stay();
        }
        // A fleet icon opens the fleet panel.
        for (const PopupIcon& ship : art_->ships) {
            if (map_.open_fleet && ship.field.contains({event.pos.x - origin_.x, event.pos.y - origin_.y})) {
                OPENMOO2_LOG_DEBUG("ui", "star system box: fleet icon of owner {} clicked", ship.owner);
                Transition panel = map_.open_fleet(ship.owner);
                OPENMOO2_LOG_DEBUG("ui", "star system box: fleet panel opens {}", panel.next != nullptr);
                return panel.next ? Transition::replace(std::move(panel.next)) : Transition::stay();
            }
        }
        // An own colony opens the colony screen; for an outpost the program has a notice (#1648).
        // It is the planet the pointer names: of two that overlap the one in front, and a belt along its whole orbit.
        const PopupHover on = popup_hover_at(*art_, origin_, event.pos, hover_);
        if (on.planet && art_->planets[*on.planet].own && open_colony_) {
            const std::uint16_t colony = art_->planets[*on.planet].colony;
            OPENMOO2_LOG_DEBUG("ui", "star system box: own colony {} clicked", colony);
            return open_colony_(colony);
        }
    }
    // Right click on a planet: its facts.
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right && planet_facts_) {
        const PopupHover at = popup_hover_at(*art_, origin_, event.pos, hover_);
        constexpr std::uint8_t kPlanetKind = 3;
        if (at.planet && art_->planets[*at.planet].kind == kPlanetKind) {
            OPENMOO2_LOG_DEBUG("ui", "star system box: facts of orbit {}", art_->planets[*at.planet].orbit);
            return planet_facts_(art_->planets[*at.planet].orbit);
        }
    }
    return Transition::stay();
}

Transition StarSystemPopup::tick() {
    if (passes_.tick()) {
        art_->running->next_system();
        popup_advance_animation(*art_, hover_);
    }
    return Transition::stay();
}

void StarSystemPopup::draw(Surface& surface) {
    draw_star_system_popup(surface, *art_, origin_, art_->running->system, hover_);
    if (corner_drawn_) {
        *corner_drawn_ = origin_;
    }
    if (footer_.draw) {
        footer_.draw(surface, footer_.rect);
    }
    if (close_lit_ && art_->close_pressed) {
        const std::optional<render::ClipRect> saved_clip = surface.clip();
        surface.set_clip(kPopupClip);
        surface.draw(*art_->close_pressed, {origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y});
        if (saved_clip) {
            surface.set_clip(*saved_clip);
        } else {
            surface.clear_clip();
        }
    }
}

PlanetChoiceScreen::PlanetChoiceScreen(std::shared_ptr<const StarSystemPopupArt> art, render::Point origin, Pick pick,
                                       Close close)
    : art_(std::move(art)), origin_(origin), pick_(std::move(pick)), close_(std::move(close)) {}

// CLOSE looks pressed while it is held and everything counts when the button is let go, as in the star box.
std::vector<HeldButton> PlanetChoiceScreen::held_buttons() const {
    if (next_.kind != Transition::Kind::stay) {
        return {};  // a planet is settled already
    }
    if (first_) {
        return first_->held_buttons();
    }
    if (find_) {
        return {held_everywhere()};
    }
    const render::Point close{origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y};
    return {{.field = {close.x, close.y, kPopupCloseButton.w, kPopupCloseButton.h},
             .picture = art_->close_pressed.get(),
             .at = close,
             .still = true},
            {.field = {origin_.x, origin_.y, kPopupSize.w, kPopupSize.h}}};
}

MarkFields PlanetChoiceScreen::mark_fields() const {
    if (next_.kind != Transition::Kind::stay) {
        return {};  // a planet is settled already
    }
    if (first_) {
        return first_->mark_fields();  // no planet beneath the notice is marked
    }
    if (find_) {
        return {};  // any key closes the box
    }
    MarkFields out = popup_mark_fields(*art_, origin_, {});
    begin_mark_at(out, likely_);
    out.add_button(
        {origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y, kPopupCloseButton.w, kPopupCloseButton.h});
    return out;
}

// Escape or CLOSE gives up; a click on a planet picks its orbit.
Transition PlanetChoiceScreen::handle(const InputEvent& event) {
    if (next_.kind != Transition::Kind::stay) {
        return Transition::stay();  // a planet is settled already, the box goes with the next tick
    }
    if (first_) {
        Transition next = first_->handle(event);
        if (next.kind == Transition::Kind::push) {
            return next;  // the help of a skill
        }
        if (next.kind == Transition::Kind::pop) {
            first_.reset();
            OPENMOO2_LOG_DEBUG("ui", "planet choice: notice about the leader closed");
        }
        return Transition::stay();
    }
    // The click or key does nothing else. In Classic Escape closes the box as a click does, for the button CLOSE below
    // it has that key and stays in force (seen in the original); any other key does nothing.
    if (find_ && (event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down)) {
        if (!original_ || event.type == InputEvent::Type::mouse_down || event.key == Key::escape) {
            find_.reset();
            OPENMOO2_LOG_DEBUG("ui", "planet choice: find box closed");
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        hover_ = original_ ? popup_hover_kept(*art_, origin_, event.pos, hover_)
                           : popup_hover_at(*art_, origin_, event.pos, hover_);
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "planet choice: given up with Escape");
        return close_();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const render::Rect button{origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y, kPopupCloseButton.w,
                                  kPopupCloseButton.h};
        if (button.contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "planet choice: given up with CLOSE");
            return close_();
        }
        const PopupHover on = popup_hover_at(*art_, origin_, event.pos, hover_);
        hover_ = original_ ? popup_hover_kept(*art_, origin_, event.pos, hover_) : on;
        if (on.planet) {
            OPENMOO2_LOG_DEBUG("ui", "planet choice: orbit {} picked", art_->planets[*on.planet].orbit);
            return pick_(*this, art_->planets[*on.planet].orbit);
        }
    }
    return Transition::stay();
}

Transition PlanetChoiceScreen::tick() {
    if (first_) {
        if (first_->tick().kind == Transition::Kind::pop) {
            first_.reset();
        }
        return Transition::stay();
    }
    if (passes_.tick()) {
        art_->running->next_system();
        popup_advance_animation(*art_, hover_);
    }
    return std::exchange(next_, Transition::stay());
}

void PlanetChoiceScreen::draw(Surface& surface) {
    draw_star_system_popup(surface, *art_, origin_, art_->running->system, hover_);
    if (first_) {
        first_->draw(surface);
    }
    if (find_) {
        draw_find_box(surface, *find_, origin_);
    }
}

}  // namespace openmoo2::ui
