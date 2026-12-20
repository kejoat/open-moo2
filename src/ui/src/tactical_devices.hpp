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
    [[nodiscard]] const render::Sprite* picture(int entry, int frame) const;  // null: there is none
};

// `palette`: the battle's; `hole`: a ship of the battle can make a black hole (the glass of the webs depends on it).
[[nodiscard]] Expected<std::shared_ptr<const TacticalDeviceArt>, std::string> load_tactical_devices(
    Assets& assets, const formats::Vga6Palette& palette, bool hole);

// A ship with everything that surrounds it. `cell`: the corner of its cells on the screen; `apart`: the ship of an
// animation, drawn over the others.
void draw_tactical_ship(Surface& surface, const TacticalArt& art, const TacticalSetup& setup, const TacticalShip& ship,
                        const render::Sprite& picture, render::Point cell, std::int32_t tick, bool apart);

// The beams of the ships that hold another one, below all ships.
void draw_tactical_tractors(Surface& surface, const TacticalArt& art, const TacticalSetup& setup);

// A picture laid along the line from `a` to `b`: its left edge at `a`, as long as the line, turned in whole degrees.
// Values from 0xF0 on are classes of `glass`.
void draw_sprite_line(Surface& surface, const render::Sprite& picture, render::Point a, render::Point b,
                      const render::BlendTable& glass);

}  // namespace openmoo2::ui
