// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_effects.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;
using render::Sprite;
using Op = TacticalEffectOp;

constexpr std::string_view kEffectArchive = "CMBTSFX.LBX";
constexpr std::string_view kBlastArchive = "SPHERSFX.LBX";
constexpr int kMonsterEntries = 10;
constexpr int kMonsterFrames = 16;  // of each of the five facings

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

// The glass of a blast: fifteen colours of its picture's palette, each a little less transparent.
render::BlendTable blast_glass(formats::Vga6Palette palette, const formats::PalettePart& part) {
    for (std::size_t k = 0; k < part.colours.size() && part.start + k < palette.size(); ++k) {
        palette.at(part.start + k) = part.colours[k];
    }
    std::array<formats::BlendColour, formats::kFontBlendCount> colours{};
    for (std::size_t k = 1; k < colours.size(); ++k) {
        const formats::Vga6& c = palette.at(static_cast<std::size_t>(kBeamColours) + k);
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

// `shift`: the defender's ships are drawn in colours of their own.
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

}  // namespace

int TacticalEffectArt::frames(int entry) const {
    const auto it = pictures.find(entry);
    return it == pictures.end() ? 0 : static_cast<int>(it->second.size());
}

Expected<std::shared_ptr<const TacticalEffectArt>, std::string> load_tactical_effect_art(
    Assets& assets, const formats::Vga6Palette& palette, bool monsters) {
    auto art = std::make_shared<TacticalEffectArt>();
    std::string error;
    const auto load = [&](std::string_view archive, int entry, int key, bool composed) {
        const auto picture = assets.picture(archive, static_cast<std::size_t>(entry));
        if (!picture) {
            error = picture.error();
            return;
        }
        if (const auto& part = (*picture)->palette; part && part->start == kBeamColours) {
            art->colours[key] = part->colours;
        }
        auto& frames = art->pictures[key];
        for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
            auto sprite = composed ? tactical_sprite(assets, archive, static_cast<std::size_t>(entry), f, {})
                                   : assets.sprite(archive, static_cast<std::size_t>(entry), f);
            if (!sprite) {
                error = sprite.error();
                return;
            }
            frames.push_back(std::move(*sprite));
        }
    };
    for (const int entry : {kEffectField, kEffectBreakUp, kEffectBreakUp + 1, kEffectBreakUp + 2, kEffectBlastSmall,
                            kEffectBlastSphere}) {
        load(kEffectArchive, entry, entry, false);
    }
    load(kBlastArchive, 0, kBlastPictures, false);
    load(kBlastArchive, 1, kBlastPictures + 1, false);
    for (int k = 0; monsters && k < kMonsterEntries; ++k) {
        load(kEffectArchive, kEffectMonsters + k, kEffectMonsters + k, true);
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    const auto weapon = assets.picture(kEffectArchive, kEffectBlastSphere);
    const auto ship = assets.picture(kBlastArchive, 0);
    if (!weapon || !ship || !(*weapon)->palette || !(*ship)->palette) {
        return Unexpected<std::string>{std::format("tactical screen: {}:{} or {}:0 has no palette part", kEffectArchive,
                                                   kEffectBlastSphere, kBlastArchive)};
    }
    art->glass = {blast_glass(palette, *(*weapon)->palette), blast_glass(palette, *(*ship)->palette)};
    return std::shared_ptr<const TacticalEffectArt>{std::move(art)};
}

void draw_tactical_effects(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, std::int32_t tick,
                           const std::vector<TacticalEffectOp>& ops) {
    for (Op op : ops) {
        op.at.x += setup.shift;
        std::shared_ptr<const Sprite> picture;
        if (map.effects) {
            if (const auto it = map.effects->pictures.find(op.entry);
                it != map.effects->pictures.end() && op.frame >= 0 && op.frame < static_cast<int>(it->second.size())) {
                picture = it->second[static_cast<std::size_t>(op.frame)];
            }
        }
        const auto of = std::ranges::find(setup.ships, op.ship, &TacticalShip::slot);
        const auto draw = [&](Point at) {
            const render::BlendTable* glass = op.glass >= 0 ? &map.effects->glass.at(static_cast<std::size_t>(op.glass))
                                              : map.beams   ? &map.beams->glass
                                                            : nullptr;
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
            case Op::Kind::ship:
                if (of != setup.ships.end()) {
                    draw_tactical_mover(surface, map, setup,
                                        {op.ship, op.at.x + setup.view_x * kTacticalCell,
                                         op.at.y + setup.view_y * kTacticalCell, of->facing, tick});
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
}

}  // namespace openmoo2::ui
