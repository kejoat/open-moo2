// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What happens in a tactical battle, told while it happens (issue #252, docs/re/tactical-animations.md): the screen
// shows it as an animation. The events are a report only: the battle runs the same way, with the same draws of the
// random numbers, whether somebody listens or not.
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/sim/combat.hpp"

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

// A ship that a blast shakes, moved by so many pixels for one picture.
struct TacticalShake {
    int ship = 0;
    int dx = 0;
    int dy = 0;
    friend bool operator==(const TacticalShake&, const TacticalShake&) = default;
};
// What a blast did to a ship.
struct TacticalHarm {
    int ship = 0;
    int damage = 0;
    int absorbed = 0;
    friend bool operator==(const TacticalHarm&, const TacticalHarm&) = default;
};

struct TacticalEvent {
    enum class Kind : std::uint8_t {
        flight_begin,    // `ship` starts from pixel (x, y) to (x2, y2); turns and flight steps follow
        turn_begin,      // `ship` is ordered to turn where it is, its move points are still there
        turn_step,       // `ship` has turned to its next facing
        flight_step,     // `ship` has come to pixel (x, y) and looks to `facing`
        flight_end,      // `ship` has arrived
        fire_begin,      // `ship` is about to fire: nothing of it is counted yet
        view,            // the whole screen is drawn again: the view has been moved (for a `target` when there is one,
                         // else for `ship`), or an explosion is over
        volley,          // `ship` at pixel (x, y) has fired `shots` at `target` (a stack: `at_stack`) at pixel (x2, y2)
        stacks_begin,    // the turn of the stacks of a side begins
        launch,          // `ship` has launched a stack of `weapon`; its first steps follow
        stacks_step,     // the stacks have flown one step
        stack_field,     // the field round `ship`, middle (x, y), has caught units of a stack at (x2, y2)
        stack_hit,       // a stack has hit `ship`, middle (x, y), from direction `facing`: `damage` and `absorbed`
        web_hit,         // the web round `ship`, middle (x, y), has done its lasting `damage` and `absorbed`
        fighter_attack,  // the fighters of stack `target`, middle (x, y), have attacked `ship` (the stack `ship` when
                         // `at_stack`) at pixel (x2, y2) with `weapon`'s beam: `damage` and `absorbed` is what it did
        break_up,        // `ship` at pixel (x, y) is about to fall apart; `roll` 1..3 picks the sound
        blast,       // a blast of kind `sphere` starts at `ship` at pixel (x, y) and reaches the ships of `harm` (no
                     // damage yet); `roll` 1: with one more sound
        blast_step,  // its picture `frame`: the ships of `shaken` are drawn aside
        blast_harm,  // its damage, after the last picture: `harm`
        boarding,    // a capture stack boarded a ship: `boarding` tells the numbers of the box that follows
        raid_begin,  // the marines of `ship` raid `target`; nothing has happened yet
        raid,        // a raid is over: `raid` tells the lines of the box that follows
        device,      // `ship` uses the special `weapon` at `target`; nothing has happened to it yet. `roll`: how many
                     // facings weapon 0x22 makes it spin
        cloak,  // the look of `ship` changes: `roll` 1 it gets dark, 2 bright again, 4 it goes out of sight, 5 it comes
                // back dark; `target`: it fires at that one (else -1)
        teleport,  // `ship` leaves pixel (x, y) and appears at (x2, y2)
        leave,     // `ship` at pixel (x, y), its middle `centre` further, has turned to its side's edge and retreats
        panel,     // the whole screen is made again, with the portrait of the current ship (nothing to show by itself)
        control,   // the monster `ship` has taken `target`: a message box waits
        bombs,  // `ship`, middle (x, y), has dropped `weapon` on the planet `target`, middle (x2, y2): `damage`. `roll`
                // 1: the weapon kills people instead (`damage` of them); `at_stack`: a transporter sets the bombs down
                // near the planet
        drawn,  // a picture more while the computer plays `ship`: the map as it is, the panel as it was last made
    };
    Kind kind = Kind::flight_begin;
    int ship = -1;
    int target = -1;
    bool at_stack = false;
    bool computer = false;  // the turn of a computer ship or a retreat: the panel stays as it was last made
    bool answer = false;    // fire_begin: point defence, while the stacks or a ship are on their way
    bool visible = true;    // a part of the ship (turn_step) or a stack that flies (stacks_step) is in the view
    int x = 0;              // pixels of the whole map, 20 a cell
    int y = 0;
    int x2 = 0;
    int y2 = 0;
    int centre = 0;  // volley: from (x, y) and (x2, y2) to the middle of the picture, the same both ways
    int centre2 = 0;
    int bearing = 0;  // volley: where the target is as the firing ship sees it, in degrees
    int facing = 0;
    int from = 0;  // the facing before the whole turn (turn_step)
    std::vector<TacticalShot> shots{};
    int weapon = 0;
    int damage = 0;
    int absorbed = 0;
    int roll = 0;
    int sphere = 0;  // 0 weapon 44, 1 weapon 36, 2 weapon 13, 3 a ship without its drive, 4 a ship that destroys itself
    int frame = 0;
    std::vector<TacticalShake> shaken{};
    std::vector<TacticalHarm> harm{};
    BoardingReport boarding{};
    RaidReport raid{};
};

// Called in the middle of the rules with the state of that moment; it must not change anything.
using TacticalListener = std::function<void(const TacticalEvent& event, const TacticalState& state)>;

}  // namespace openmoo2::sim
