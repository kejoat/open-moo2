// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The units of a missile or fighter stack and the beams of attacking fighters, as far as they matter for the rules: the
// pictures of a fighter attack can leave random draws behind (docs/re/tactical-ai.md section 9,
// docs/re/original-bugs.md Q8). The screen draws the same units and beams (docs/re/tactical-animations.md "Fighters").
#include <optional>
#include <vector>

namespace openmoo2::sim {

// A unit's place relative to the middle of its stack, in pixels.
struct UnitPlace {
    int x = 0;
    int y = 0;
    friend bool operator==(const UnitPlace&, const UnitPlace&) = default;
};

// Fighters drawn for a stack of `count` (four for each fighter): 1 to 9.
[[nodiscard]] int fighter_units(int count) noexcept;
// Places of `n` (1..9) units round the middle of their stack, in the order they are drawn; two or three units stand
// differently on odd and even stardates.
[[nodiscard]] std::vector<UnitPlace> missile_formation(int n, int facing, bool odd_date);

// How the beam of a fighter flies, by its weapon; nothing for a weapon without a beam.
struct FighterBeam {
    int length = 0;
    int speed = 0;  // pixels a picture
};
[[nodiscard]] std::optional<FighterBeam> fighter_beam_look(int weapon) noexcept;
// Pictures a fighter's beam lasts over `range` pixels, and the first one in which its head is at the target.
struct FighterBeamTime {
    int frames = 0;
    int hit = 0;
};
[[nodiscard]] FighterBeamTime fighter_beam_time(const FighterBeam& beam, int range) noexcept;

// An attack: the middle of the stack, the middle of the target (pixels of the map).
struct FighterAttack {
    int weapon = 0;  // the fighters' beam weapon
    int count = 0;
    int facing = 0;
    bool odd_date = false;
    int x = 0;
    int y = 0;
    int target_x = 0;
    int target_y = 0;
};
// How many rnd(3) the pictures of the attack leave behind in the game's random stream. Every picture puts the random
// state back, but the one in which a unit is asked for after the beam of the unit before it is over ends the pictures
// at once and keeps the draws of the units drawn so far.
[[nodiscard]] int fighter_attack_draws(const FighterAttack& attack);

}  // namespace openmoo2::sim
