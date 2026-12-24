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
inline constexpr int kEffectBombHit = 0x07;
inline constexpr int kEffectTransport = 0x0F;
inline constexpr int kBombPictures = 0x200;  // falling bombs, sixteen facings; then those with a biological load
// Special devices at work.
inline constexpr int kEffectFieldBeam = 0x01;
inline constexpr int kEffectHoldBeam = 0x02;
inline constexpr int kEffectSpinBeam = 0x08;
inline constexpr int kEffectWebBall = 0x0E;
inline constexpr int kEffectWebOpens = 0x24;  // four by hull: small, two middle classes, large, the largest two
inline constexpr int kEffectConverterBeam = 0x28;
inline constexpr int kEffectConverterHit = 0x29;
inline constexpr int kEffectRetreat = 0x2A;
inline constexpr int kEffectHoleBeam = 0x2F;
inline constexpr int kEffectSpinColours = 0x44;

struct TacticalEffectArt {
    std::shared_ptr<RunningFrames> running = std::make_shared<RunningFrames>();  // shared by all battles
    std::map<int, std::vector<std::shared_ptr<const render::Sprite>>> pictures{};
    struct Colours {
        std::size_t first = 0;  // counted from kBeamColours
        std::vector<formats::Vga6> colours{};
    };
    std::map<int, Colours> colours{};           // palette entries that the picture sets
    std::array<render::BlendTable, 3> glass{};  // the blasts of weapons, those of ships, and the converter's hit
    [[nodiscard]] int frames(int entry) const;  // 0: no such picture
};
// `monsters`: there are some in the battle, with break-up pictures of their own.
[[nodiscard]] Expected<std::shared_ptr<const TacticalEffectArt>, std::string> load_tactical_effect_art(
    Assets& assets, const formats::Vga6Palette& palette, bool monsters);

// One thing drawn over the map, after the ship that is drawn apart; the list of a frame is drawn in order. All places
// are pixels of the screen.
struct TacticalEffectOp {
    enum class Kind : std::uint8_t {
        picture,    // frame of an entry with its corner at `at`
        centred,    // the same with its middle there
        ship,       // ship `ship` with the corner of its cells at `at`
        wreck,      // the same ship shrunk to `percent` and turned by `turn` facings, its middle at `at`
        line,       // the picture laid along the line from `at` to `to`
        field,      // the glass ball of a held ship, shrunk to `percent`, round ship `ship` with its middle at `at`
        cloaked,    // ship `ship` darkened by `turn` steps with map `frame` of the cloak, its cells' corner at `at`
        scattered,  // the same ship without `percent` of its pixels
        leaving,    // the flash in front of ship `ship`, its cells' corner at `at`, and the ship `to.x` pixels further,
                    // cut off at the middle of the flash; `turn`: from the corner to the ship's middle
        monster,    // frame of a monster that breaks up, in place of ship `ship` with the corner of its cells at `at`
    };
    Kind kind = Kind::picture;
    render::Point at{};
    render::Point to{};
    int entry = 0;
    int frame = 0;
    int glass = -1;  // table of TacticalEffectArt; -1: the one of the shields, or one of these
    static constexpr int kWebGlass = 10, kHoldGlass = 11, kOpaque = 12;
    int ship = -1;
    int turn = 0;  // facings the ship (or the wreck) is turned further
    int percent = 100;
    friend bool operator==(const TacticalEffectOp&, const TacticalEffectOp&) = default;
};

// `tick`: of the ships' engines.
void draw_tactical_effects(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, std::int32_t tick,
                           const std::vector<TacticalEffectOp>& ops);

}  // namespace openmoo2::ui
