// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Values implicit in older rules and recordings. An explicit row of these values has the same rules hash.
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace openmoo2::battle_rule_defaults {

template <std::size_t N>
struct Row {
    std::string_view name;
    std::array<std::int32_t, N> values;
    std::int32_t minimum, maximum;
};

inline constexpr Row<4> missile_speed{"combat.missile_speed", {12, 20, 24, 4}, 0, 60};
inline constexpr Row<4> missile_defence{"combat.missile_defence", {-10, 15, 40, 70}, -200, 200};
inline constexpr Row<4> missile_hp{"combat.missile_hp", {4, 8, 12, 16}, 1, 60};
inline constexpr Row<4> fighter_speed{"combat.fighter_speed", {6, 8, 8, 10}, 2, 60};
inline constexpr Row<4> fighter_hp{"combat.fighter_hp", {6, 10, 8, 4}, 1, 60};
inline constexpr Row<4> fighter_shots{"combat.fighter_shots", {1, 2, 1, 4}, 1, 20};
inline constexpr Row<2> flyer_defence{"combat.flyer_defence", {5, 50}, 0, 100};
inline constexpr Row<1> torpedo_hp{"combat.torpedo_hp", {5}, 1, 60};
inline constexpr Row<2> torpedo_loss{"combat.torpedo_loss", {5, 15}, 0, 100};
inline constexpr Row<9> tractors{"combat.tractors_to_hold", {1, 2, 3, 4, 5, 6, 7, 8, 9}, 1, 32};
inline constexpr Row<2> reach{"combat.weapon_reach", {8, 5}, 1, 30};
inline constexpr Row<1> tractor_reach{"combat.tractor_reach", {4}, 1, 30};
// Zero keeps the radius derived from the player's effect picture.
inline constexpr Row<5> blast_ships{"combat.blast_ships", {0, 0, 0, 0, 0}, 0, 300};
inline constexpr Row<5> blast_stacks{"combat.blast_stacks", {0, 0, 0, 0, 0}, 0, 300};
inline constexpr Row<4> speed_bonus{"combat.speed_bonus", {2, 4, 5, 4}, 0, 7};
inline constexpr Row<1> minimum_speed{"combat.minimum_speed", {1}, 1, 7};
inline constexpr Row<5> rack_shots{"design.rack_shots", {2, 5, 10, 15, 20}, 1, 50};
inline constexpr Row<5> rack_cost{"design.rack_cost", {10, 20, 30, 35, 40}, 0, 250};
inline constexpr Row<5> rack_space{"design.rack_space", {10, 20, 30, 35, 40}, 0, 250};
inline constexpr Row<2> arc_cost{"design.arc_cost", {25, 50}, 0, 250};
inline constexpr Row<2> arc_space{"design.arc_space", {25, 50}, 0, 250};

struct Defaults {
    std::string_view name;
    std::span<const std::int32_t> values;

    template <std::size_t N>
    constexpr Defaults(const Row<N>& row) : name(row.name), values(row.values) {}
};

inline constexpr std::array<Defaults, 21> rows{
    missile_speed, missile_defence, missile_hp, fighter_speed, fighter_hp,    fighter_shots, flyer_defence,
    torpedo_hp,    torpedo_loss,    tractors,   reach,         tractor_reach, blast_ships,   blast_stacks,
    speed_bonus,   minimum_speed,   rack_shots, rack_cost,     rack_space,    arc_cost,      arc_space,
};

}  // namespace openmoo2::battle_rule_defaults
