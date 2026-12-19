// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Explosions and fields of the tactical screen (docs/re/tactical-animations.md "Missiles and torpedoes", "A ship
// breaks up", "Blasts"): the pictures from the player's data, and what one frame draws over the map.
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::ui {

struct TacticalArt;
struct TacticalSetup;
class Surface;

// Entries of CMBTSFX.LBX; those of SPHERSFX.LBX come after kBlastPictures.
inline constexpr int kEffectField = 0x00;
inline constexpr int kEffectBreakUp = 0x03;  // small, middle and large hulls
inline constexpr int kEffectBlastSmall = 0x06;
inline constexpr int kEffectBlastSphere = 0x34;
inline constexpr int kEffectMonsters = 0x45;  // two for each kind of monster: the larger hulls and the others
inline constexpr int kBlastPictures = 0x100;

struct TacticalEffectArt {
    std::map<int, std::vector<std::shared_ptr<const render::Sprite>>> pictures{};
    std::map<int, std::vector<formats::Vga6>> colours{};  // palette entries from kBeamColours on, set by the picture
    std::array<render::BlendTable, 2> glass{};            // the blasts of weapons, and those of ships
    [[nodiscard]] int frames(int entry) const;            // 0: no such picture
};
// `monsters`: there are some in the battle, with break-up pictures of their own.
[[nodiscard]] Expected<std::shared_ptr<const TacticalEffectArt>, std::string> load_tactical_effect_art(
    Assets& assets, const formats::Vga6Palette& palette, bool monsters);

// One thing drawn over the map, after the ship that is drawn apart; the list of a frame is drawn in order. All places
// are pixels of the screen.
struct TacticalEffectOp {
    enum class Kind : std::uint8_t {
        picture,  // frame of an entry with its corner at `at`
        centred,  // the same with its middle there
        ship,     // ship `ship` with the corner of its cells at `at`
        wreck,    // the same ship shrunk to `percent` and turned by `turn` facings, its middle at `at`
        monster,  // frame of a monster that breaks up, in place of ship `ship` with the corner of its cells at `at`
    };
    Kind kind = Kind::picture;
    render::Point at{};
    int entry = 0;
    int frame = 0;
    int glass = -1;  // table of TacticalEffectArt; -1: the one of the shields
    int ship = -1;
    int turn = 0;
    int percent = 100;
    friend bool operator==(const TacticalEffectOp&, const TacticalEffectOp&) = default;
};

// `tick`: of the ships' engines.
void draw_tactical_effects(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, std::int32_t tick,
                           const std::vector<TacticalEffectOp>& ops);

}  // namespace openmoo2::ui
