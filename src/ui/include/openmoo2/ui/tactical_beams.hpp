// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The beams of the tactical screen (docs/re/tactical-animations.md "Beams"): the shots of one volley become a list of
// frames, each with what is drawn over the map. Everything that flickers (the spread of a miss, the bolts' colours)
// comes from a copy of the battle's random state, as in the original, which puts the state back afterwards.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::ui {

struct TacticalArt;
struct TacticalPanelArt;
struct TacticalSetup;
class Surface;

// Pictures and tables from the player's data.
struct TacticalBeamArt {
    std::map<int, std::vector<std::shared_ptr<const render::Sprite>>> pictures{};  // BEAMS.LBX entry -> its frames
    std::vector<formats::Vga6> colours{};  // colour sets of 16 for the weapons that do not mix their own
    // FIREPTS.LBX: where a ship's weapons sit in its picture: [colour][picture * 8 + point (0..3) * 2 + axis]
    std::array<std::vector<std::int16_t>, 8> fire_points{};
    std::array<formats::Vga6, 32> first_colours{};  // of the palette entries of the beams until one is fired
    render::BlendTable glass{};                     // a shield over the map
    render::BrightenTables brightened{};            // the ship behind it
    [[nodiscard]] int frames(int entry) const;
};
// `palette`: the battle's palette; `listed`: that of the screen before it (render::make_brighten_tables).
[[nodiscard]] Expected<std::shared_ptr<const TacticalBeamArt>, std::string> load_tactical_beam_art(
    Assets& assets, const formats::Vga6Palette& palette, const formats::Vga6Palette& listed, bool starts_black = false);

// One thing drawn over the map; the list of a frame is drawn in order.
struct TacticalBeamOp {
    enum class Kind : std::uint8_t {
        picture,  // frame of an entry with its top-left corner at `at`
        centred,  // the same with its middle there
        line,     // from `at` to `to`, a colour for every pixel
        dot,      // one pixel
        shield,   // a shield picture over ship `ship`, which shines through it
        field,    // the field that throws a beam back: a glass picture turned to `facing`
        number,   // damage done (`absorbed`: by the shield)
    };
    Kind kind = Kind::picture;
    render::Point at{};
    render::Point to{};
    int entry = 0;
    int frame = 0;
    int ship = -1;            // shield
    int facing = 0;           // shield, field: 0..15, where the shot comes from
    int diameter = 0;         // shield
    bool under_fire = false;  // shield, field: shots keep it in the row it repeats
    int left = 0;             // shield, field: pictures until it is over, this one included (soft_effects.hpp)
    int value = 0;            // number
    bool absorbed = false;
    bool killed = false;                  // number: people
    std::vector<std::uint8_t> colours{};  // line; dot: one
};

inline constexpr int kBeamColours = 144;  // palette entries 144..175: sixteen for each of the two beams on the screen
struct TacticalBeamFrame {
    std::vector<TacticalBeamOp> ops{};
    std::array<formats::Vga6, 32> colours{};
    std::vector<audio::EffectOrder> effects{};
    int balls = 0;           // as TacticalVolley::balls, after this frame
    int field_pictures = 0;  // as TacticalVolley::field_pictures, after this frame
    int unseen = 0;          // pictures the original drew just before this one but never showed; each took a tick
    int units_lost = 0;      // the units a target stack had lost when the map of this picture was drawn
    // The units of the fighter stack are drawn apart, without their tremble, below the beams (a fighter attack).
    bool fighters_apart = false;
};

// What the plan needs to know about a ship (or the planet slot) besides the event.
struct TacticalBeamShip {
    int size = 0;  // shield size 0..7: the hull's, or the planet's
    int hull = 0;
    int owner = 0;    // the side, at most 7 for an empire and 8 for any other
    int colour = 0;   // the owner's colour (the fire points' table)
    int picture = 0;  // design picture number
    int facing = 0;
    int edge = -1;  // the size that ends a beam at the shield if it is another one: a planet has that of its hull class
};
struct TacticalVolley {
    sim::TacticalEvent event{};
    std::uint32_t seed = 0;  // the battle's random state when the volley is shown
    int view_x = 0;          // pixels
    int view_y = 0;
    std::array<formats::Vga6, 32> colours{};  // that the beams before it left
    int balls = 0;  // balls at the head of a beam drawn in this battle: the picture steps with each of them
    // Pictures of a field that throws beams back shown in this battle: the original never starts again at the first
    // one, so the field is seen in full only once and lights up shortly for every later beam.
    int field_pictures = 0;
    TacticalBeamShip from{};
    TacticalBeamShip to{};
};
// Whether a sound of a volley belongs to what the beam reaches (its shield or hull), not to the shot (#1979).
[[nodiscard]] bool at_the_target(audio::Effect effect) noexcept;
// A beam that goes back names the places of its sounds itself (EffectOrder::spot): the volley knows only its own way.
// `art` may be null (tests without the player's data): the frames are counted as if it were there.
[[nodiscard]] std::vector<TacticalBeamFrame> plan_beams(const TacticalVolley& volley, const TacticalBeamArt* art);
// What a stack of missiles does to ship `volley.to` with its middle at (event.x, event.y): the shield lights up once
// where they came from, and the damage rises.
[[nodiscard]] std::vector<TacticalBeamFrame> plan_stack_hit(const TacticalVolley& volley, const TacticalBeamArt* art);

// What the fighters of a stack do in an attack on the ship (or stack) at `volley.event` (x2, y2): a beam from each of
// their `units` (map pixels, relative to the stack's middle) until it is over, then the damage rises.
[[nodiscard]] std::vector<TacticalBeamFrame> plan_fighter_attack(const TacticalVolley& volley,
                                                                 const std::vector<render::Point>& units,
                                                                 const TacticalBeamArt* art);

void draw_beam_frame(Surface& surface, const TacticalArt& map, const TacticalPanelArt* panel,
                     const TacticalSetup& setup, const TacticalBeamFrame& frame);

}  // namespace openmoo2::ui
