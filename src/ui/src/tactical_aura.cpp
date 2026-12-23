// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "tactical_aura.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>

namespace openmoo2::ui {
namespace {

constexpr std::string_view kEffectArchive = "CMBTSFX.LBX";
// Entry of the ring of stored energy for each hull class; a small hull has a small ring.
constexpr std::array<std::size_t, 6> kEntryEnergy{0x33, 0x32, 0x32, 0x31, 0x30, 0x30};

}  // namespace

// Half the width of the cells a ship of this hull class covers.
std::int32_t tactical_ship_middle(std::int32_t hull) {
    return hull == 0 ? 10 : hull <= 2 ? 20 : 30;
}

// Loads the energy pictures of the six hull classes.
std::string load_tactical_auras(Assets& assets, TacticalArt& art) {
    for (std::size_t hull = 0; hull < kEntryEnergy.size(); ++hull) {
        const std::size_t entry = kEntryEnergy.at(hull);
        const auto picture = assets.picture(kEffectArchive, entry);
        if (!picture) {
            return picture.error();
        }
        for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
            auto sprite = assets.sprite(kEffectArchive, entry, f);
            if (!sprite) {
                return sprite.error();
            }
            art.energy.at(hull).push_back(std::move(*sprite));
        }
    }
    return {};
}

// The glow of a ship that has stored energy, centred on its cells.
void draw_tactical_energy(Surface& surface, const TacticalArt& art, const TacticalShip& ship, render::Point cell,
                          std::int32_t tick, bool apart) {
    const auto& frames = art.energy.at(static_cast<std::size_t>(std::clamp(ship.hull, 0, 5)));
    if (!ship.charged || frames.empty()) {
        return;
    }
    const auto count = static_cast<std::int32_t>(frames.size());
    const std::int32_t frame = apart ? 1 % count : (tick / 2 + ship.slot) % count;
    const auto& picture = frames.at(static_cast<std::size_t>(std::max(0, frame)));
    const std::int32_t middle = tactical_ship_middle(ship.hull);
    surface.draw(*picture, {cell.x + middle - picture->size.w / 2, cell.y + middle - picture->size.h / 2});
}

}  // namespace openmoo2::ui
