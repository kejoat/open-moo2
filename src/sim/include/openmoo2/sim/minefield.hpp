// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the minefield round a star system does to a ship it hits (0x3868F, docs/re/combat.md): the one place for these
// numbers, used by both kinds of battle and by the help of the Remake that tells them (#759). The chance of a hit is a
// rule table (CombatRules::net_chance, by hull class).
namespace openmoo2::sim {

// The points of one hit: evenly from `least` to `most`, one draw of rnd(most - least + 1).
struct MinefieldPoints {
    int least = 0;
    int most = 0;
    // The argument of the draw, and what is added to it.
    [[nodiscard]] constexpr int range() const noexcept { return most - least + 1; }
    [[nodiscard]] constexpr int base() const noexcept { return least - 1; }
};

inline constexpr MinefieldPoints kMinefieldPlayed{150, 550};    // a tactical battle: spent in blows
inline constexpr MinefieldPoints kMinefieldAutomatic{75, 275};  // an automatic battle: at once, without the shield
// A tactical battle spends the points in blows of this size, the last one whole; the shield takes its part of each.
inline constexpr int kMinefieldBlow = 20;
// What such a hit does before the shield: the points rounded up to whole blows.
[[nodiscard]] constexpr int minefield_blows(int points) noexcept {
    return (points + kMinefieldBlow - 1) / kMinefieldBlow * kMinefieldBlow;
}

}  // namespace openmoo2::sim
