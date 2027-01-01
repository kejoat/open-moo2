// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "tactical_devices.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <string_view>
#include <utility>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/soft_effects.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_effects.hpp"
#include "tactical_aura.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;
using render::Sprite;

// The pictures of the devices: archive entries and frames per facing step, by hull class.
constexpr std::string_view kEffectArchive = "CMBTSFX.LBX";
constexpr std::string_view kBlastArchive = "SPHERSFX.LBX";
constexpr std::string_view kCombatArchive = "COMBAT.LBX";
constexpr std::size_t kEntryCloak = 0x31;
constexpr int kTractor = 2;
constexpr int kHoleLast = 0x2E;  // the small hulls; two hull classes share a picture
constexpr int kHoleFrames = 8;   // of each of its two halves
constexpr int kQuarter = 4;      // facings in a quarter turn
constexpr int kSteps = 5;        // pictures of a quarter turn
constexpr std::array<int, 6> kField{0x35, 0x3A, 0x3A, 0x3F, 0x09, 0x09};
constexpr std::array<int, 6> kWeb{0x1F, 0x1A, 0x1A, 0x15, 0x10, 0x10};

// Hull class 0..5 and the black hole's picture for it.
std::size_t hull_of(const TacticalShip& ship) {
    return static_cast<std::size_t>(std::clamp(ship.hull, 0, 5));
}

int hole_entry(int hull) {
    return kHoleLast - (hull + 1) / 2;
}

// One pixel inside the clip; values from 0xF0 on are classes of the glass table.
void put(Surface& surface, Point p, std::uint8_t value, const render::BlendTable* glass) {
    constexpr std::uint8_t kGlass = 0xF0;
    const auto& clip = surface.clip();
    if (value == 0 || p.x < 0 || p.y < 0 || p.x >= surface.pixels().width() || p.y >= surface.pixels().height() ||
        (clip && (p.x < clip->x1 || p.x > clip->x2 || p.y < clip->y1 || p.y > clip->y2))) {
        return;
    }
    surface.pixels().put(p, value < kGlass || glass == nullptr
                                ? value
                                : glass->apply(static_cast<std::uint8_t>(value - kGlass), surface.pixels().at(p)));
}

// The columns and rows from the first to the last pixel that is not empty.
render::Size filled_size(const Sprite& s) {
    std::int32_t x1 = s.size.w, y1 = s.size.h, x2 = -1, y2 = -1;
    for (std::int32_t y = 0; y < s.size.h; ++y) {
        for (std::int32_t x = 0; x < s.size.w; ++x) {
            if (s.bytes[static_cast<std::size_t>(y * s.size.w + x)] != 0) {
                x1 = std::min(x1, x);
                y1 = std::min(y1, y);
                x2 = std::max(x2, x);
                y2 = std::max(y2, y);
            }
        }
    }
    return x2 < 0 ? s.size : render::Size{x2 - x1 + 1, y2 - y1 + 1};
}

// Picture helpers: mirrored, shrunk, drawn as glass, darkened for the cloak.
Sprite mirrored(const Sprite& s, bool flip_x, bool flip_y) {
    Sprite out = s;
    if (s.coding != Sprite::Coding::raw) {
        return out;
    }
    const std::int32_t w = s.size.w;
    const std::int32_t h = s.size.h;
    for (std::int32_t y = 0; y < h; ++y) {
        for (std::int32_t x = 0; x < w; ++x) {
            out.bytes[static_cast<std::size_t>(y * w + x)] =
                s.bytes[static_cast<std::size_t>((flip_y ? h - 1 - y : y) * w + (flip_x ? w - 1 - x : x))];
        }
    }
    return out;
}

// Made smaller by leaving out rows and columns, in steps of 1/256.
Sprite shrunk(const Sprite& s, std::int32_t percent) {
    Sprite out;
    out.coding = Sprite::Coding::raw;
    out.size = {s.size.w * percent / 100, s.size.h * percent / 100};
    if (s.coding != Sprite::Coding::raw || out.size.w < 1 || out.size.h < 1) {
        out.size = {};
        return out;
    }
    const std::int32_t step = 0x6400 / percent;
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            out.bytes.push_back(s.bytes[static_cast<std::size_t>((y * step >> 8) * s.size.w + (x * step >> 8))]);
        }
    }
    return out;
}

// Mirrored as asked, its corner half of its size before `middle`: the whole size or that of the filled part.
void draw_glass(Surface& surface, const Sprite* s, Point middle, const render::BlendTable& glass, bool flip_x,
                bool flip_y, bool filled) {
    if (s == nullptr || s->coding != Sprite::Coding::raw) {
        return;
    }
    const std::int32_t w = s->size.w;
    const std::int32_t h = s->size.h;
    const render::Size by = filled ? filled_size(*s) : s->size;
    for (std::int32_t y = 0; y < h; ++y) {
        for (std::int32_t x = 0; x < w; ++x) {
            const std::size_t at = static_cast<std::size_t>((flip_y ? h - 1 - y : y) * w + (flip_x ? w - 1 - x : x));
            put(surface, {middle.x - by.w / 2 + x, middle.y - by.h / 2 + y}, s->bytes[at], &glass);
        }
    }
}

// The colour of a ship's picture after `steps` steps into the dark: its ramp ends in black, which is left out.
std::uint8_t darkened(std::uint8_t colour, int steps) {
    struct Ramp {
        int first, last, per_two;  // `per_two`: colours for two steps
    };
    constexpr std::array<Ramp, 7> kRamps{{{0x00, 0x1F, 4},
                                          {0x20, 0x2F, 2},
                                          {0x30, 0x3F, 2},
                                          {0x40, 0x47, 1},
                                          {0x48, 0x4F, 1},
                                          {0x60, 0x6F, 2},
                                          {0x70, 0x7F, 2}}};
    for (const Ramp& r : kRamps) {
        if (colour >= r.first && colour <= r.last) {
            const int c = colour - steps * r.per_two / 2;
            return static_cast<std::uint8_t>(c < r.first ? 0 : c);
        }
    }
    return 0;
}

Sprite cloaking(const Sprite& ship, const Sprite* map, int level) {
    constexpr int kFull = 4, kDarkest = 15;
    Sprite out = ship;
    if (map == nullptr || ship.coding != Sprite::Coding::raw || map->coding != Sprite::Coding::raw) {
        return out;
    }
    for (std::int32_t y = 0; y < std::min(ship.size.h, map->size.h); ++y) {
        for (std::int32_t x = 0; x < std::min(ship.size.w, map->size.w); ++x) {
            std::uint8_t& c = out.bytes[static_cast<std::size_t>(y * ship.size.w + x)];
            const int dark = map->bytes[static_cast<std::size_t>(y * map->size.w + x)];
            const int steps = level <= kFull ? level * dark / kFull : dark + level - kFull;
            c = darkened(c, std::min(steps, kDarkest));
        }
    }
    return out;
}

// Only the outline is left of a cloaked ship, for the player who may see it.
Sprite outline_only(const Sprite& ship) {
    constexpr std::uint8_t kOutline = 5;
    Sprite out = render::make_outlined_sprite(ship, {0, 0}, ship.size, kOutline);
    for (std::size_t k = 0; k < out.bytes.size() && k < ship.bytes.size(); ++k) {
        out.bytes[k] = ship.bytes[k] != 0 ? std::uint8_t{0} : out.bytes[k];
    }
    return out;
}

// The original's whole-degree angle of a direction, and a turn by such an angle (screen drawing only).
// Slopes (in 128ths) whose angle in the original's table is one too small.
constexpr std::array<int, 16> kSmaller{38, 43, 48, 64, 67, 82, 85, 88, 95, 102, 106, 110, 114, 118, 122, 126};

// Whole degrees 0..359 of the direction (x, y), from the library's table of 128 slopes: the arc tangent rounded, but
// for some entries that are one too small.
int angle_of(std::int32_t x, std::int32_t y) {
    if (y == 0) {
        return x < 0 ? 180 : 0;
    }
    if (x == 0) {
        return y < 0 ? 270 : 90;
    }
    const auto slope = [](std::int32_t part, std::int32_t whole) {
        constexpr int kSlopes = 128;
        const int q = part * kSlopes / whole;
        const auto a = static_cast<int>(std::lround(std::atan(q / double{kSlopes}) * 180.0 / std::numbers::pi));
        return std::ranges::any_of(kSmaller, [q](int s) { return s == q; }) ? a - 1 : a;
    };
    // Into the first quarter: `u` runs along its first axis.
    std::int32_t u = std::abs(x);
    std::int32_t v = std::abs(y);
    const int quarter = x > 0 ? (y > 0 ? 0 : 3) : (y > 0 ? 1 : 2);
    if (quarter == 1 || quarter == 3) {
        std::swap(u, v);
    }
    const int a = u == v ? 45 : (u < v ? 90 - slope(u, v) : slope(v, u));
    return (quarter * 90 + a) % 360;
}

struct Turn {
    std::int64_t sine = 0;
    std::int64_t cosine = 0;
    explicit Turn(int degrees) {
        constexpr double kOne = 65536.0;
        const double a = degrees * std::numbers::pi / 180.0;
        sine = std::llround(kOne * std::sin(a));
        cosine = std::llround(kOne * std::cos(a));
    }
    [[nodiscard]] Point of(Point p) const {
        const auto part = [](std::int64_t v) {
            constexpr std::int64_t kHalf = 0x8000;
            return static_cast<std::int32_t>(v < 0 ? -((kHalf - v) >> 16) : (v + kHalf) >> 16);
        };
        return {part(p.x * cosine - p.y * sine), part(p.x * sine + p.y * cosine)};
    }
};

}  // namespace

// A frame of a device picture by entry and number.
const Sprite* TacticalDeviceArt::picture(int entry, int frame) const {
    const auto it = pictures.find(entry);
    return it == pictures.end() || frame < 0 || frame >= static_cast<int>(it->second.size())
               ? nullptr
               : it->second[static_cast<std::size_t>(frame)].get();
}

// Loads the devices' pictures and builds the glass tables of tractor, black hole and web.
Expected<std::shared_ptr<const TacticalDeviceArt>, std::string> load_tactical_devices(
    Assets& assets, const formats::Vga6Palette& palette, bool hole) {
    auto art = std::make_shared<TacticalDeviceArt>();
    constexpr TacticalSpriteChange kCopied{.over_earlier = true};
    const auto load = [&](int entry) -> std::string {
        const auto picture = assets.picture(kEffectArchive, static_cast<std::size_t>(entry));
        if (!picture) {
            return picture.error();
        }
        auto& frames = art->pictures[entry];
        for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
            auto sprite = tactical_sprite(assets, kEffectArchive, static_cast<std::size_t>(entry), f, kCopied);
            if (!sprite) {
                return sprite.error();
            }
            frames.push_back(std::move(*sprite));
        }
        return {};
    };
    std::vector<int> entries{kTractor};
    for (int hull = 0; hull <= 5; ++hull) {
        entries.push_back(hole_entry(hull));
        for (int step = 0; step < kSteps; ++step) {
            entries.push_back(kField.at(static_cast<std::size_t>(hull)) + step);
            entries.push_back(kWeb.at(static_cast<std::size_t>(hull)) + step);
        }
    }
    std::ranges::sort(entries);
    const auto twice = std::ranges::unique(entries);
    entries.erase(twice.begin(), twice.end());
    for (const int entry : entries) {
        if (std::string error = load(entry); !error.empty()) {
            return Unexpected<std::string>{std::format("tactical screen: {}", error)};
        }
    }
    const auto cloak = assets.picture(kCombatArchive, kEntryCloak);
    const auto weapon = assets.picture(kEffectArchive, kEffectBlastSphere);
    const auto ship = assets.picture(kBlastArchive, 0);
    if (!cloak || !weapon || !ship || !(*weapon)->palette || !(*ship)->palette) {
        return Unexpected<std::string>{std::format("tactical screen: {}:{}, {}:{} or {}:0 cannot be used",
                                                   kCombatArchive, kEntryCloak, kEffectArchive, kEffectBlastSphere,
                                                   kBlastArchive)};
    }
    for (std::size_t f = 0; f < (*cloak)->frame_count; ++f) {
        auto sprite = assets.sprite(kCombatArchive, kEntryCloak, f);
        if (!sprite) {
            return Unexpected<std::string>{sprite.error()};
        }
        art->cloak.push_back(std::move(*sprite));
    }
    formats::Vga6Palette cleared = palette;
    std::fill_n(cleared.begin() + kBeamColours, 32, formats::Vga6{});
    // The tables are made one after the other while the battle loads, each from the colours the one before has left.
    formats::Vga6Palette after_blasts = cleared;
    for (const formats::PalettePart* part : {&*(*weapon)->palette, &*(*ship)->palette}) {
        for (std::size_t k = 0; k < part->colours.size() && part->start + k < after_blasts.size(); ++k) {
            after_blasts.at(part->start + k) = part->colours[k];
        }
    }
    const formats::Vga6Palette& webs = hole ? cleared : after_blasts;
    constexpr std::size_t kGreens = 80, kFlames = 176;
    std::array<formats::BlendColour, formats::kFontBlendCount> tractor{}, dark{}, web{};
    for (std::size_t k = 0; k < tractor.size(); ++k) {
        const int i = static_cast<int>(k);
        const auto glass = [](int percent, const formats::Vga6& c) {
            return formats::BlendColour{static_cast<std::uint8_t>(percent), c.r, c.g, c.b};
        };
        dark.at(k) = glass(60 + 2 * i, after_blasts.at(static_cast<std::size_t>(kBeamColours) + k));
        if (k > 0) {
            tractor.at(k) = glass(23 + 3 * (i - 1), after_blasts.at(kGreens + k / 2));
            web.at(k) = glass(std::min(30 + 6 * i, 100), webs.at(kFlames + k));
        }
    }
    art->tractor = render::make_blend_table(after_blasts, tractor);
    art->hole = render::make_blend_table(cleared, dark);
    art->web = render::make_blend_table(webs, web);
    return std::shared_ptr<const TacticalDeviceArt>{std::move(art)};
}

namespace {

// A ship, its energy, cloak and whatever holds it (field, web or black hole).
void draw_ship_and_devices(Surface& surface, const TacticalArt& art, const TacticalSetup& setup,
                           const TacticalShip& ship, const Sprite& picture, Point cell, std::int32_t tick, bool apart) {
    const Point o = tactical_ship_offset(ship.hull, ship.facing);
    const Point at{cell.x + o.x, cell.y + o.y};
    using Cloak = TacticalShip::Cloak;
    if (ship.cloak == Cloak::hidden) {
        if (setup.sees_cloaked) {
            surface.draw(outline_only(picture), at);
        }
        return;
    }
    draw_tactical_energy(surface, art, ship, cell, tick, apart);
    if (ship.cloak == Cloak::half && art.devices) {
        constexpr std::int32_t kKept = 6;
        draw_tactical_cloaking(surface, art, picture, at, kKept, tick + 2 * ship.slot);
    } else {
        surface.draw(picture, at);
    }
    if (!art.devices) {
        return;
    }
    const TacticalDeviceArt& devices = *art.devices;
    const std::int32_t half = tactical_ship_middle(ship.hull);
    const Point middle{cell.x + half, cell.y + half};
    using Hold = TacticalShip::Hold;
    switch (ship.hold) {
        case Hold::none:
            break;
        case Hold::field:
            draw_tactical_field(surface, art, ship, middle, 100);
            break;
        case Hold::web: {
            // The quarters are counted from another facing than the ship's: straight up it is the first picture.
            const int quarter = ship.facing / kQuarter % kQuarter;
            const int part = ship.facing % kQuarter;
            const int step = quarter % 2 == 0 ? part : (part == 0 ? 0 : kQuarter - part);
            const int entry = kWeb.at(hull_of(ship)) + step;
            const auto it = devices.pictures.find(entry);
            const int frames = it == devices.pictures.end() ? 0 : static_cast<int>(it->second.size());
            if (const Sprite* first = devices.picture(entry, 0); soft_effects() && first != nullptr) {
                const Point corner{middle.x - first->size.w / 2, middle.y - first->size.h / 2};
                SoftMix mix(surface, {corner.x, corner.y, corner.x + first->size.w - 1, corner.y + first->size.h - 1},
                            soft_ways().web);
                const double there = soft_presence(ship.slot);
                const std::vector<double> shares = soft_row(soft_ways().web.ticks, frames);
                for (int k = 0; k < frames; ++k) {
                    mix.add(shares[static_cast<std::size_t>(k)] * there, true, [&] {
                        draw_glass(surface, devices.picture(entry, k), middle, devices.web, quarter == 1, quarter == 3,
                                   false);
                    });
                }
                mix.finish();
                break;
            }
            draw_glass(surface, devices.picture(entry, frames > 0 ? tick % frames : 0), middle, devices.web,
                       quarter == 1, quarter == 3, false);
            break;
        }
        case Hold::hole:
        case Hold::closing_hole: {
            const int frame = tick / 2 % kHoleFrames + (ship.hold == Hold::hole ? kHoleFrames : 0);
            draw_glass(surface, devices.picture(hole_entry(ship.hull), frame), middle, devices.hole, false, false,
                       true);
            break;
        }
    }
}

}  // namespace

void draw_tactical_ship_sign(Surface& surface, const TacticalArt& art, const TacticalSetup& setup,
                             const TacticalShip& ship, const Sprite& picture, Point cell) {
    // The sign of the side the ship fights for (a captured one keeps its picture's colours). Monsters have none, and
    // neither has a hidden ship that the player may not see.
    if (ship.owner >= setup.others_from || (ship.cloak == TacticalShip::Cloak::hidden && !setup.sees_cloaked)) {
        return;
    }
    const auto side = setup.sides.find(ship.owner);
    const std::int32_t colour = side != setup.sides.end() ? side->second : ship.colour;
    // Placed by the picture that does not move with the engines.
    const auto still = tactical_portrait(art, setup, ship.slot, ship.facing);
    const Point o = tactical_ship_offset(ship.hull, ship.facing);
    draw_battle_sign_beside(surface, still ? *still : picture, {cell.x + o.x, cell.y + o.y},
                            std::size_t{sim::picture_colour(colour).value_or(std::uint8_t{0})});
}

// The public drawing: ship with sign, cloaking, field ball and pulling beams.
void draw_tactical_ship(Surface& surface, const TacticalArt& art, const TacticalSetup& setup, const TacticalShip& ship,
                        const Sprite& picture, Point cell, std::int32_t tick, bool apart) {
    draw_ship_and_devices(surface, art, setup, ship, picture, cell, tick, apart);
    draw_tactical_ship_sign(surface, art, setup, ship, picture, cell);
}

void draw_tactical_cloaking(Surface& surface, const TacticalArt& art, const Sprite& ship, Point at, std::int32_t level,
                            std::int32_t map) {
    constexpr std::int32_t kMaps = 16;
    if (level <= 0 || !art.devices || art.devices->cloak.empty()) {
        surface.draw(ship, at);
        return;
    }
    const auto& maps = art.devices->cloak;
    const auto frame = std::min(static_cast<std::size_t>(map % kMaps), maps.size() - 1);
    surface.draw(cloaking(ship, maps.at(frame).get(), level), at);
}

void draw_tactical_field(Surface& surface, const TacticalArt& art, const TacticalShip& ship, Point middle,
                         std::int32_t percent) {
    if (!art.devices || !art.beams) {
        return;
    }
    const TacticalFacing facing = tactical_facing(ship.facing);
    const Sprite* ball = art.devices->picture(kField.at(hull_of(ship)) + facing.step, 0);
    if (ball == nullptr) {
        return;
    }
    const Sprite turned = mirrored(*ball, facing.quarter == 1, facing.quarter == 3);
    const Sprite small = percent < 100 ? shrunk(turned, percent) : turned;
    draw_glass(surface, &small, middle, art.beams->glass, false, false, true);
}

void draw_tactical_tractors(Surface& surface, const TacticalArt& art, const TacticalSetup& setup) {
    if (!art.devices) {
        return;
    }
    const auto middle = [&setup](const TacticalShip& s) {
        const Point at = s.slot == setup.hidden && setup.hidden_at ? *setup.hidden_at
                                                                   : Point{s.x * kTacticalCell, s.y * kTacticalCell};
        const std::int32_t half = tactical_ship_middle(s.hull);
        return Point{at.x - setup.view_x * kTacticalCell + half, at.y - setup.view_y * kTacticalCell + half};
    };
    const auto draw = [&](const TacticalShip& s, bool again) {
        const auto held = std::ranges::find(setup.ships, s.tractor, &TacticalShip::slot);
        if (s.tractor < 0 || s.removed || held == setup.ships.end()) {
            return;
        }
        const bool apart = s.slot == setup.hidden || held->slot == setup.hidden;
        // While a ship turns the beams are drawn over the still picture, which has those of the other ships already.
        if (again ? !setup.hidden_at || (setup.hidden_flies && !apart) : apart || setup.over_picture) {
            return;
        }
        constexpr int kStill = 6, kFlicker = 4, kFlickers = 3;
        const int frame = apart && setup.hidden_flies ? setup.tick % kFlickers + kFlicker : kStill;
        if (const Sprite* beam = art.devices->picture(kTractor, frame)) {
            draw_sprite_line(surface, *beam, middle(s), middle(*held), &art.devices->tractor);
        }
    };
    for (const bool again : {false, true}) {
        for (const TacticalShip& s : setup.ships) {
            draw(s, again);
        }
    }
}

void draw_sprite_line(Surface& surface, const Sprite& picture, Point a, Point b, const render::BlendTable* glass) {
    const std::int32_t w = picture.size.w;
    const std::int32_t h = picture.size.h;
    const std::int32_t dx = b.x - a.x;
    const std::int32_t dy = b.y - a.y;
    if (picture.coding != Sprite::Coding::raw || w < 1 || h < 1 || (dx == 0 && dy == 0)) {
        return;
    }
    const auto length =
        static_cast<std::int32_t>(std::sqrt(static_cast<double>(dx) * dx + static_cast<double>(dy) * dy));
    const Point mid{(a.x + b.x) / 2, (a.y + b.y) / 2};
    const std::int32_t first = mid.x - w / 2;
    const std::int32_t right = std::min(mid.x + w / 2, first + w - 1);
    const std::int32_t top = mid.y - h / 2;
    const std::int32_t bottom = std::min(mid.y + h / 2, top + h - 1);
    const std::int32_t x1 = first - (length - w) / 2;  // the turned picture's ends before it is turned
    const std::int32_t x2 = right + (length - w) / 2;
    const std::int32_t percent = length * 100 / w;
    if (percent < 1) {
        return;
    }
    const int angle = angle_of(dx, dy);
    const Turn back(-angle);
    render::ClipRect box{surface.width() - 1, surface.height() - 1, 0, 0};
    for (const Turn& turn : {back, Turn(angle)}) {
        for (const Point corner : {Point{x1, top}, Point{x1, bottom}, Point{x2, top}, Point{x2, bottom}}) {
            const Point p = turn.of({corner.x - mid.x, corner.y - mid.y});
            box = {std::min(box.x1, p.x + mid.x), std::min(box.y1, p.y + mid.y), std::max(box.x2, p.x + mid.x),
                   std::max(box.y2, p.y + mid.y)};
        }
    }
    const render::ClipRect window =
        surface.clip().value_or(render::ClipRect{0, 0, surface.pixels().width() - 1, surface.pixels().height() - 1});
    for (std::int32_t y = std::max(box.y1, window.y1); y <= std::min(box.y2, window.y2); ++y) {
        for (std::int32_t x = std::max(box.x1, window.x1); x <= std::min(box.x2, window.x2); ++x) {
            const Point turned = back.of({x - mid.x, y - mid.y});
            const Point p{turned.x + mid.x, turned.y + mid.y};
            if (p.x < x1 || p.x > x2 || p.y < top || p.y > bottom) {
                continue;
            }
            const std::int32_t at = (p.y - top) * w + (mid.x + (p.x - mid.x) * 100 / percent - first);
            if (at >= 0 && at < w * h) {
                put(surface, {x, y}, picture.bytes[static_cast<std::size_t>(at)], glass);
            }
        }
    }
}

}  // namespace openmoo2::ui
