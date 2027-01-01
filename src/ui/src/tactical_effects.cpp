// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_effects.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/soft_effects.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "tactical_aura.hpp"
#include "tactical_devices.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;
using render::Sprite;
using Op = TacticalEffectOp;

constexpr std::string_view kEffectArchive = "CMBTSFX.LBX";
constexpr std::string_view kBlastArchive = "SPHERSFX.LBX";
constexpr std::string_view kMissileArchive = "CMBTMISL.LBX";
constexpr int kFirstBomb = 0x90;
constexpr int kBombEntries = 32;
constexpr int kFacings = 16;
constexpr int kMonsterEntries = 10;
constexpr int kMonsterFrames = 16;  // of each of the five facings

// The blend table an effect is drawn through; null draws its colours as they are.
const render::BlendTable* glass_of(const TacticalArt& map, int table) {
    switch (table) {
        case Op::kOpaque:
            return nullptr;
        case Op::kWebGlass:
            return map.devices ? &map.devices->web : nullptr;
        case Op::kHoldGlass:
            return map.devices ? &map.devices->tractor : nullptr;
        default:
            return table >= 0 && map.effects ? &map.effects->glass.at(static_cast<std::size_t>(table))
                   : map.beams               ? &map.beams->glass
                                             : nullptr;
    }
}

// One pixel of a sprite, and one pixel of the screen inside the clip.
std::uint8_t pixel(const Sprite& s, int x, int y) {
    return s.bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(s.size.w) + static_cast<std::size_t>(x)];
}

void put(Surface& surface, Point p, std::uint8_t colour) {
    const auto& clip = surface.clip();
    if (clip && (p.x < clip->x1 || p.x > clip->x2 || p.y < clip->y1 || p.y > clip->y2)) {
        return;
    }
    if (p.x >= 0 && p.y >= 0 && p.x < surface.pixels().width() && p.y < surface.pixels().height()) {
        surface.pixels().put(p, colour);
    }
}

// The glass of a blast: fifteen colours of its picture's palette (every `step`-th), each a little less transparent.
render::BlendTable blast_glass(formats::Vga6Palette palette, const formats::PalettePart& part, std::size_t step) {
    for (std::size_t k = 0; k < part.colours.size() && part.start + k < palette.size(); ++k) {
        palette.at(part.start + k) = part.colours[k];
    }
    std::array<formats::BlendColour, formats::kFontBlendCount> colours{};
    for (std::size_t k = 1; k < colours.size(); ++k) {
        const formats::Vga6& c = palette.at(static_cast<std::size_t>(kBeamColours) + step * k);
        colours.at(k) = {static_cast<std::uint8_t>(0x35 + 3 * (k - 1)), c.r, c.g, c.b};
    }
    return render::make_blend_table(palette, colours);
}

// A picture made smaller by leaving out rows and columns, in steps of 1/256.
void draw_shrunk(Surface& surface, const Sprite& s, Point middle, int percent) {
    const int w = s.size.w * percent / 100;
    const int h = s.size.h * percent / 100;
    if (w < 1 || h < 1 || s.coding != Sprite::Coding::raw) {
        return;
    }
    const int step = 0x6400 / percent;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (const std::uint8_t v = pixel(s, x * step >> 8, y * step >> 8); v != 0) {
                put(surface, {middle.x - w / 2 + x, middle.y - h / 2 + y}, v);
            }
        }
    }
}

// Without `percent` of the pixels. Which ones is not the original's choice: it reads them from a table of its program.
void draw_scattered(Surface& surface, const Sprite& s, Point at, int percent, int seed) {
    if (s.coding != Sprite::Coding::raw) {
        return;
    }
    std::uint32_t noise = 2166136261U + static_cast<std::uint32_t>(seed);
    for (int y = 0; y < s.size.h; ++y) {
        for (int x = 0; x < s.size.w; ++x) {
            noise ^= noise << 13U;
            noise ^= noise >> 17U;
            noise ^= noise << 5U;
            const int v = pixel(s, x, y);
            if (v != 0 && static_cast<int>((noise >> 8U) % 100U) >= percent) {
                put(surface, {at.x + x, at.y + y}, static_cast<std::uint8_t>(v));
            }
        }
    }
}

// `shift`: the defender's ships are drawn in colours of their own.
// A monster's frame turned by the ship's quarter, in the defender's colours where asked.
void draw_turned(Surface& surface, const Sprite& s, Point at, const TacticalFacing& facing, int shift) {
    if (s.coding != Sprite::Coding::raw) {
        return;
    }
    constexpr int kOwn = 32;
    for (int y = 0; y < s.size.h; ++y) {
        for (int x = 0; x < s.size.w; ++x) {
            const int v = pixel(s, facing.flip_x ? s.size.w - 1 - x : x, facing.flip_y ? s.size.h - 1 - y : y);
            if (v != 0) {
                put(surface, {at.x + x, at.y + y}, static_cast<std::uint8_t>(v / kOwn == 1 ? v + shift : v));
            }
        }
    }
}

// Where the flash of a retreat opens and what of the ship is still to be seen: nothing beyond the flash's middle.
struct LeavingPlace {
    Point flash{};
    render::ClipRect ship{};
};
// Places the flash before the ship's filled part, kept on the screen, and cuts the ship at its middle.
LeavingPlace leaving_place(const Sprite& ship, const Sprite& flash, Point middle, bool attacks) {
    constexpr int kWay = 0x1C, kDefenderWay = 0x1F, kEdge = 4;
    constexpr int kLastX = 0x27F, kRight = 0x276, kLastY = 0x15E, kLow = 0x15A;
    constexpr int kFlashX = 0x21, kFlashY = 0x35, kDefenderCut = 3;  // the middle of the flash
    int left = ship.size.w;                                          // the pixels of the ship without its empty border
    int top = ship.size.h;
    int right = -1;
    int low = -1;
    for (int y = 0; y < ship.size.h && ship.coding == Sprite::Coding::raw; ++y) {
        for (int x = 0; x < ship.size.w; ++x) {
            if (pixel(ship, x, y) != 0) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                low = y;
            }
        }
    }
    const int w = right - left + 1;
    const int h = low - top + 1;
    int x = attacks ? middle.x - (w / 2 + kWay + flash.size.w) : middle.x + w / 2 + kDefenderWay;
    int y = middle.y - flash.size.h / 2;
    x = std::max(x, kEdge);
    x = x + flash.size.w > kLastX ? kRight - flash.size.w : x;
    y = std::max(y, kEdge);
    y = y > kLastY ? kLow - flash.size.h : y;
    if (attacks) {
        return {{x, y}, {x + kFlashX, y + kFlashY, middle.x + w, middle.y + h}};
    }
    return {{x, y}, {middle.x - w, y + kFlashY, x + kFlashX - kDefenderCut, y + flash.size.h}};
}

}  // namespace

// How many frames an effect entry has.
int TacticalEffectArt::frames(int entry) const {
    const auto it = pictures.find(entry);
    return it == pictures.end() ? 0 : static_cast<int>(it->second.size());
}

// Loads all pictures of explosions, devices, bombs and monsters and builds the three glass tables.
Expected<std::shared_ptr<const TacticalEffectArt>, std::string> load_tactical_effect_art(
    Assets& assets, const formats::Vga6Palette& palette, bool monsters) {
    auto art = std::make_shared<TacticalEffectArt>();
    art->running = assets.running_frames();
    std::string error;
    TacticalSpriteChange change{};
    const auto load = [&](std::string_view archive, int entry, int key, bool composed) {
        const auto picture = assets.picture(archive, static_cast<std::size_t>(entry));
        if (!picture) {
            error = picture.error();
            return;
        }
        if (const auto& part = (*picture)->palette; part && part->start >= kBeamColours) {
            art->colours[key] = {.first = static_cast<std::size_t>(part->start - kBeamColours),
                                 .colours = part->colours};
        }
        auto& frames = art->pictures[key];
        for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
            auto sprite = composed ? tactical_sprite(assets, archive, static_cast<std::size_t>(entry), f, change)
                                   : assets.sprite(archive, static_cast<std::size_t>(entry), f);
            if (!sprite) {
                error = sprite.error();
                return;
            }
            frames.push_back(std::move(*sprite));
        }
    };
    for (const int entry :
         {kEffectField, kEffectBreakUp, kEffectBreakUp + 1, kEffectBreakUp + 2, kEffectBlastSmall, kEffectBlastSphere,
          kEffectWebBall, kEffectWebOpens, kEffectWebOpens + 1, kEffectWebOpens + 2, kEffectWebOpens + 3,
          kEffectConverterHit, kEffectRetreat, kEffectBombHit}) {
        load(kEffectArchive, entry, entry, false);
    }
    change.over_earlier = true;  // these are copied into a bitmap first
    for (const int entry : {kEffectFieldBeam, kEffectHoldBeam, kEffectSpinBeam, kEffectSpinColours,
                            kEffectConverterBeam, kEffectHoleBeam, kEffectTransport}) {
        load(kEffectArchive, entry, entry, true);
    }
    change.over_earlier = false;
    load(kBlastArchive, 0, kBlastPictures, false);
    load(kBlastArchive, 1, kBlastPictures + 1, false);
    for (int k = 0; k < kBombEntries; ++k) {
        load(kMissileArchive, kFirstBomb + k, kBombPictures + k, false);
    }
    for (int k = 0; monsters && k < kMonsterEntries; ++k) {
        load(kEffectArchive, kEffectMonsters + k, kEffectMonsters + k, true);
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    const auto weapon = assets.picture(kEffectArchive, kEffectBlastSphere);
    const auto ship = assets.picture(kBlastArchive, 0);
    const auto converter = assets.picture(kEffectArchive, kEffectConverterBeam);
    if (!weapon || !ship || !converter || !(*weapon)->palette || !(*ship)->palette || !(*converter)->palette) {
        return Unexpected<std::string>{std::format("tactical screen: {}:{}, {}:{} or {}:0 has no palette part",
                                                   kEffectArchive, kEffectBlastSphere, kEffectArchive,
                                                   kEffectConverterBeam, kBlastArchive)};
    }
    art->glass = {blast_glass(palette, *(*weapon)->palette, 1), blast_glass(palette, *(*ship)->palette, 1),
                  blast_glass(palette, *(*converter)->palette, 2)};
    return std::shared_ptr<const TacticalEffectArt>{std::move(art)};
}

// The webs that open, of soft_effects.hpp.
void draw_soft_webs(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, bool rest) {
    if (!map.effects || !map.devices) {
        return;
    }
    const auto picture = [&map](const SoftThing& thing, int frame) -> const Sprite* {
        const auto it = map.effects->pictures.find(thing.entry);
        return it == map.effects->pictures.end() || frame >= static_cast<int>(it->second.size())
                   ? nullptr
                   : it->second[static_cast<std::size_t>(frame)].get();
    };
    soft_draw(
        surface, setup, true, rest,
        [&](const SoftThing& thing) {
            const Sprite* s = picture(thing, 0);
            return s == nullptr ? render::Size{} : s->size;
        },
        [&](const SoftThing& thing, int frame, int /*diameter*/) {
            if (const Sprite* s = picture(thing, frame)) {
                const auto clip = surface.clip();
                render::draw_sprite(surface.pixels(), *s, thing.at, clip ? &*clip : nullptr, &map.devices->web);
            }
        });
}

// Draws a frame's effects in order; flashes in a row are softened together with `calm`.
void draw_tactical_effects(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, std::int32_t tick,
                           const std::vector<TacticalEffectOp>& ops) {
    // With `calm` the flashes are drawn and then weakened; what is not one stays as it is.
    std::unique_ptr<CalmFlashes> flashes;
    const auto settle = [&]() {
        if (flashes) {
            formats::Vga6Palette shown = surface.palette();
            if (setup.later_colours) {
                std::ranges::copy(*setup.later_colours, shown.begin() + kBeamColours);
            }
            flashes->soften(surface, &shown);
            flashes.reset();
        }
    };
    for (Op op : ops) {
        if (!(op.kind == Op::Kind::picture || op.kind == Op::Kind::centred || op.kind == Op::Kind::line ||
              op.kind == Op::Kind::leaving)) {
            settle();
        } else if (!flashes) {
            flashes = std::make_unique<CalmFlashes>(surface);
        }
        op.at = {op.at.x + setup.shift.x, op.at.y + setup.shift.y};
        if (op.kind != Op::Kind::leaving) {  // there `to` is a way, not a place
            op.to = {op.to.x + setup.shift.x, op.to.y + setup.shift.y};
        }
        std::shared_ptr<const Sprite> picture;
        if (map.effects) {
            if (const auto it = map.effects->pictures.find(op.entry);
                it != map.effects->pictures.end() && op.frame >= 0 && op.frame < static_cast<int>(it->second.size())) {
                picture = it->second[static_cast<std::size_t>(op.frame)];
            }
        }
        if (picture && op.glass == Op::kWebGlass && soft_effects()) {
            settle();
            const auto burns = [&](const TacticalShip& s) {
                const std::int32_t half = tactical_ship_middle(s.hull);
                const Point off{(s.x - setup.view_x) * kTacticalCell + half - op.at.x,
                                (s.y - setup.view_y) * kTacticalCell + half - op.at.y};
                return s.hold == TacticalShip::Hold::web && !s.removed && std::abs(off.x) < kTacticalCell / 2 &&
                       std::abs(off.y) < kTacticalCell / 2;
            };
            soft_note({.kind = SoftThing::Kind::web,
                       .entry = op.entry,
                       .at = {op.at.x - picture->size.w / 2 + setup.view_x * kTacticalCell,
                              op.at.y - picture->size.h / 2 + setup.view_y * kTacticalCell}},
                      {.frame = op.frame,
                       .frames = static_cast<int>(map.effects->pictures.at(op.entry).size()),
                       .burning = std::ranges::any_of(setup.ships, burns)});
            draw_soft_webs(surface, map, setup, false);
            continue;
        }
        const auto of = std::ranges::find(setup.ships, op.ship, &TacticalShip::slot);
        const auto draw = [&](Point at) {
            const render::BlendTable* glass = glass_of(map, op.glass);
            const auto clip = surface.clip();
            render::draw_sprite(surface.pixels(), *picture, at, clip ? &*clip : nullptr, glass);
        };
        switch (op.kind) {
            case Op::Kind::picture:
                if (picture) {
                    draw(op.at);
                }
                break;
            case Op::Kind::centred:
                if (picture) {
                    draw({op.at.x - picture->size.w / 2, op.at.y - picture->size.h / 2});
                }
                break;
            case Op::Kind::line:
                if (picture) {
                    draw_sprite_line(surface, *picture, op.at, op.to, glass_of(map, op.glass));
                }
                break;
            case Op::Kind::field:
                if (of != setup.ships.end()) {
                    draw_tactical_field(surface, map, *of, op.at, op.percent);
                }
                break;
            case Op::Kind::ship:
                if (of != setup.ships.end()) {
                    draw_tactical_mover(
                        surface, map, setup,
                        {op.ship, op.at.x + setup.view_x * kTacticalCell, op.at.y + setup.view_y * kTacticalCell,
                         (of->facing + op.turn) % kFacings, tick});
                }
                break;
            case Op::Kind::leaving:
                if (const auto ship = tactical_portrait(map, setup, op.ship); picture && ship) {
                    // Placed in the battle's own view, whose edges it keeps to.
                    const Point centre{op.at.x - setup.shift.x + op.turn, op.at.y - setup.shift.y + op.turn};
                    LeavingPlace place = leaving_place(*ship, *picture, centre, of->owner == setup.attacker);
                    draw({place.flash.x + setup.shift.x, place.flash.y + setup.shift.y});
                    settle();
                    const auto clip = surface.clip();
                    place.ship.x1 += setup.shift.x;
                    place.ship.x2 += setup.shift.x;
                    place.ship.y1 += setup.shift.y;
                    place.ship.y2 += setup.shift.y;
                    surface.set_clip(place.ship);
                    draw_tactical_mover(surface, map, setup,
                                        {op.ship, op.at.x + op.to.x + setup.view_x * kTacticalCell,
                                         op.at.y + setup.view_y * kTacticalCell, of->facing, tick});
                    if (clip) {
                        surface.set_clip(*clip);
                    } else {
                        surface.clear_clip();
                    }
                }
                break;
            case Op::Kind::cloaked:
            case Op::Kind::scattered:
                if (of != setup.ships.end()) {
                    if (const auto ship = tactical_portrait(map, setup, op.ship)) {
                        const Point off = tactical_ship_offset(of->hull, of->facing);
                        const Point at{op.at.x + off.x, op.at.y + off.y};
                        if (op.kind == Op::Kind::scattered) {
                            draw_scattered(surface, *ship, at, op.percent, op.frame);
                        } else {
                            draw_tactical_cloaking(surface, map, *ship, at, op.turn, op.frame);
                            TacticalShip seen = *of;  // everybody sees it while it changes
                            seen.cloak = TacticalShip::Cloak::none;
                            draw_tactical_ship_sign(surface, map, setup, seen, *ship, op.at);
                        }
                    }
                }
                break;
            case Op::Kind::wreck:
                // Turned past a whole circle nothing is left of it.
                if (constexpr int kLast = 16; of != setup.ships.end() && of->facing + op.turn <= kLast) {
                    TacticalSetup turned;
                    turned.attacker = setup.attacker;
                    turned.ships = {*of};
                    turned.ships.front().facing += op.turn;
                    if (const auto ship = tactical_portrait(map, turned, op.ship)) {
                        draw_shrunk(surface, *ship, op.at, op.percent);
                    }
                }
                break;
            case Op::Kind::monster:
                if (of != setup.ships.end()) {
                    const TacticalFacing facing = tactical_facing(of->facing);
                    const int frame = facing.step * kMonsterFrames + op.frame;
                    const auto it = map.effects
                                        ? map.effects->pictures.find(op.entry)
                                        : std::map<int, std::vector<std::shared_ptr<const Sprite>>>::const_iterator{};
                    if (map.effects && it != map.effects->pictures.end() &&
                        frame < static_cast<int>(it->second.size())) {
                        const Point off = tactical_ship_offset(of->hull, of->facing);
                        draw_turned(surface, *it->second[static_cast<std::size_t>(frame)],
                                    {op.at.x + off.x, op.at.y + off.y}, facing,
                                    of->owner != setup.attacker ? kTacticalDefenderShift : 0);
                    }
                }
                break;
        }
    }
    settle();
}

}  // namespace openmoo2::ui
