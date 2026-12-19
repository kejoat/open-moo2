// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The lines a beam of the tactical screen is made of (docs/re/tactical-animations.md "The bolt").
#include <array>
#include <vector>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/tactical_beams.hpp"

namespace openmoo2::ui {

// A beam that mixes its own colours, 8-bit RGB values: the bolt's body and its core.
struct BeamMix {
    std::array<int, 3> body{};
    std::array<int, 3> core{};
    int strength = 0;  // 0..2
    int style = 0;     // 0 thin bolt, 1 wide bolt, 2 whole line at once, 3 broad ray
    int strong_style = 0;
    int length = 0;
    int speed = 0;  // pixels a frame
    int width = 0;  // a wide bolt's extra colours beside the core
};
// The sixteen colours of such a beam: the body's colour from dark to full, across to the core's colour, and the core
// brighter than full. 6-bit values.
[[nodiscard]] std::array<formats::Vga6, 16> mixed_colours(const BeamMix& mix);

struct Bolt {
    struct Part {  // colours of a strand, from `base` on
        int from = 0;
        int to = 0;
    };
    int base = 0;
    int colours = 0;
    int chance = 0;  // percent of the pixels that jump by up to `jitter` colours
    int jitter = 0;
    int frame = 0;
    bool dots = false;       // a star at the head
    bool from_point = true;  // wide: all strands start at one point
    bool tip = false;        // a light head
    bool rising = true;      // the core's colours rise to the head
    bool pulse = false;      // every eighth pixel is lighter; they move with `frame`
    Part core{};
    Part beside{};   // the strands next to it
    Part outside{};  // wide: the outermost two
};
using BeamOps = std::vector<TacticalBeamOp>;
void add_bolt(BeamOps& ops, sim::Rng& rng, render::Point a, render::Point b, const Bolt& bolt);
void add_wide_bolt(BeamOps& ops, sim::Rng& rng, render::Point a, render::Point b, const Bolt& bolt);
// The beam from `tail` to `head` on its way from `from` to `to`; the styles 2 and 3 fill the whole way.
struct BeamWay {
    render::Point from{};
    render::Point to{};
    render::Point tail{};
    render::Point head{};
};
void add_mixed_beam(BeamOps& ops, sim::Rng& rng, const BeamWay& way, const BeamMix& mix, int frame, int base);

}  // namespace openmoo2::ui
