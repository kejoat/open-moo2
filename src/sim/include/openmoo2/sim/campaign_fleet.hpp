// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A ship between campaign maps. No position, damage, prices or pointers to old records.
#include <functional>

#include "openmoo2/sim/design_spec.hpp"

namespace openmoo2::sim {

struct Mission;
struct MissionState;
class RecordTable;
struct TurnState;
struct TurnRules;
struct DesignRules;

// The highest numbers of a crew that fleet_numbers() takes. Battles raise the experience without a limit
// (tactical_end.cpp).
inline constexpr int kMostCrewLevel = 5, kMostCrewExperience = 32766;
inline constexpr int kLastShipKind = 4;  // 0 a warship, 1, 2 and 4 the ships without weapons, -1 one we do not know

struct FleetShip {
    DesignSpec design{};
    int kind = 0, drive = 0, armour = 0;
    int level = 0, experience = 0, officer = -1;
    bool captured = false, refitting = false;
    std::uint64_t extra = 0;  // AI ships can have more devices than the eight BUILD slots
    int source = -1;          // position in the bag for an arrival, design slot for a blueprint
    friend bool operator==(const FleetShip&, const FleetShip&) = default;
};

enum class ShipPass { ready, unsupported, locked, size, officer, space, left, unknown, absent };

// Check the portable numbers first, then the parts against this map's rules.
[[nodiscard]] FleetShip fleet_record(const RecordTable& records, int row, int slot = -1);
void write_parts(DesignRecordBytes& bytes, const FleetShip& ship);
// The record of a ship that nobody builds, the guardian's prize or one of the invaders; nothing for any other.
[[nodiscard]] std::optional<DesignRecordBytes> fixed_design(const FleetShip& ship, const DesignRules& rules);
// Whether it is such a ship. 0.167 and 0.168 knew it only with the parts of its first day (#2860).
[[nodiscard]] bool built_by_nobody(const FleetShip& ship);
[[nodiscard]] bool fleet_numbers(const FleetShip& ship);
[[nodiscard]] ShipPass ship_pass(const TurnState& game, const TurnRules& rules, int who, const FleetShip& ship);
// Whether the ship cannot fly without a technology that `blocked` names: its hull, kind, drive, armour or a part.
[[nodiscard]] bool fleet_uses(const DesignRules& rules, const FleetShip& ship, const std::function<bool(int)>& blocked);
[[nodiscard]] int fleet_room(const TurnState& game);
// A null ship asks for the author's reserve design. Returns the new slot, or -1.
[[nodiscard]] int land_ship(TurnState& game, const TurnRules& rules, const Mission& mission, MissionState& state,
                            const FleetShip* ship);
[[nodiscard]] ShipPass install_design(TurnState& game, const TurnRules& rules, int who, const FleetShip& ship);

}  // namespace openmoo2::sim
