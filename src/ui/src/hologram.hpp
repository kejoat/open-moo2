// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Takes the hologram effect out of a frame of a turning picture and leaves its lines and edges (#3051). The effect
// mixes every dot with one dark colour: whole rows in a rhythm of three, or single dots at random, by a share of their
// own. So bright dots lose much and dark ones next to nothing (docs/re/breakthrough-scene.md).
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

struct DotColour {
    double r = 0, g = 0, b = 0;  // 0 to 63, as in the palettes
    [[nodiscard]] double light() const noexcept { return (r + g + b) / 3; }
};

// A frame in full colours, row by row; `solid` = the dot belongs to the thing.
struct Dots {
    render::Size size{};
    std::vector<DotColour> colour{};
    std::vector<std::uint8_t> solid{};
};

// How much darker each row is than the rows round it, as a logarithm: 0 = not at all. Only one or two dark rows
// together count. The things have such rows themselves: seams, and a faint rhythm of three in all their frames.
[[nodiscard]] std::vector<double> dips_of_rows(const Dots& dots);

// Gives the darkened rows their light back, row by row; what is almost lost comes from the rows beside them. `own`: the
// dips the thing has by itself, which stay. What goes beyond them counts only where the same follows three or four rows
// away, because a seam may have moved to another row.
void lift_rows(Dots& dots, const std::vector<double>& own);

// How much the light changes from dot to dot along the rows; the noise of the effect makes it larger.
[[nodiscard]] double roughness(const Dots& dots);

// Mixes each dot with those near it whose surroundings look alike, as far as `noise` (in the measure of `roughness`)
// reaches. A third of the fine texture stays.
void smooth_noise(Dots& dots, double noise);

}  // namespace openmoo2::ui
