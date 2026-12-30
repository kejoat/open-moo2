// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What special devices leave on the battle's map (docs/re/tactical-animations.md "States of a ship"): cloaked ships,
// ships that are held by a field, a web or a black hole, and the beams between a ship and the one it holds.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

struct TacticalDeviceArt {
    std::map<int, std::vector<std::shared_ptr<const render::Sprite>>> pictures{};  // by entry of CMBTSFX.LBX
    std::vector<std::shared_ptr<const render::Sprite>> cloak{};                    // how dark each pixel of a ship gets
    render::BlendTable tractor{};
    render::BlendTable hole{};
    render::BlendTable web{};
    render::BlendTable dim_web{};  // the same a little weaker, for `epilepsy`
    [[nodiscard]] const render::Sprite* picture(int entry, int frame) const;  // null: there is none
};

// `palette`: the battle's; `hole`: a ship of the battle can make a black hole (the glass of the webs depends on it).
[[nodiscard]] Expected<std::shared_ptr<const TacticalDeviceArt>, std::string> load_tactical_devices(
    Assets& assets, const formats::Vga6Palette& palette, bool hole);

// A ship with everything that surrounds it. `cell`: the corner of its cells on the screen; `apart`: the ship of an
// animation, drawn over the others.
void draw_tactical_ship(Surface& surface, const TacticalArt& art, const TacticalSetup& setup, const TacticalShip& ship,
                        const render::Sprite& picture, render::Point cell, std::int32_t tick, bool apart);

// With `signs`: the shape of its side beside the ship; also drawn again over the ring of the selected one.
void draw_tactical_ship_sign(Surface& surface, const TacticalArt& art, const TacticalSetup& setup,
                             const TacticalShip& ship, const render::Sprite& picture, render::Point cell);

// The beams of the ships that hold another one, below all ships.
void draw_tactical_tractors(Surface& surface, const TacticalArt& art, const TacticalSetup& setup);

// A picture laid along the line from `a` to `b`: its left edge at `a`, as long as the line, turned in whole degrees.
// Values from 0xF0 on are classes of `glass`; null: they are colours as well.
void draw_sprite_line(Surface& surface, const render::Sprite& picture, render::Point a, render::Point b,
                      const render::BlendTable* glass);

// A ship's picture that gets dark or bright again (0x33dc3): `level` 0 is the ship as it is, 6 the cloak that keeps it
// dark, more leaves nothing in the end. `map`: which of the sixteen pictures of the darkness.
void draw_tactical_cloaking(Surface& surface, const TacticalArt& art, const render::Sprite& ship, render::Point at,
                            std::int32_t level, std::int32_t map);

// The glass ball round a ship that a field holds, with the ship's middle at `middle`; less than 100 `percent`: it is
// still growing.
void draw_tactical_field(Surface& surface, const TacticalArt& art, const TacticalShip& ship, render::Point middle,
                         std::int32_t percent);

}  // namespace openmoo2::ui
