// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What happens in a tactical battle, told while it happens (issue #252, docs/re/tactical-animations.md): the screen
// shows it as an animation. The events are a report only: the battle runs the same way, with the same draws of the
// random numbers, whether somebody listens or not.
#include <cstdint>
#include <functional>
#include <vector>

namespace openmoo2::sim {

struct TacticalState;

// The stored energy of a ship is released like a beam of this number, which is in no weapon table.
inline constexpr int kShotStoredEnergy = 46;

// The shots of one weapon slot in a volley of beams.
struct TacticalShot {
    int weapon = 0;
    int count = 0;  // shots fired
    int mods = 0;
    int damage = 0;           // done behind the shield, all shots together
    int absorbed = 0;         // taken by the shield
    bool shield_hit = false;  // a shield facing took a shot
    bool hull_hit = false;    // a shot got through
    bool reflected = false;   // thrown back at the firing ship: damage and absorbed are the firing ship's
    friend bool operator==(const TacticalShot&, const TacticalShot&) = default;
};

struct TacticalEvent {
    enum class Kind : std::uint8_t {
        flight_begin,  // `ship` starts from pixel (x, y) to (x2, y2); turns and flight steps follow
        turn_begin,    // `ship` is ordered to turn where it is, its move points are still there
        turn_step,     // `ship` has turned to its next facing
        flight_step,   // `ship` has come to pixel (x, y) and looks to `facing`
        flight_end,    // `ship` has arrived
        fire_begin,    // `ship` is about to fire: nothing of it is counted yet
        view,          // the view has been moved to the target
        volley,        // `ship` at pixel (x, y) has fired `shots` at `target` (a stack: `at_stack`) at pixel (x2, y2)
    };
    Kind kind = Kind::flight_begin;
    int ship = -1;
    int target = -1;
    bool at_stack = false;
    bool visible = true;  // a part of the ship is on the screen (turn_step)
    int x = 0;            // pixels of the whole map, 20 a cell
    int y = 0;
    int x2 = 0;
    int y2 = 0;
    int centre = 0;  // volley: from (x, y) and (x2, y2) to the middle of the picture, the same both ways
    int centre2 = 0;
    int bearing = 0;  // volley: where the target is as the firing ship sees it, in degrees
    int facing = 0;
    int from = 0;  // the facing before the whole turn (turn_step)
    std::vector<TacticalShot> shots{};
};

// Called in the middle of the rules with the state of that moment; it must not change anything.
using TacticalListener = std::function<void(const TacticalEvent& event, const TacticalState& state)>;

}  // namespace openmoo2::sim
