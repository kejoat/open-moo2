// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the beams and how a frame of a volley is drawn (docs/re/tactical-animations.md "Beams").
#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <utility>

#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/soft_effects.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;
using render::Sprite;
using Op = TacticalBeamOp;

constexpr std::string_view kBeamArchive = "BEAMS.LBX";
constexpr std::string_view kFirePointArchive = "FIREPTS.LBX";
constexpr std::string_view kSphereArchive = "SPHERSFX.LBX";
constexpr std::size_t kBeamEntries = 153;
constexpr std::size_t kFirstShield = 0x43;
constexpr std::size_t kBall = 0x58;
constexpr int kClassValue = 0xF0;  // a shield picture's values from here on are classes of glass

// The bytes of a raw picture turned as the side of the ship asks for.
struct Mask {
    const Sprite& sprite;
    bool flip_x = false;
    bool flip_y = false;
    [[nodiscard]] int at(int x, int y) const {
        if (x < 0 || y < 0 || x >= sprite.size.w || y >= sprite.size.h) {
            return 0;
        }
        const int sx = flip_x ? sprite.size.w - 1 - x : x;
        const int sy = flip_y ? sprite.size.h - 1 - y : y;
        return sprite.bytes[static_cast<std::size_t>(sy) * static_cast<std::size_t>(sprite.size.w) +
                            static_cast<std::size_t>(sx)];
    }
};

// Is the pixel inside the clip and the screen, and set it there.
bool inside(const Surface& surface, Point p) {
    const auto& clip = surface.clip();
    if (clip && (p.x < clip->x1 || p.x > clip->x2 || p.y < clip->y1 || p.y > clip->y2)) {
        return false;
    }
    return p.x >= 0 && p.y >= 0 && p.x < surface.pixels().width() && p.y < surface.pixels().height();
}

void put(Surface& surface, Point p, int colour) {
    if (inside(surface, p)) {
        surface.pixels().put(p, static_cast<std::uint8_t>(colour));
    }
}

// The size of what a picture shows, without its blank border.
render::Size shown_size(const Sprite& s) {
    int left = s.size.w;
    int top = s.size.h;
    int right = -1;
    int bottom = -1;
    for (int y = 0; y < s.size.h; ++y) {
        for (int x = 0; x < s.size.w; ++x) {
            if (s.bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(s.size.w) +
                        static_cast<std::size_t>(x)] != 0) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    return right < 0 ? render::Size{} : render::Size{right - left + 1, bottom - top + 1};
}

// The shield and field pictures are drawn for one quarter and mirrored for the others.
Mask turned(const Op& op, const Sprite& picture) {
    return {picture, op.facing >= 5 && op.facing <= 11, op.facing >= 9};
}

void draw_glass(Surface& surface, const TacticalBeamArt& art, const Op& op, const Sprite& picture) {
    const Mask mask = turned(op, picture);
    for (int y = 0; y < picture.size.h; ++y) {
        for (int x = 0; x < picture.size.w; ++x) {
            const Point p{op.at.x + x, op.at.y + y};
            const int m = mask.at(x, y);
            if (m != 0 && inside(surface, p)) {  // the brightest spots are plain colours
                put(surface, p,
                    m < kClassValue
                        ? m
                        : art.glass.apply(static_cast<std::uint8_t>(m - kClassValue), surface.pixels().at(p)));
            }
        }
    }
}

// The ship is drawn once more, lighter where the shield covers it, and the shield over it like glass.
void draw_shield(Surface& surface, const TacticalArt& map, const TacticalBeamArt& art, const TacticalSetup& setup,
                 const Op& op, const Sprite& picture) {
    const Mask mask = turned(op, picture);
    for (const TacticalShip& s : setup.ships) {
        if (s.slot != op.ship) {
            continue;
        }
        const auto ship = s.slot == 0 ? map.planet_pixels : tactical_portrait(map, setup, op.ship);
        if (!ship || ship->coding != Sprite::Coding::raw) {
            break;
        }
        const Point off =
            s.slot == 0 ? (setup.planet_size == 2 ? Point{9, 7} : Point{}) : tactical_ship_offset(s.hull, s.facing);
        const Point corner{(s.x - setup.view_x) * kTacticalCell + off.x, (s.y - setup.view_y) * kTacticalCell + off.y};
        const render::Size shown = shown_size(*ship);
        const Point inset{shown.w / 2 - op.diameter / 2, shown.h / 2 - op.diameter / 2};
        for (int y = 0; y < ship->size.h; ++y) {
            for (int x = 0; x < ship->size.w; ++x) {
                const std::uint8_t v =
                    ship->bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(ship->size.w) +
                                static_cast<std::size_t>(x)];
                if (v == 0) {
                    continue;
                }
                const int m = mask.at(x - inset.x, y - inset.y);
                put(surface, {corner.x + x, corner.y + y},
                    m >= kClassValue ? art.brightened.at(static_cast<std::size_t>(m - kClassValue)).at(v) : v);
            }
        }
        break;
    }
    draw_glass(surface, art, op, picture);
}

// A damage number in its frame's colours: hull damage, absorbed by the shield, or people killed.
void draw_number(Surface& surface, const TacticalPanelArt& panel, const Op& op) {
    // Three colours of the digits for every frame: from bright to dark.
    constexpr std::array<std::array<std::uint8_t, 2>, 9> kDamage{{{0xB9, 0xBA},
                                                                  {0xB8, 0xB9},
                                                                  {0xB7, 0xB8},
                                                                  {0xB6, 0xB7},
                                                                  {0xB5, 0xB6},
                                                                  {0xB4, 0xB5},
                                                                  {0xB3, 0xB4},
                                                                  {0xB2, 0xB3},
                                                                  {0xB1, 0xB2}}};
    constexpr std::array<std::array<std::uint8_t, 2>, 9> kAbsorbed{{{0xCC, 0xC5},
                                                                    {0xCC, 0xC5},
                                                                    {0xCC, 0xC5},
                                                                    {0xC4, 0xCC},
                                                                    {0xCB, 0xC4},
                                                                    {0xC3, 0xCB},
                                                                    {0xC3, 0xCB},
                                                                    {0xCA, 0xC3},
                                                                    {0xC2, 0xCA}}};
    constexpr std::array<std::array<std::uint8_t, 2>, 9> kKilled{{{0x57, 0x57},
                                                                  {0x56, 0x57},
                                                                  {0x55, 0x56},
                                                                  {0x54, 0x55},
                                                                  {0x53, 0x54},
                                                                  {0x52, 0x53},
                                                                  {0x51, 0x52},
                                                                  {0x50, 0x51},
                                                                  {0x50, 0x50}}};
    const auto& pair = (op.killed     ? kKilled
                        : op.absorbed ? kAbsorbed
                                      : kDamage)
                           .at(static_cast<std::size_t>(std::clamp(op.frame, 0, 8)));
    render::TextStyle style;
    style.font = 1;
    style.colours = {static_cast<std::uint8_t>(op.killed ? 0x50 : op.absorbed ? 0xC0 : 0xB0), pair[0], pair[1]};
    style.outline_style = 1;
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), *panel.fonts, style, op.at, std::format("{}", op.value),
                      clip ? &*clip : nullptr);
}

}  // namespace

// Loads the beam pictures, colour sets and fire points and builds the shield's glass and brightening tables.
Expected<std::shared_ptr<const TacticalBeamArt>, std::string> load_tactical_beam_art(
    Assets& assets, const formats::Vga6Palette& palette, const formats::Vga6Palette& listed, bool starts_black) {
    auto art = std::make_shared<TacticalBeamArt>();
    const auto colours = assets.picture(kBeamArchive, 0);
    if (!colours || !(*colours)->palette) {
        return Unexpected<std::string>{std::format("tactical screen: {}:0 has no palette part", kBeamArchive)};
    }
    art->colours = (*colours)->palette->colours;
    for (std::size_t entry = 1; entry < kBeamEntries; ++entry) {
        const auto picture = assets.picture(kBeamArchive, entry);
        if (!picture) {
            return Unexpected<std::string>{picture.error()};
        }
        auto& frames = art->pictures[static_cast<int>(entry)];
        for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
            // The original draws the stored frame alone, colour 0 as well; the shields go through a bitmap first.
            auto sprite = entry < kFirstShield || entry == kBall ? assets.sprite(kBeamArchive, entry, f)
                                                                 : tactical_sprite(assets, kBeamArchive, entry, f, {});
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            frames.push_back(std::move(*sprite));
        }
    }
    // A battle starts with the colours of the big explosions in the beams' place, or with black.
    const auto first = assets.picture(kSphereArchive, 0);
    if (!first || !(*first)->palette || (*first)->palette->start != kBeamColours) {
        return Unexpected<std::string>{std::format("tactical screen: {}:0 has no palette part", kSphereArchive)};
    }
    std::copy_n((*first)->palette->colours.begin(),
                std::min(art->first_colours.size(), (*first)->palette->colours.size()), art->first_colours.begin());
    if (starts_black) {
        art->first_colours.fill({});
    }
    const auto points = assets.files().entry(kFirePointArchive, 0);
    if (!points) {
        return Unexpected<std::string>{points.error()};
    }
    constexpr std::size_t kHeader = 4;
    constexpr std::size_t kBlock = 0x310;  // bytes of a colour
    for (std::size_t c = 0; c < art->fire_points.size() && points->size() >= kHeader + (c + 1) * kBlock; ++c) {
        for (std::size_t k = 0; k < kBlock; k += 2) {
            const std::size_t at = kHeader + c * kBlock + k;
            art->fire_points.at(c).push_back(
                static_cast<std::int16_t>(static_cast<std::uint16_t>((*points)[at] | (*points)[at + 1] << 8)));
        }
    }
    std::array<int, render::kBlendClasses> percents{};
    for (std::size_t k = 0; k < percents.size(); ++k) {
        percents.at(k) = 30 + 4 * static_cast<int>(k);
    }
    art->brightened = render::make_brighten_tables(palette, percents, listed);
    // The glass is made after the beams' own colours have been cleared.
    formats::Vga6Palette cleared = palette;
    std::fill_n(cleared.begin() + kBeamColours, 32, formats::Vga6{});
    std::array<formats::BlendColour, formats::kFontBlendCount> glass{};
    for (std::size_t k = 1; k < glass.size(); ++k) {
        const auto i = static_cast<std::uint8_t>(k);
        glass.at(k) = {static_cast<std::uint8_t>(20 + 3 * i), static_cast<std::uint8_t>(13 + 2 * i),
                       static_cast<std::uint8_t>(30 + 2 * i), 63};
    }
    art->glass = render::make_blend_table(cleared, glass);
    return std::shared_ptr<const TacticalBeamArt>{std::move(art)};
}

// The shields and fields of soft_effects.hpp.
void draw_soft_shields(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, bool rest) {
    if (!map.beams) {
        return;
    }
    const auto picture = [&map](const SoftThing& thing, int frame) -> const Sprite* {
        const auto it = map.beams->pictures.find(thing.entry);
        return it == map.beams->pictures.end() || frame >= static_cast<int>(it->second.size())
                   ? nullptr
                   : it->second[static_cast<std::size_t>(frame)].get();
    };
    soft_draw(
        surface, setup, false, rest,
        [&](const SoftThing& thing) {
            const Sprite* s = picture(thing, 0);
            return s == nullptr ? render::Size{} : s->size;
        },
        [&](const SoftThing& thing, int frame, int diameter) {
            const Sprite* s = picture(thing, frame);
            Op op;
            op.at = thing.at;
            op.facing = thing.facing;
            op.ship = thing.ship;
            op.diameter = diameter;
            if (s != nullptr && thing.kind == SoftThing::Kind::shield) {
                draw_shield(surface, map, *map.beams, setup, op, *s);
            } else if (s != nullptr) {
                draw_glass(surface, *map.beams, op, *s);
            }
        });
}

// One picture of a volley: its colours into the palette, then every op in order.
void draw_beam_frame(Surface& surface, const TacticalArt& map, const TacticalPanelArt* panel,
                     const TacticalSetup& setup, const TacticalBeamFrame& frame) {
    formats::Vga6Palette palette = surface.palette();
    std::ranges::copy(frame.colours, palette.begin() + kBeamColours);
    surface.set_palette(palette);
    const auto clip = surface.clip();
    // With `calm` the flashes are drawn and then weakened; what is not one stays as it is.
    std::unique_ptr<CalmFlashes> flashes;
    const auto settle = [&]() {
        if (flashes) {
            flashes->soften(surface);
            flashes.reset();
        }
    };
    // With `epilepsy` the shields and fields flow: all of them are noted first and drawn where the first one stands.
    bool noted = false;
    for (const Op& op : frame.ops) {
        if (soft_effects() && map.beams && (op.kind == Op::Kind::shield || op.kind == Op::Kind::field)) {
            const bool shield = op.kind == Op::Kind::shield;
            soft_note({.kind = shield ? SoftThing::Kind::shield : SoftThing::Kind::field,
                       .ship = shield ? op.ship : -1,
                       .entry = op.entry,
                       .facing = op.facing,
                       .at = {op.at.x + setup.shift.x + setup.view_x * kTacticalCell,
                              op.at.y + setup.shift.y + setup.view_y * kTacticalCell}},
                      {.frame = op.frame,
                       .frames = map.beams->frames(op.entry),
                       .under_fire = op.under_fire,
                       .left = op.left,
                       .diameter = op.diameter});
            noted = true;
        }
    }
    if (soft_effects() && !noted) {
        draw_soft_shields(surface, map, setup, false);  // what still fades
    }
    if (soft_effects()) {
        draw_soft_webs(surface, map, setup, true);
    }
    for (Op op : frame.ops) {
        if (soft_effects() && (op.kind == Op::Kind::shield || op.kind == Op::Kind::field)) {
            settle();
            if (std::exchange(noted, false)) {
                draw_soft_shields(surface, map, setup, false);
            }
            continue;
        }
        if (!(op.kind != Op::Kind::number)) {
            settle();
        } else if (!flashes) {
            flashes = std::make_unique<CalmFlashes>(surface);
        }
        op.at = {op.at.x + setup.shift.x, op.at.y + setup.shift.y};
        op.to = {op.to.x + setup.shift.x, op.to.y + setup.shift.y};
        std::shared_ptr<const Sprite> picture;
        if (map.beams) {
            if (const auto it = map.beams->pictures.find(op.entry);
                it != map.beams->pictures.end() && op.frame >= 0 && op.frame < static_cast<int>(it->second.size())) {
                picture = it->second[static_cast<std::size_t>(op.frame)];
            }
        }
        switch (op.kind) {
            case Op::Kind::line:
                render::draw_colour_line(surface.pixels(), op.at, op.to, op.colours, clip ? &*clip : nullptr);
                break;
            case Op::Kind::dot:
                put(surface, op.at, op.colours.front());
                break;
            case Op::Kind::picture:
                if (picture) {
                    surface.draw(*picture, op.at);
                }
                break;
            case Op::Kind::centred:
                if (picture) {
                    surface.draw(*picture, {op.at.x - picture->size.w / 2, op.at.y - picture->size.h / 2});
                }
                break;
            case Op::Kind::shield:
                if (picture) {
                    draw_shield(surface, map, *map.beams, setup, op, *picture);
                }
                break;
            case Op::Kind::field:
                if (picture) {
                    draw_glass(surface, *map.beams, op, *picture);
                }
                break;
            case Op::Kind::number:
                if (panel != nullptr && panel->fonts) {
                    draw_number(surface, *panel, op);
                }
                break;
        }
    }
    settle();
}

}  // namespace openmoo2::ui
